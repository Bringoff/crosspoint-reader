#include "AnkiVocabStore.h"

#include <HalClock.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Utf8.h>
#include <common/FsApiConstants.h>

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "util/TaskWatchdog.h"
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "util/StringUtils.h"

namespace {

constexpr const char* STORE_TMP_PATH = "/.crosspoint/anki_vocab.jsonl.tmp";
constexpr const char* SD_CSV_TMP_PATH = "/anki/vocabulary.csv.tmp";
constexpr size_t STREAM_CHUNK_BYTES = 1024;
constexpr size_t MAX_RECORD_BYTES = 24 * 1024;
constexpr size_t HEAP_HEADROOM_BYTES = 8 * 1024;

void feedWatchdog() {
#ifdef ARDUINO
  resetTaskWatchdogIfSubscribed();
  vTaskDelay(1);
#endif
}

uint32_t validTimestamp() {
  struct tm local = {};
  if (halClock.localTime(local) && local.tm_year >= 120) return static_cast<uint32_t>(mktime(&local));
  const time_t now = time(nullptr);
  return now >= 1577836800 ? static_cast<uint32_t>(now) : 0;
}

// Recover an interrupted atomicReplace() where the original was moved to .bak
// before power was lost prior to promoting .tmp.
void recoverBackupIfNeeded(const char* destPath) {
  if (Storage.exists(destPath)) return;
  const std::string bak = std::string(destPath) + ".bak";
  if (Storage.exists(bak.c_str())) {
    if (!Storage.rename(bak.c_str(), destPath)) {
      LOG_ERR("ANKI", "Failed to recover backup %s", bak.c_str());
    }
  }
}

bool atomicReplace(const char* tmpPath, const char* destPath) {
  if (!Storage.replaceFile(tmpPath, destPath)) {
    LOG_ERR("ANKI", "Failed to replace %s from %s", destPath, tmpPath);
    Storage.remove(tmpPath);
    return false;
  }
  return true;
}

bool writeAll(HalFile& file, const char* data, const size_t len) {
  return len == 0 || file.write(data, len) == static_cast<int>(len);
}

enum class AppendStatus : uint8_t { Ok, TooLong, LowMemory };

bool hasHeapHeadroom(const size_t needBytes, const size_t largestBlockBytes) {
  const auto heap = HalMemory::getDefaultHeap();
  return heap.freeBytes >= needBytes + HEAP_HEADROOM_BYTES && heap.largestBlockBytes >= largestBlockBytes;
}

size_t estimatedCardCsvBytes(const AnkiCard& card) {
  size_t total = card.word.size() + card.headword.size() + card.sentence.size() + card.book.size() + card.author.size();
  for (const auto& d : card.definitions) total += d.dictionary.size() + d.text.size() + 64;
  // Account for HTML escaping + CSV quoting overhead (conservatively ~2x + scratch field).
  return total * 2 + 1024;
}

size_t estimatedCardJsonBytes(const AnkiCard& card) {
  size_t total = card.id.size() + card.word.size() + card.headword.size() + card.sentence.size() + card.book.size() +
                 card.author.size() + 128;
  for (const auto& d : card.definitions) total += d.dictionary.size() + d.text.size() + 32;
  // Account for worst-case JSON escaping without over-reserving beyond MAX_RECORD_BYTES.
  return std::min<size_t>(MAX_RECORD_BYTES, total * 2 + 256);
}

AppendStatus safeAppendLine(std::string& line, const char* data, const size_t len) {
  if (len == 0) return AppendStatus::Ok;
  if (line.size() + len > MAX_RECORD_BYTES) return AppendStatus::TooLong;
  if (line.size() + len > line.capacity()) {
    const size_t doubledCap = std::min(MAX_RECORD_BYTES, std::max(line.size() + len, line.capacity() * 2 + 128));
    const size_t exactCap = std::min(MAX_RECORD_BYTES, line.size() + len + 128);
    size_t chosenCap = doubledCap;
    if (!hasHeapHeadroom(doubledCap, doubledCap + 1)) {
      if (!hasHeapHeadroom(exactCap, exactCap + 1)) {
        LOG_ERR("ANKI", "Low heap growing line buffer (%u bytes)", static_cast<unsigned>(exactCap));
        return AppendStatus::LowMemory;
      }
      chosenCap = exactCap;
    }
    line.reserve(chosenCap);
  }
  line.append(data, len);
  return AppendStatus::Ok;
}

// Stream lines one at a time using a heap-allocated 1 KiB chunk buffer so
// stack frames stay small and whole files are never held in RAM.
class LineReader {
 public:
  bool open(const char* path) {
    close();
    recoverBackupIfNeeded(path);
    if (!Storage.exists(path)) return false;
    chunk = makeUniqueNoThrow<char[]>(STREAM_CHUNK_BYTES);
    if (!chunk) {
      LOG_ERR("ANKI", "OOM: %u byte stream buffer", static_cast<unsigned>(STREAM_CHUNK_BYTES));
      lowMemory = true;
      return false;
    }
    if (!Storage.openFileForRead("ANKI", path, file)) {
      chunk.reset();
      return false;
    }
    pos = 0;
    avail = 0;
    linesRead = 0;
    eof = false;
    lowMemory = false;
    return true;
  }

