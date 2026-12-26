#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "AnkiCsvFormatter.h"
#include "VocabularyStore.h"

// Persistent curated Anki vocabulary store.
//
// Canonical structured records live in /.crosspoint/anki_vocab.jsonl (O(1)
// append for new words, atomic streaming rewrite on merge/delete). A ready-to-
// import /anki/vocabulary.csv on SD stays synced automatically, and the Wi-Fi
// Web UI can stream Basic or Structured exports with an incremental watermark.
class AnkiVocabStore {
 public:
  static constexpr const char* STORE_PATH = "/.crosspoint/anki_vocab.jsonl";
  static constexpr const char* WATERMARK_PATH = "/.crosspoint/anki_export.state";
  static constexpr const char* SD_CSV_DIR = "/anki";
  static constexpr const char* SD_CSV_PATH = "/anki/vocabulary.csv";

  enum class SaveMode : uint8_t {
    Toggle,        // remove if (word, dictionary) already exists, otherwise add/append
    ReplaceOrAdd,  // replace existing (word, dictionary) definition text, otherwise add/append
  };

  enum class ToggleResult : uint8_t {
    Added,     // created a new word entry
    Appended,  // appended another dictionary's definition to an existing word
    Updated,   // replaced an already-saved (word, dictionary) definition
    Removed,   // toggled off an already-saved (word, dictionary) definition
    Error,     // IO or low-memory failure
  };

  struct CardSummary {
    std::string id;
    std::string word;
    std::string book;
    std::string firstDict;
    uint16_t defCount = 0;
  };

  struct ExportStats {
    uint32_t totalCount = 0;
    uint32_t newCount = 0;
    uint64_t maxSeq = 0;
  };

  // Map SETTINGS.ankiCsvFormat (0 = Basic, 1 = Structured) to AnkiCsvFormat.
  static AnkiCsvFormat formatFromSetting(uint8_t settingValue) {
    return settingValue == 1 ? AnkiCsvFormat::Structured : AnkiCsvFormat::Basic;
  }

  // Regenerate /anki/vocabulary.csv when the format setting changes and either
  // saved words or an existing SD CSV header file is present.
  static bool syncSdCsvForSetting(uint8_t settingValue);

  // Save or toggle one specific (word, dictionary) definition. Adding a second
  // dictionary for an existing word appends into the same card. In Toggle mode,
  // calling again for an already-saved (word, dictionary) removes that
  // definition (or the card if it was the last one); in ReplaceOrAdd mode, it
  // replaces the stored definition text with the newly picked sense/snippet.
  // Keeps /anki/vocabulary.csv synced in csvFormat.
  static ToggleResult toggleDefinition(const VocabularyContext& context, const std::string& word,
                                       const std::string& headword, const std::string& dictName,
                                       std::string_view definition, bool htmlDefinition, AnkiCsvFormat csvFormat,
                                       SaveMode mode = SaveMode::Toggle);

  // True if (word, dictName) is already saved in the canonical store.
  static bool isSaved(const std::string& word, const std::string& dictName);

  // Fast check whether any saved words exist.
  static bool hasAnySavedWords();

  // Total saved word cards in the canonical store.
  static uint32_t countEntries();

  // Read a newest-first window [startIndex, startIndex + maxCount) of compact
  // card summaries using a single streaming pass over SD. Optional knownTotal
  // avoids a redundant counting pass when the caller already knows totalCount.
  static bool readWindow(size_t startIndex, size_t maxCount, std::vector<CardSummary>& out,
                         uint32_t knownTotal = UINT32_MAX);

  // Read one full card by its GUID.
  static bool readCardById(const std::string& id, AnkiCard& out);

  // Delete an entire word card by GUID and refresh /anki/vocabulary.csv.
  static bool deleteCardById(const std::string& id, AnkiCsvFormat csvFormat);

  // Regenerate /anki/vocabulary.csv from the canonical store in csvFormat.
  static bool rebuildSdCsv(AnkiCsvFormat csvFormat);

  // Return total saved cards and count modified after the last incremental export.
  static ExportStats getExportStats();

  // Stream an Anki-ready UTF-8 CSV to writeFn(data, len, ctx). When onlyNew is
  // true, includes only cards with seq > lastExportedSeq. Returns false if
  // writeFn aborts (e.g. disconnected HTTP client); if outMaxSeq is non-null,
  // records the highest exported seq so the caller can commit it via
  // commitExportWatermark() only after final transport flush succeeds.
  static bool streamCsvExport(bool (*writeFn)(const char*, size_t, void*), void* ctx, AnkiCsvFormat format,
                              bool onlyNew, uint64_t* outMaxSeq = nullptr);

  // Persist the highest exported sequence number after a confirmed download.
  static bool commitExportWatermark(uint64_t exportedMaxSeq);
};
