"""Host end-to-end tests for AnkiCsvFormatter and AnkiVocabStore (temp filesystem HalStorage stub).

Run: python3 test/test_anki_vocab.py (requires a C++20 compiler).
"""

from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

STUBS = {
    "HalClock.h": r"""
#pragma once
#include <ctime>
struct HalClock {
  bool localTime(struct tm& out) {
    out = {};
    out.tm_year = 126;
    out.tm_mon = 11;
    out.tm_mday = 23;
    return true;
  }
};
inline HalClock halClock;
""",
    "HalMemory.h": r"""
#pragma once
#include <cstddef>
struct HalMemory {
  struct Heap { size_t freeBytes = 256 * 1024; size_t largestBlockBytes = 128 * 1024; };
  static inline size_t fakeFreeBytes = 256 * 1024;
  static inline size_t fakeLargestBlock = 128 * 1024;
  static Heap getDefaultHeap() { return {fakeFreeBytes, fakeLargestBlock}; }
};
""",
    "Logging.h": r"""
#pragma once
#define LOG_ERR(...) ((void)0)
#define LOG_INF(...) ((void)0)
#define LOG_DBG(...) ((void)0)
""",
    "common/FsApiConstants.h": r"""
#pragma once
#define O_RDONLY 0x01
#define O_WRONLY 0x02
#define O_RDWR   0x03
#define O_CREAT  0x04
#define O_TRUNC  0x08
#define O_AT_END 0x10
""",
    "HalStorage.h": r"""
#pragma once
#include <common/FsApiConstants.h>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

inline std::filesystem::path gFakeSdRoot;
inline std::vector<std::filesystem::path> gOpenPaths;

class HalFile {
 public:
  HalFile() = default;
  HalFile(const HalFile&) = delete;
  HalFile& operator=(const HalFile&) = delete;
  HalFile(HalFile&& o) noexcept : fp_(o.fp_), path_(std::move(o.path_)) { o.fp_ = nullptr; }
  HalFile& operator=(HalFile&& o) noexcept {
    if (this != &o) { close(); fp_ = o.fp_; path_ = std::move(o.path_); o.fp_ = nullptr; }
    return *this;
  }
  ~HalFile() { close(); }

  explicit operator bool() const { return fp_ != nullptr; }

  bool open(const std::filesystem::path& p, const char* mode) {
    close();
    path_ = p;
    fp_ = std::fopen(p.c_str(), mode);
    if (fp_) gOpenPaths.push_back(path_);
    return fp_ != nullptr;
  }
  bool close() {
    if (!fp_) return true;
    const int rc = std::fclose(fp_);
    fp_ = nullptr;
    auto it = std::find(gOpenPaths.begin(), gOpenPaths.end(), path_);
    if (it != gOpenPaths.end()) gOpenPaths.erase(it);
    return rc == 0;
  }
  int read() { return fp_ ? std::fgetc(fp_) : -1; }
  int read(void* buf, size_t len) { return fp_ ? static_cast<int>(std::fread(buf, 1, len, fp_)) : -1; }
  int write(const void* buf, size_t len) { return fp_ ? static_cast<int>(std::fwrite(buf, 1, len, fp_)) : -1; }
  bool seek(size_t pos) { return fp_ && std::fseek(fp_, static_cast<long>(pos), SEEK_SET) == 0; }
  size_t fileSize() const {
    if (!fp_) return 0;
    const long cur = std::ftell(fp_);
    std::fseek(fp_, 0, SEEK_END);
    const long end = std::ftell(fp_);
    std::fseek(fp_, cur, SEEK_SET);
    return end < 0 ? 0 : static_cast<size_t>(end);
  }
  bool truncate(size_t size) {
    if (!fp_) return false;
    std::fflush(fp_);
    std::error_code ec;
    std::filesystem::resize_file(path_, size, ec);
    return !ec;
  }

 private:
  FILE* fp_ = nullptr;
  std::filesystem::path path_;
};

class HalStorage {
 public:
  std::filesystem::path mapPath(const char* p) const {
    std::string s = p ? p : "";
    while (!s.empty() && s.front() == '/') s.erase(s.begin());
    return gFakeSdRoot / s;
  }
  bool mkdir(const char* p, bool = true) {
    std::error_code ec;
    std::filesystem::create_directories(mapPath(p), ec);
    return !ec;
  }
  bool exists(const char* p) const { return std::filesystem::exists(mapPath(p)); }
  bool remove(const char* p) {
    const auto full = mapPath(p);
    assert(std::find(gOpenPaths.begin(), gOpenPaths.end(), full) == gOpenPaths.end());  // SdFat forbids removing open files
    std::error_code ec;
    return std::filesystem::remove(full, ec);
  }
  bool rename(const char* from, const char* to) {
    const auto src = mapPath(from);
    const auto dst = mapPath(to);
    assert(std::find(gOpenPaths.begin(), gOpenPaths.end(), src) == gOpenPaths.end());  // SdFat forbids renaming open files
    assert(std::find(gOpenPaths.begin(), gOpenPaths.end(), dst) == gOpenPaths.end());
    if (std::filesystem::exists(dst)) return false;  // match SdFat non-overwriting rename!
    std::error_code ec;
    std::filesystem::rename(src, dst, ec);
    return !ec;
  }
  bool replaceFile(const char* tmpPath, const char* path) {
    const std::string bak = std::string(path) + ".bak";
    if (exists(bak.c_str())) {
      if ((exists(path) && !remove(path)) || !rename(bak.c_str(), path)) return false;
    }
    const bool hadDest = exists(path);
    if (hadDest && !rename(path, bak.c_str())) return false;
    if (!rename(tmpPath, path)) {
      if (hadDest) rename(bak.c_str(), path);
      return false;
    }
    if (hadDest) remove(bak.c_str());
    return true;
  }
  HalFile open(const char* p, int flags) {
    const auto full = mapPath(p);
    std::filesystem::create_directories(full.parent_path());
    HalFile f;
    if ((flags & O_RDWR) && (flags & O_CREAT)) {
      if (!std::filesystem::exists(full)) {
        FILE* init = std::fopen(full.c_str(), "wb");
        if (init) std::fclose(init);
      }
      f.open(full, "r+b");
      if (f && (flags & O_AT_END)) f.seek(f.fileSize());
      return f;
    }
    f.open(full, "rb");
    return f;
  }
  bool openFileForRead(const char*, const char* p, HalFile& f) { return f.open(mapPath(p), "rb"); }
  bool openFileForWrite(const char*, const char* p, HalFile& f) {
    const auto full = mapPath(p);
    std::filesystem::create_directories(full.parent_path());
    return f.open(full, "wb");
  }
};
inline HalStorage Storage;
""",
}