  // Must be called explicitly before renaming, removing, or reopening the same path on FAT32/SdFat.
  void close() {
    if (file) file.close();
    chunk.reset();
    pos = 0;
    avail = 0;
    eof = true;
  }

  // True when reading aborted because heap headroom was exhausted (distinct from corrupt >MAX_RECORD_BYTES lines).
  bool hadLowMemory() const { return lowMemory; }

  bool nextLine(std::string& line) {
    line.clear();
    if (!chunk || lowMemory) return false;
    if ((++linesRead & 63u) == 0) feedWatchdog();

    bool sawAny = false;
    bool overflowed = false;
    while (true) {
      if (pos >= avail) {
        if (eof) {
          if (overflowed) line.clear();
          return sawAny;
        }
        const int n = file.read(chunk.get(), STREAM_CHUNK_BYTES);
        if (n <= 0) {
          eof = true;
          if (overflowed) line.clear();
          return sawAny;
        }
        pos = 0;
        avail = static_cast<size_t>(n);
      }
      sawAny = true;
      const char* nl = static_cast<const char*>(memchr(chunk.get() + pos, '\n', avail - pos));
      if (nl) {
        const size_t piece = static_cast<size_t>(nl - (chunk.get() + pos));
        if (!overflowed) {
          const AppendStatus st = safeAppendLine(line, chunk.get() + pos, piece);
          if (st == AppendStatus::LowMemory) {
            lowMemory = true;
            line.clear();
            return false;
          }
          if (st == AppendStatus::TooLong) {
            overflowed = true;
            line.clear();
          }
        }
        pos += piece + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
      }
      const size_t piece = avail - pos;
      if (!overflowed) {
        const AppendStatus st = safeAppendLine(line, chunk.get() + pos, piece);
        if (st == AppendStatus::LowMemory) {
          lowMemory = true;
          line.clear();
          return false;
        }
        if (st == AppendStatus::TooLong) {
          overflowed = true;
          line.clear();
        }
      }
      pos = avail;
    }
  }

 private:
  HalFile file;
  std::unique_ptr<char[]> chunk;
  size_t pos = 0;
  size_t avail = 0;
  uint32_t linesRead = 0;
  bool eof = false;
  bool lowMemory = false;
};

struct WatermarkState {
  uint64_t lastExportedSeq = 0;
  uint64_t nextSeq = 1;
};

WatermarkState loadWatermark() {
  WatermarkState state;
  if (!Storage.exists(AnkiVocabStore::WATERMARK_PATH)) return state;
  HalFile file;
  if (!Storage.openFileForRead("ANKI", AnkiVocabStore::WATERMARK_PATH, file)) return state;
  char buf[64] = {};
  const int n = file.read(buf, sizeof(buf) - 1);
  if (n <= 0) return state;
  buf[n] = '\0';
  unsigned long long exported = 0;
  unsigned long long next = 1;
  if (sscanf(buf, "%llu %llu", &exported, &next) >= 1) {
    state.lastExportedSeq = static_cast<uint64_t>(exported);
    if (next >= 1) state.nextSeq = static_cast<uint64_t>(next);
  }
  return state;
}

bool saveWatermark(const WatermarkState& state) {
  Storage.mkdir("/.crosspoint");
  HalFile file;
  if (!Storage.openFileForWrite("ANKI", AnkiVocabStore::WATERMARK_PATH, file)) return false;
  char buf[64];
  const int len = snprintf(buf, sizeof(buf), "%llu %llu\n", static_cast<unsigned long long>(state.lastExportedSeq),
                           static_cast<unsigned long long>(state.nextSeq));
  if (len <= 0) return false;
  const bool ok = writeAll(file, buf, static_cast<size_t>(len));
  const bool closed = file.close();
  return ok && closed;
}

bool dictNamesEqual(const std::string& a, const std::string& b) {
  return StringUtils::asciiCaseCmp(a.c_str(), b.c_str()) == 0;
}

std::string trimField(const std::string& text, const size_t maxBytes) {
  if (text.size() <= maxBytes) return text;
  const size_t n = static_cast<size_t>(utf8SafeTruncateBuffer(text.data(), static_cast<int>(maxBytes)));
  return text.substr(0, n);
}

bool csvHeaderMatches(HalFile& file, const AnkiCsvFormat format) {
  const char* expected = AnkiCsvFormatter::csvHeader(format);
  const size_t expectedLen = strlen(expected);
  if (file.fileSize() < expectedLen) return false;
  char actual[220];
  if (expectedLen > sizeof(actual)) return false;
  if (!file.seek(0) || file.read(actual, expectedLen) != static_cast<int>(expectedLen)) return false;
  return memcmp(actual, expected, expectedLen) == 0;
}

bool appendCardToSdCsv(const AnkiCard& card, const AnkiCsvFormat format, const bool storeHadExisting) {
  Storage.mkdir(AnkiVocabStore::SD_CSV_DIR);
  recoverBackupIfNeeded(AnkiVocabStore::SD_CSV_PATH);
  HalFile csv = Storage.open(AnkiVocabStore::SD_CSV_PATH, O_RDWR | O_CREAT | O_AT_END);
  if (!csv) {
    LOG_ERR("ANKI", "Cannot open %s for append", AnkiVocabStore::SD_CSV_PATH);
    return false;
  }
  const size_t origSize = csv.fileSize();
  bool ok = true;
  if (origSize == 0) {
    // If the canonical store already has earlier cards (e.g. user deleted /anki/vocabulary.csv),
    // decline the single-row append so the caller rebuilds the complete CSV from STORE_PATH.
    if (storeHadExisting) {
      csv.close();
      return false;
    }
    const char* header = AnkiCsvFormatter::csvHeader(format);
    ok = writeAll(csv, header, strlen(header));
  } else {
    // Reject append if the existing file was created with the other CSV format
    // (e.g. empty header-only file left from a previous format), letting caller rebuild.
    if (!csvHeaderMatches(csv, format)) {
      csv.close();
      return false;
    }
    if (!csv.seek(origSize - 1)) {
      ok = false;
    } else {
      const int last = csv.read();
      ok = csv.seek(origSize) && (last == '\n' || writeAll(csv, "\n", 1));
    }
  }
  if (ok) {
    const size_t estCsv = estimatedCardCsvBytes(card);
    if (!hasHeapHeadroom(estCsv * 2, estCsv + 256)) {
      ok = false;
    } else {
      std::string row;
      row.reserve(estCsv);
      AnkiCsvFormatter::formatCsvRow(card, format, row);
      ok = writeAll(csv, row.data(), row.size());
    }
  }
  if (!ok) csv.truncate(origSize);
  const bool closed = csv.close();
  return ok && closed;
}

}  // namespace

bool AnkiVocabStore::syncSdCsvForSetting(const uint8_t settingValue) {
  if (!hasAnySavedWords() && !Storage.exists(SD_CSV_PATH)) return true;
  return rebuildSdCsv(formatFromSetting(settingValue));
}

bool AnkiVocabStore::hasAnySavedWords() {
  recoverBackupIfNeeded(STORE_PATH);
  if (!Storage.exists(STORE_PATH)) return false;
  HalFile file;
  if (!Storage.openFileForRead("ANKI", STORE_PATH, file)) return false;
  return file.fileSize() > 0;
}

bool AnkiVocabStore::isSaved(const std::string& word, const std::string& dictName) {
  if (word.empty()) return false;
  const std::string targetId = AnkiCsvFormatter::computeGuid(word);
  const std::string storedDictName = trimField(dictName, AnkiCsvFormatter::MAX_DICT_NAME_BYTES);
  LineReader reader;
  if (!reader.open(STORE_PATH)) return false;

  std::string line;
  while (reader.nextLine(line)) {
    if (line.find(targetId) == std::string::npos) continue;
    if (AnkiCsvFormatter::jsonLineHasDictionary(line, targetId, storedDictName)) return true;
  }
  return false;
}