HARNESS = r"""
#include <cassert>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <HalMemory.h>
#include <HalStorage.h>
#include <Utf8.h>
#include "clippings/ClippingText.h"
#include "vocabulary/AnkiCsvFormatter.h"
#include "vocabulary/AnkiVocabStore.h"

// Minimal Page/TextBlock shim to exercise the real extractDictionaryPagesPlainText().
enum PageElementTag { TAG_PageLine = 1 };
struct BlockStyle { bool isRtl = false; };
struct TextBlock {
  struct SourceRange { uint32_t start = UINT32_MAX; uint32_t end = UINT32_MAX; };
  struct WordItem {
    std::string text;
    SourceRange range;
    bool paraStart = false;
    bool discHyphen = false;
  };
  BlockStyle style;
  std::vector<WordItem> items;
  bool valid() const { return true; }
  uint16_t wordCount() const { return static_cast<uint16_t>(items.size()); }
  const BlockStyle& getBlockStyle() const { return style; }
  const char* wordText(uint16_t i) const { return items[i].text.c_str(); }
  uint16_t wordTextLen(uint16_t i) const { return static_cast<uint16_t>(items[i].text.size()); }
  SourceRange wordSourceRange(uint16_t i) const { return items[i].range; }
  bool wordStartsParagraph(uint16_t i) const { return items[i].paraStart; }
  bool wordHasDiscretionaryHyphen(uint16_t i) const { return items[i].discHyphen; }
};
struct PageElement {
  virtual ~PageElement() = default;
  virtual PageElementTag getTag() const = 0;
};
struct PageLine : PageElement {
  std::unique_ptr<TextBlock> block;
  explicit PageLine(std::unique_ptr<TextBlock> b) : block(std::move(b)) {}
  PageElementTag getTag() const override { return TAG_PageLine; }
  const TextBlock* getBlock() const { return block.get(); }
};
struct Page { std::vector<std::unique_ptr<PageElement>> elements; };

/*EXTRACT_PAGES_FN*/

static std::string readFileText(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

int main(int argc, char** argv) {
  assert(argc == 2);
  gFakeSdRoot = argv[1];

  // 1. HTML escaping, RFC-4180 quoting (including leading '#'), and sentence extraction.
  {
    std::string field;
    AnkiCsvFormatter::appendCsvField(field, "#leading", true);
    assert(field == "\"#leading\"");

    field.clear();
    AnkiCsvFormatter::appendCsvField(field, "plain, \"quoted\"", false);
    assert(field == "\"plain, \"\"quoted\"\"\"");

    std::string html;
    AnkiCsvFormatter::appendEscapedHtml(html, "<adj.> a & b\nline2\tcol", true);
    assert(html == "&lt;adj.&gt; a &amp; b<br>line2 col");

    std::string bolded;
    AnkiCsvFormatter::appendBoldedSentenceHtml(bolded, "The ephemeral <light> faded.", "ephemeral");
    assert(bolded == "The <b>ephemeral</b> &lt;light&gt; faded.");

    const std::string page = "First sentence. Second ephemeral sentence! Third sentence.";
    const size_t pos = page.find("ephemeral");
    const std::string sent = clippingText::extractContextSentence(page, pos, 9);
    assert(sent == "Second ephemeral sentence!");

    // CJK sentence boundary
    const std::string jp = "前の文。これは言葉のテストです。次の文。";
    const size_t jpPos = jp.find("言葉");
    assert(clippingText::extractContextSentence(jp, jpPos, std::string("言葉").size()) == "これは言葉のテストです。");

    // Long sentence centering preserves the target word within maxBytes
    const std::string longPage =
        std::string(200, 'a') + " targetword " + std::string(200, 'b');
    const std::string centered = clippingText::extractContextSentence(longPage, 201, 10, 80);
    assert(centered.size() <= 80);
    assert(centered.find("targetword") != std::string::npos);

    // Near-limit selection length must not underflow size_t budget
    const std::string nearLimit = "prefix " + std::string(36, 'x') + " suffix";
    const std::string nearOut = clippingText::extractContextSentence(nearLimit, 7, 36, 40);
    assert(nearOut.size() <= 40);
    assert(nearOut.find("xxxxxxxx") != std::string::npos);
    const std::string overLimit = "prefix " + std::string(60, 'z') + " suffix";
    const std::string overOut = clippingText::extractContextSentence(overLimit, 7, 60, 40);
    assert(overOut.size() <= 40);

    // Edge punctuation normalization keeps GUID and Saved state consistent
    assert(AnkiCsvFormatter::computeGuid("charm.") == AnkiCsvFormatter::computeGuid("charm"));
    assert(AnkiCsvFormatter::computeGuid("\"Charm!\"") == AnkiCsvFormatter::computeGuid("charm"));
    assert(AnkiCsvFormatter::stripEdgePunctuation("  \"charm.\"  ") == "charm");

    // JSONL round-trip
    AnkiCard orig;
    orig.id = AnkiCsvFormatter::computeGuid("Ephemeral");
    orig.seq = 7;
    orig.timestamp = 1700000000;
    orig.word = "Ephemeral";
    orig.headword = "ephemeral";
    orig.sentence = "An \"ephemeral\" moment\twith \\ slash.";
    orig.book = "Dune";
    orig.author = "Frank Herbert";
    orig.definitions.push_back({"Wiktionary", "<adj.> Lasting a short time.\nSecond sense."});
    std::string json;
    AnkiCsvFormatter::serializeJsonLine(orig, json);
    AnkiCard parsed;
    assert(AnkiCsvFormatter::parseJsonLine(json, parsed));
    assert(parsed.id == orig.id && parsed.seq == 7 && parsed.word == orig.word &&
           parsed.sentence == orig.sentence && parsed.definitions.size() == 1 &&
           parsed.definitions[0].text == orig.definitions[0].text);
    assert(!AnkiCsvFormatter::parseJsonLine("{\"broken\":", parsed));
  }

  // 2. AnkiVocabStore end-to-end: toggle add, append 2nd dict, unsave, window, delete, watermark, format switch.
  {
    VocabularyContext ctx;
    ctx.title = "The Great Gatsby";
    ctx.author = "F. Scott Fitzgerald";
    ctx.sentence = "He spoke with ephemeral charm.";

    assert(!AnkiVocabStore::hasAnySavedWords());
    assert(!AnkiVocabStore::isSaved("ephemeral", "Oxford"));

    // Save word with trailing punctuation from Dict 1 (HTML definition with <adj.> literal)
    const auto r1 = AnkiVocabStore::toggleDefinition(
        ctx, "ephemeral.", "ephemeral", "Oxford", "<p>&lt;adj.&gt; Lasting briefly.</p>", true, AnkiCsvFormat::Basic);
    assert(r1 == AnkiVocabStore::ToggleResult::Added);
    assert(AnkiVocabStore::hasAnySavedWords());
    assert(AnkiVocabStore::isSaved("ephemeral", "Oxford"));
    assert(AnkiVocabStore::isSaved("ephemeral.", "Oxford"));
    assert(!AnkiVocabStore::isSaved("ephemeral", "Webster"));
    assert(AnkiVocabStore::countEntries() == 1);

    // Check SD Basic CSV has headers, bold word + sentence on Front, escaped <adj.> on Back, auto deck & tags
    const std::string csv1 = readFileText(Storage.mapPath(AnkiVocabStore::SD_CSV_PATH));
    assert(csv1.find("#separator:comma\n") == 0);
    assert(csv1.find("#deck column:5\n") != std::string::npos);
    assert(csv1.find("<b>ephemeral</b><br><br><small>He spoke with <b>ephemeral</b> charm.</small>") != std::string::npos);
    assert(csv1.find("&lt;adj.&gt; Lasting briefly.") != std::string::npos);
    assert(csv1.find("crosspoint book::The_Great_Gatsby dict::Oxford") != std::string::npos);

    // Append 2nd dictionary for the same word (case-insensitive word match)
    const auto r2 = AnkiVocabStore::toggleDefinition(
        ctx, "Ephemeral", "ephemeral", "Webster", "Short-lived.", false, AnkiCsvFormat::Basic);
    assert(r2 == AnkiVocabStore::ToggleResult::Appended);
    assert(AnkiVocabStore::countEntries() == 1);
    assert(AnkiVocabStore::isSaved("ephemeral", "Oxford"));
    assert(AnkiVocabStore::isSaved("ephemeral", "Webster"));

    const std::string csv2 = readFileText(Storage.mapPath(AnkiVocabStore::SD_CSV_PATH));
    assert(csv2.find("<hr>Short-lived.<br><small><i>Webster</i></small>") != std::string::npos);

    // Add a 2nd distinct word so we can check newest-first window & watermark
    ctx.sentence = "A luminous night sky.";
    const auto r3 = AnkiVocabStore::toggleDefinition(
        ctx, "luminous", "luminous", "Oxford", "Emitting light.", false, AnkiCsvFormat::Basic);
    assert(r3 == AnkiVocabStore::ToggleResult::Added);
    assert(AnkiVocabStore::countEntries() == 2);

    std::vector<AnkiVocabStore::CardSummary> win;
    assert(AnkiVocabStore::readWindow(0, 8, win));
    assert(win.size() == 2);
    assert(win[0].word == "luminous");
    assert(win[1].word == "ephemeral" && win[1].defCount == 2);

    // Incremental export watermark: aborted transport does NOT advance watermark
    const auto statsBefore = AnkiVocabStore::getExportStats();
    assert(statsBefore.totalCount == 2 && statsBefore.newCount == 2);

    const auto failingSink = [](const char*, size_t, void*) -> bool { return false; };
    uint64_t failedMaxSeq = 0;
    assert(!AnkiVocabStore::streamCsvExport(failingSink, nullptr, AnkiCsvFormat::Structured, true, &failedMaxSeq));
    assert(AnkiVocabStore::getExportStats().newCount == 2);

    std::string streamed;
    const auto sink = [](const char* data, size_t len, void* u) -> bool {
      static_cast<std::string*>(u)->append(data, len);
      return true;
    };
    uint64_t exportedMaxSeq = 0;
    assert(AnkiVocabStore::streamCsvExport(sink, &streamed, AnkiCsvFormat::Structured, true, &exportedMaxSeq));
    assert(exportedMaxSeq > 0);
    assert(streamed.find("#columns:GUID,Word,Headword,Sentence,Definition,Book,Author,Dictionary,Tags,Deck\n") !=
           std::string::npos);
    assert(streamed.find("Oxford, Webster") != std::string::npos);
    // Watermark only moves after caller confirms flush via commitExportWatermark.
    assert(AnkiVocabStore::getExportStats().newCount == 2);
    assert(AnkiVocabStore::commitExportWatermark(exportedMaxSeq));

    const auto statsAfter = AnkiVocabStore::getExportStats();
    assert(statsAfter.totalCount == 2 && statsAfter.newCount == 0);

    // Merging a 3rd definition onto ephemeral bumps seq -> counts as 1 new word!
    const auto r4 = AnkiVocabStore::toggleDefinition(
        ctx, "ephemeral", "ephemeral", "Collins", "Fleeting.", false, AnkiCsvFormat::Basic);
    assert(r4 == AnkiVocabStore::ToggleResult::Appended);
    assert(AnkiVocabStore::getExportStats().newCount == 1);

    // ReplaceOrAdd updates an existing dictionary's definition text in place (e.g. picking a single sense)
    // without disturbing other dictionaries on the same card.
    const auto rReplace = AnkiVocabStore::toggleDefinition(
        ctx, "ephemeral", "ephemeral", "Collins", "(adj) Lasting for a very short time.", false, AnkiCsvFormat::Basic,
        AnkiVocabStore::SaveMode::ReplaceOrAdd);
    assert(rReplace == AnkiVocabStore::ToggleResult::Updated);
    AnkiCard replacedCard;
    assert(AnkiVocabStore::readCardById(AnkiCsvFormatter::computeGuid("ephemeral"), replacedCard));
    assert(replacedCard.definitions.size() == 3);
    assert(replacedCard.definitions[2].dictionary == "Collins");
    assert(replacedCard.definitions[2].text == "(adj) Lasting for a very short time.");

    // Toggle off Collins (undo) -> still 2 defs left
    const auto r5 = AnkiVocabStore::toggleDefinition(
        ctx, "ephemeral", "ephemeral", "Collins", "Fleeting.", false, AnkiCsvFormat::Basic);
    assert(r5 == AnkiVocabStore::ToggleResult::Removed);
    assert(!AnkiVocabStore::isSaved("ephemeral", "Collins"));
    assert(AnkiVocabStore::isSaved("ephemeral", "Oxford"));

    // Switch SD CSV format to Structured
    assert(AnkiVocabStore::rebuildSdCsv(AnkiCsvFormat::Structured));
    const std::string csvStruct = readFileText(Storage.mapPath(AnkiVocabStore::SD_CSV_PATH));
    assert(csvStruct.find("#deck column:10\n") != std::string::npos);

    // Delete card by ID
    assert(AnkiVocabStore::deleteCardById(win[0].id, AnkiCsvFormat::Basic));
    assert(AnkiVocabStore::countEntries() == 1);

    // Toggle off remaining two definitions removes the card completely (leaves Basic header)
    assert(AnkiVocabStore::toggleDefinition(ctx, "ephemeral", "ephemeral", "Oxford", "x", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Removed);
    assert(AnkiVocabStore::toggleDefinition(ctx, "ephemeral", "ephemeral", "Webster", "x", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Removed);
    assert(AnkiVocabStore::countEntries() == 0);

    // Switching format after emptying + saving a new word must never mix Basic headers with Structured rows
    assert(AnkiVocabStore::toggleDefinition(ctx, "serene", "serene", "Oxford", "Calm.", false,
                                            AnkiCsvFormat::Structured) == AnkiVocabStore::ToggleResult::Added);
    const std::string csvAfterEmpty = readFileText(Storage.mapPath(AnkiVocabStore::SD_CSV_PATH));
    assert(csvAfterEmpty.find("#deck column:10\n") != std::string::npos);
    assert(csvAfterEmpty.find("#deck column:5\n") == std::string::npos);
    assert(AnkiVocabStore::syncSdCsvForSetting(0));
    const std::string csvSyncedBasic = readFileText(Storage.mapPath(AnkiVocabStore::SD_CSV_PATH));
    assert(csvSyncedBasic.find("#deck column:5\n") != std::string::npos);

    // Long dictionary names (> 96 bytes) must still match in isSaved() and toggleDefinition() undo
    const std::string longDict = std::string(70, 'D') + " (" + std::string(40, 'f') + ")";
    assert(longDict.size() > AnkiCsvFormatter::MAX_DICT_NAME_BYTES);
    assert(AnkiVocabStore::toggleDefinition(ctx, "lucid", "lucid", longDict, "Clear.", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Added);
    assert(AnkiVocabStore::isSaved("lucid", longDict));
    assert(AnkiVocabStore::toggleDefinition(ctx, "lucid", "lucid", longDict, "Clear.", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Removed);
    assert(!AnkiVocabStore::isSaved("lucid", longDict));

    // Missing /anki/vocabulary.csv (or interrupted .bak) must rebuild with all prior cards on new save
    assert(AnkiVocabStore::countEntries() == 1);  // "serene" is still saved
    assert(Storage.remove(AnkiVocabStore::SD_CSV_PATH));
    assert(AnkiVocabStore::toggleDefinition(ctx, "placid", "placid", "Oxford", "Peaceful.", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Added);
    const std::string csvRebuiltMissing = readFileText(Storage.mapPath(AnkiVocabStore::SD_CSV_PATH));
    assert(csvRebuiltMissing.find("serene") != std::string::npos);
    assert(csvRebuiltMissing.find("placid") != std::string::npos);

    // Simulated interrupted atomicReplace leaving only vocabulary.csv.bak
    const std::string bakCsv = std::string(AnkiVocabStore::SD_CSV_PATH) + ".bak";
    assert(Storage.rename(AnkiVocabStore::SD_CSV_PATH, bakCsv.c_str()));
    assert(AnkiVocabStore::toggleDefinition(ctx, "tranquil", "tranquil", "Oxford", "Quiet.", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Added);
    const std::string csvRecoveredBak = readFileText(Storage.mapPath(AnkiVocabStore::SD_CSV_PATH));
    assert(csvRecoveredBak.find("serene") != std::string::npos);
    assert(csvRecoveredBak.find("placid") != std::string::npos);
    assert(csvRecoveredBak.find("tranquil") != std::string::npos);

    // LineReader OOM during toggleDefinition (Pass 1 & Pass 2), deleteCardById, and streamCsvExport
    // must abort cleanly without erasing existing cards, duplicating GUIDs, or advancing the watermark.
    const std::string bigDef(1900, 'm');
    assert(AnkiVocabStore::toggleDefinition(ctx, "bigword", "bigword", "DictA", bigDef, false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Added);
    assert(AnkiVocabStore::toggleDefinition(ctx, "bigword", "bigword", "DictB", bigDef, false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Appended);
    const uint32_t countBeforeOom = AnkiVocabStore::countEntries();
    assert(countBeforeOom == 4);
    const auto statsBeforeOom = AnkiVocabStore::getExportStats();

    // Tight fragmented heap: passes toggleDefinition entry guard (16 KiB free, 4 KiB block)
    // but fails LineReader growing past ~4 KiB for bigword's ~4.1 KiB JSONL record.
    HalMemory::fakeFreeBytes = 17 * 1024;
    HalMemory::fakeLargestBlock = 4096;
    assert(AnkiVocabStore::toggleDefinition(ctx, "bigword", "bigword", "DictC", "Extra.", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Error);
    assert(AnkiVocabStore::toggleDefinition(ctx, "brandnew", "brandnew", "DictA", "New.", false,
                                            AnkiCsvFormat::Basic) == AnkiVocabStore::ToggleResult::Error);
    assert(!AnkiVocabStore::deleteCardById(AnkiCsvFormatter::computeGuid("serene"), AnkiCsvFormat::Basic));
    std::string oomExport;
    uint64_t oomMaxSeq = 0;
    assert(!AnkiVocabStore::streamCsvExport(sink, &oomExport, AnkiCsvFormat::Basic, false, &oomMaxSeq));
    // readWindow must also fail cleanly on LineReader LowMemory rather than returning a partial reversed slice.
    std::vector<AnkiVocabStore::CardSummary> oomWin;
    assert(!AnkiVocabStore::readWindow(0, 8, oomWin, countBeforeOom));
    assert(oomWin.empty());

    // Restore heap and prove zero cards were lost, zero duplicates added, watermark unchanged.
    HalMemory::fakeFreeBytes = 256 * 1024;
    HalMemory::fakeLargestBlock = 128 * 1024;
    assert(AnkiVocabStore::countEntries() == countBeforeOom);
    assert(AnkiVocabStore::isSaved("bigword", "DictA"));
    assert(AnkiVocabStore::isSaved("bigword", "DictB"));
    assert(!AnkiVocabStore::isSaved("bigword", "DictC"));
    assert(!AnkiVocabStore::isSaved("brandnew", "DictA"));
    assert(AnkiVocabStore::isSaved("serene", "Oxford"));
    assert(AnkiVocabStore::getExportStats().newCount == statsBeforeOom.newCount);

    // Verify lightweight summary window still reports exact metadata without parsing full definition bodies.
    std::vector<AnkiVocabStore::CardSummary> okWin;
    assert(AnkiVocabStore::readWindow(0, 8, okWin));
    assert(okWin.size() == countBeforeOom);
    assert(okWin[0].word == "bigword" && okWin[0].firstDict == "DictA" && okWin[0].defCount == 2);
  }

  // 3. extractDictionaryPagesPlainText: RTL logical ordering, non-zero visual paragraph start,
  // tight inline spans, CJK characters, and discretionary hyphens.
  {
    std::vector<std::unique_ptr<Page>> pages;
    auto p = std::make_unique<Page>();

    // Line 1: inline span ("adj." + "," with zero source gap) + hyphenated word ("ephem-" + "eral")
    auto b1 = std::make_unique<TextBlock>();
    b1->items = {
        {"adj.", {0, 4}, true, false},
        {",", {4, 5}, false, false},
        {"ephem-", {6, 11}, false, true},
    };
    p->elements.push_back(std::make_unique<PageLine>(std::move(b1)));

    // Line 2: continuation of hyphenated word + tight CJK tokens
    auto b2 = std::make_unique<TextBlock>();
    b2->items = {
        {"eral", {11, 15}, false, false},
        {"日", {16, 17}, false, false},
        {"本", {17, 18}, false, false},
    };
    p->elements.push_back(std::make_unique<PageLine>(std::move(b2)));

    // Line 3: RTL line stored in visual (reversed) order with paragraph start on last visual word
    auto b3 = std::make_unique<TextBlock>();
    b3->style.isRtl = true;
    b3->items = {
        {"עולם", {25, 29}, false, false},
        {"שלום", {20, 24}, true, false},
    };
    p->elements.push_back(std::make_unique<PageLine>(std::move(b3)));

    pages.push_back(std::move(p));
    const std::string extracted = extractDictionaryPagesPlainText(pages, 1024);
    assert(extracted == "adj., ephemeral 日本\nשלום עולם");
  }

  return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="anki-vocab-test-") as tmp:
    tmp_path = Path(tmp)
    stubs_dir = tmp_path / "stubs"
    sd_dir = tmp_path / "sd"
    sd_dir.mkdir()
    for rel, content in STUBS.items():
        target = stubs_dir / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(content)
    src = tmp_path / "test.cpp"
    exe = tmp_path / "test"
    dict_html_src = (ROOT / "src/util/DictHtmlPages.cpp").read_text()
    fn_sig = "std::string extractDictionaryPagesPlainText("
    fn_start = dict_html_src.index(fn_sig)
    fn_body = dict_html_src[fn_start:]
    src.write_text(HARNESS.replace("/*EXTRACT_PAGES_FN*/", fn_body))
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(stubs_dir),
        "-I", str(ROOT / "src"),
        "-I", str(ROOT / "lib/Epub"),
        "-I", str(ROOT / "lib/Fnv1a"),
        "-I", str(ROOT / "lib/Memory"),
        "-I", str(ROOT / "lib/Utf8"),
        str(src),
        str(ROOT / "src/clippings/ClippingText.cpp"),
        str(ROOT / "src/vocabulary/AnkiCsvFormatter.cpp"),
        str(ROOT / "src/vocabulary/AnkiVocabStore.cpp"),
        str(ROOT / "src/util/HtmlToPlainText.cpp"),
        str(ROOT / "src/util/StringUtils.cpp"),
        str(ROOT / "lib/Epub/Epub/htmlEntities.cpp"),
        str(ROOT / "lib/Utf8/Utf8.cpp"),
        "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe), str(sd_dir)], check=True)

print("Anki CSV formatter and store end-to-end checks passed")