AnkiVocabStore::ToggleResult AnkiVocabStore::toggleDefinition(const VocabularyContext& context, const std::string& word,
                                                              const std::string& headword, const std::string& dictName,
                                                              const std::string_view definition,
                                                              const bool htmlDefinition, const AnkiCsvFormat csvFormat,
                                                              const SaveMode mode) {
  const std::string displayWord = AnkiCsvFormatter::stripEdgePunctuation(word);
  if (displayWord.empty() || definition.empty()) return ToggleResult::Error;

  const auto heap = HalMemory::getDefaultHeap();
  if (heap.freeBytes < HEAP_HEADROOM_BYTES + 8 * 1024 || heap.largestBlockBytes < 4096) {
    LOG_ERR("ANKI", "Low heap for saving vocabulary card");
    return ToggleResult::Error;
  }

  const std::string targetId = AnkiCsvFormatter::computeGuid(displayWord);
  const std::string storedDictName = trimField(dictName, AnkiCsvFormatter::MAX_DICT_NAME_BYTES);
  const std::string cleanDef =
      AnkiCsvFormatter::sanitizePlainText(definition, htmlDefinition, AnkiCsvFormatter::MAX_DEFINITION_BYTES);
  if (cleanDef.empty()) return ToggleResult::Error;

  Storage.mkdir("/.crosspoint");
  WatermarkState wm = loadWatermark();

  // Lightweight pass 1: extract only id & seq without allocating definition text.
  bool foundExisting = false;
  uint64_t maxSeq = 0;
  bool pass1LowMemory = false;
  {
    LineReader reader;
    if (reader.open(STORE_PATH)) {
      std::string line;
      std::string id;
      uint64_t seq = 0;
      while (reader.nextLine(line)) {
        if (!AnkiCsvFormatter::extractJsonIdAndSeq(line, id, seq)) continue;
        if (seq > maxSeq) maxSeq = seq;
        if (id == targetId) foundExisting = true;
      }
      pass1LowMemory = reader.hadLowMemory();
      reader.close();
    } else if (reader.hadLowMemory()) {
      pass1LowMemory = true;
    }
  }
  if (pass1LowMemory) return ToggleResult::Error;
  if (wm.nextSeq <= maxSeq) wm.nextSeq = maxSeq + 1;

  // Fast path: brand-new word -> O(1) append to both canonical JSONL and SD CSV.
  if (!foundExisting) {
    AnkiCard card;
    card.id = targetId;
    card.seq = wm.nextSeq++;
    card.timestamp = validTimestamp();
    card.word = trimField(displayWord, AnkiCsvFormatter::MAX_WORD_BYTES);
    card.headword = trimField(headword, AnkiCsvFormatter::MAX_WORD_BYTES);
    card.sentence = trimField(context.sentence, AnkiCsvFormatter::MAX_SENTENCE_BYTES);
    card.book = trimField(context.title, AnkiCsvFormatter::MAX_BOOK_BYTES);
    card.author = trimField(context.author, AnkiCsvFormatter::MAX_METADATA_BYTES);
    card.definitions.push_back(AnkiDefinition{storedDictName, cleanDef});

    const size_t estJson = estimatedCardJsonBytes(card);
    if (!hasHeapHeadroom(estJson, estJson + 256)) {
      LOG_ERR("ANKI", "Low heap serializing new vocabulary card (%u bytes)", static_cast<unsigned>(estJson));
      return ToggleResult::Error;
    }
    std::string serialized;
    serialized.reserve(estJson);
    AnkiCsvFormatter::serializeJsonLine(card, serialized);

    HalFile store = Storage.open(STORE_PATH, O_RDWR | O_CREAT | O_AT_END);
    if (!store) {
      LOG_ERR("ANKI", "Cannot open %s for append", STORE_PATH);
      return ToggleResult::Error;
    }
    const size_t origSize = store.fileSize();
    bool ok = true;
    if (origSize > 0) {
      if (!store.seek(origSize - 1)) {
        ok = false;
      } else {
        const int last = store.read();
        ok = store.seek(origSize) && (last == '\n' || writeAll(store, "\n", 1));
      }
    }
    if (ok) ok = writeAll(store, serialized.data(), serialized.size());
    if (!ok) store.truncate(origSize);
    const bool closed = store.close();
    if (!ok || !closed) return ToggleResult::Error;

    saveWatermark(wm);
    if (!appendCardToSdCsv(card, csvFormat, origSize > 0)) {
      rebuildSdCsv(csvFormat);
    }
    return ToggleResult::Added;
  }

  // Existing word: stream-rewrite STORE_PATH into STORE_TMP_PATH inside a block
  // so both HalFile handles are closed BEFORE atomicReplace() and rebuildSdCsv().
  ToggleResult outcome = ToggleResult::Error;
  bool ioOk = true;
  bool closed = false;
  {
    LineReader reader;
    if (!reader.open(STORE_PATH)) return ToggleResult::Error;

    HalFile tmp;
    if (!Storage.openFileForWrite("ANKI", STORE_TMP_PATH, tmp)) {
      reader.close();
      return ToggleResult::Error;
    }

    std::string line;
    std::string serialized;
    std::string id;
    uint64_t seq = 0;
    AnkiCard card;
    while (ioOk && reader.nextLine(line)) {
      if (!AnkiCsvFormatter::extractJsonIdAndSeq(line, id, seq)) continue;
      if (id != targetId) {
        ioOk = writeAll(tmp, line.data(), line.size()) && writeAll(tmp, "\n", 1);
        continue;
      }
      if (!hasHeapHeadroom(line.size() + 2048, line.size() + 512)) {
        LOG_ERR("ANKI", "Low heap parsing card during update");
        ioOk = false;
        break;
      }
      if (!AnkiCsvFormatter::parseJsonLine(line, card)) continue;
      // Release oversized raw line buffer before building updated JSON so both never coexist.
      if (line.capacity() > 2048) std::string{}.swap(line);

      auto it = std::find_if(
          card.definitions.begin(), card.definitions.end(),
          [&storedDictName](const AnkiDefinition& d) { return dictNamesEqual(d.dictionary, storedDictName); });
      if (it != card.definitions.end()) {
        if (mode == SaveMode::ReplaceOrAdd) {
          it->text = cleanDef;
          if (card.sentence.empty() && !context.sentence.empty()) {
            card.sentence = trimField(context.sentence, AnkiCsvFormatter::MAX_SENTENCE_BYTES);
          }
          card.seq = wm.nextSeq++;
          card.timestamp = validTimestamp();
          outcome = ToggleResult::Updated;
        } else {
          card.definitions.erase(it);
          outcome = ToggleResult::Removed;
          if (card.definitions.empty()) continue;
          card.seq = wm.nextSeq++;
          card.timestamp = validTimestamp();
        }
      } else {
        if (card.definitions.size() >= AnkiCsvFormatter::MAX_DEFS_PER_CARD) {
          LOG_ERR("ANKI", "Definition limit reached for %s", card.word.c_str());
          ioOk = false;
          break;
        }
        card.definitions.push_back(AnkiDefinition{storedDictName, cleanDef});
        if (card.sentence.empty() && !context.sentence.empty()) {
          card.sentence = trimField(context.sentence, AnkiCsvFormatter::MAX_SENTENCE_BYTES);
        }
        card.seq = wm.nextSeq++;
        card.timestamp = validTimestamp();
        outcome = ToggleResult::Appended;
      }

      const size_t estJson = estimatedCardJsonBytes(card);
      if (serialized.capacity() < estJson && !hasHeapHeadroom(estJson, estJson + 256)) {
        LOG_ERR("ANKI", "Low heap serializing card during update (%u bytes)", static_cast<unsigned>(estJson));
        ioOk = false;
        break;
      }
      serialized.reserve(estJson);
      AnkiCsvFormatter::serializeJsonLine(card, serialized);
      ioOk = writeAll(tmp, serialized.data(), serialized.size());
      if (serialized.capacity() > 4096) std::string{}.swap(serialized);
    }
    if (reader.hadLowMemory()) ioOk = false;

    closed = tmp.close();
    reader.close();
  }

  if (!ioOk || !closed || outcome == ToggleResult::Error) {
    Storage.remove(STORE_TMP_PATH);
    return ToggleResult::Error;
  }
  if (!atomicReplace(STORE_TMP_PATH, STORE_PATH)) return ToggleResult::Error;

  saveWatermark(wm);
  rebuildSdCsv(csvFormat);
  return outcome;
}

uint32_t AnkiVocabStore::countEntries() {
  LineReader reader;
  if (!reader.open(STORE_PATH)) return 0;
  uint32_t count = 0;
  std::string line;
  std::string id;
  uint64_t seq = 0;
  while (reader.nextLine(line)) {
    if (AnkiCsvFormatter::extractJsonIdAndSeq(line, id, seq)) count++;
  }
  return count;
}

bool AnkiVocabStore::readWindow(const size_t startIndex, const size_t maxCount, std::vector<CardSummary>& out,
                                const uint32_t knownTotal) {
  out.clear();
  if (maxCount == 0) return true;
  const uint32_t total = knownTotal != UINT32_MAX ? knownTotal : countEntries();
  if (startIndex >= total) return true;

  // Present newest saved words first: display index `i` maps to file index `total - 1 - i`.
  const size_t count = std::min<size_t>(maxCount, total - startIndex);
  const size_t fileFirst = total - startIndex - count;
  const size_t fileLast = total - startIndex;  // exclusive

  LineReader reader;
  if (!reader.open(STORE_PATH)) return false;

  out.reserve(count);
  std::string line;
  std::string id;
  uint64_t seq = 0;
  size_t idx = 0;
  while (reader.nextLine(line)) {
    if (idx < fileFirst) {
      if (AnkiCsvFormatter::extractJsonIdAndSeq(line, id, seq)) idx++;
      continue;
    }
    CardSummary summary;
    if (!AnkiCsvFormatter::extractJsonCardSummary(line, summary.id, summary.word, summary.book, summary.firstDict,
                                                  summary.defCount)) {
      continue;
    }
    out.push_back(std::move(summary));
    idx++;
    if (idx >= fileLast) break;
  }
  if (reader.hadLowMemory()) {
    out.clear();
    return false;
  }
  std::reverse(out.begin(), out.end());
  return true;
}

bool AnkiVocabStore::readCardById(const std::string& id, AnkiCard& out) {
  if (id.empty()) return false;
  LineReader reader;
  if (!reader.open(STORE_PATH)) return false;

  std::string line;
  while (reader.nextLine(line)) {
    if (line.find(id) == std::string::npos) continue;
    if (AnkiCsvFormatter::parseJsonLine(line, out) && out.id == id) return true;
  }
  return false;
}

bool AnkiVocabStore::deleteCardById(const std::string& id, const AnkiCsvFormat csvFormat) {
  if (id.empty()) return false;
  bool removed = false;
  bool ioOk = true;
  bool closed = false;
  {
    LineReader reader;
    if (!reader.open(STORE_PATH)) return false;

    HalFile tmp;
    if (!Storage.openFileForWrite("ANKI", STORE_TMP_PATH, tmp)) {
      reader.close();
      return false;
    }

    std::string line;
    std::string lineId;
    uint64_t seq = 0;
    while (ioOk && reader.nextLine(line)) {
      if (!AnkiCsvFormatter::extractJsonIdAndSeq(line, lineId, seq)) continue;
      if (lineId == id) {
        removed = true;
        continue;
      }
      ioOk = writeAll(tmp, line.data(), line.size()) && writeAll(tmp, "\n", 1);
    }
    if (reader.hadLowMemory()) ioOk = false;
    closed = tmp.close();
    reader.close();
  }

  if (!ioOk || !closed || !removed) {
    Storage.remove(STORE_TMP_PATH);
    return false;
  }
  if (!atomicReplace(STORE_TMP_PATH, STORE_PATH)) return false;
  rebuildSdCsv(csvFormat);
  return true;
}

bool AnkiVocabStore::rebuildSdCsv(const AnkiCsvFormat csvFormat) {
  Storage.mkdir(SD_CSV_DIR);
  bool ok = true;
  bool closed = false;
  {
    HalFile tmp;
    if (!Storage.openFileForWrite("ANKI", SD_CSV_TMP_PATH, tmp)) return false;

    const char* header = AnkiCsvFormatter::csvHeader(csvFormat);
    ok = writeAll(tmp, header, strlen(header));

    LineReader reader;
    if (ok && reader.open(STORE_PATH)) {
      std::string line;
      std::string row;
      AnkiCard card;
      while (ok && reader.nextLine(line)) {
        if (!hasHeapHeadroom(line.size() + 2048, line.size() + 512)) {
          LOG_ERR("ANKI", "Low heap parsing card during CSV rebuild");
          ok = false;
          break;
        }
        if (!AnkiCsvFormatter::parseJsonLine(line, card)) continue;
        // Release oversized line buffer before formatting CSV so line + row never coexist on C3.
        if (line.capacity() > 4096) std::string{}.swap(line);
        const size_t estCsv = estimatedCardCsvBytes(card);
        if (!hasHeapHeadroom(estCsv * 2, estCsv + 256)) {
          LOG_ERR("ANKI", "Low heap formatting CSV row during rebuild");
          ok = false;
          break;
        }
        row.reserve(estCsv);
        AnkiCsvFormatter::formatCsvRow(card, csvFormat, row);
        ok = writeAll(tmp, row.data(), row.size());
        if (row.capacity() > 4096) std::string{}.swap(row);
      }
      if (reader.hadLowMemory()) ok = false;
      reader.close();
    } else if (ok && reader.hadLowMemory()) {
      ok = false;
    }

    closed = tmp.close();
  }
  if (!ok || !closed) {
    Storage.remove(SD_CSV_TMP_PATH);
    return false;
  }
  return atomicReplace(SD_CSV_TMP_PATH, SD_CSV_PATH);
}

AnkiVocabStore::ExportStats AnkiVocabStore::getExportStats() {
  ExportStats stats;
  const WatermarkState wm = loadWatermark();
  LineReader reader;
  if (!reader.open(STORE_PATH)) return stats;

  std::string line;
  std::string id;
  uint64_t seq = 0;
  while (reader.nextLine(line)) {
    if (!AnkiCsvFormatter::extractJsonIdAndSeq(line, id, seq)) continue;
    stats.totalCount++;
    if (seq > wm.lastExportedSeq) stats.newCount++;
    if (seq > stats.maxSeq) stats.maxSeq = seq;
  }
  return stats;
}

bool AnkiVocabStore::streamCsvExport(bool (*writeFn)(const char*, size_t, void*), void* ctx, const AnkiCsvFormat format,
                                     const bool onlyNew, uint64_t* outMaxSeq) {
  if (!writeFn) return false;
  const WatermarkState wm = loadWatermark();

  const char* header = AnkiCsvFormatter::csvHeader(format);
  if (!writeFn(header, strlen(header), ctx)) return false;

  uint64_t exportedMaxSeq = wm.lastExportedSeq;
  LineReader reader;
  if (reader.open(STORE_PATH)) {
    std::string line;
    std::string row;
    std::string id;
    uint64_t seq = 0;
    AnkiCard card;
    while (reader.nextLine(line)) {
      if (onlyNew) {
        if (!AnkiCsvFormatter::extractJsonIdAndSeq(line, id, seq)) continue;
        if (seq <= wm.lastExportedSeq) continue;
      }
      if (!hasHeapHeadroom(line.size() + 2048, line.size() + 512)) {
        LOG_ERR("ANKI", "Low heap parsing card during CSV export");
        return false;
      }
      if (!AnkiCsvFormatter::parseJsonLine(line, card)) continue;
      if (onlyNew && card.seq <= wm.lastExportedSeq) continue;
      if (line.capacity() > 4096) std::string{}.swap(line);
      const size_t estCsv = estimatedCardCsvBytes(card);
      if (!hasHeapHeadroom(estCsv * 2, estCsv + 256)) {
        LOG_ERR("ANKI", "Low heap formatting CSV row during export");
        return false;
      }
      row.reserve(estCsv);
      AnkiCsvFormatter::formatCsvRow(card, format, row);
      if (!writeFn(row.data(), row.size(), ctx)) return false;
      if (row.capacity() > 4096) std::string{}.swap(row);
      if (card.seq > exportedMaxSeq) exportedMaxSeq = card.seq;
    }
    if (reader.hadLowMemory()) return false;
    reader.close();
  } else if (reader.hadLowMemory()) {
    return false;
  }

  if (outMaxSeq) *outMaxSeq = exportedMaxSeq;
  return true;
}

bool AnkiVocabStore::commitExportWatermark(const uint64_t exportedMaxSeq) {
  WatermarkState wm = loadWatermark();
  if (exportedMaxSeq <= wm.lastExportedSeq) return true;
  wm.lastExportedSeq = exportedMaxSeq;
  if (wm.nextSeq <= exportedMaxSeq) wm.nextSeq = exportedMaxSeq + 1;
  return saveWatermark(wm);
}
