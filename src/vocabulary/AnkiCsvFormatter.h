#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

enum class AnkiCsvFormat : uint8_t {
  Basic = 0,       // GUID, Front (word + context), Back (definitions + source), Tags, Deck
  Structured = 1,  // GUID, Word, Headword, Sentence, Definition, Book, Author, Dictionary, Tags, Deck
};

struct AnkiDefinition {
  std::string dictionary;
  std::string text;
};

struct AnkiCard {
  std::string id;  // deterministic "cp-<16 hex>" GUID from normalized word
  uint64_t seq = 0;
  uint32_t timestamp = 0;
  std::string word;
  std::string headword;
  std::string sentence;
  std::string book;
  std::string author;
  std::vector<AnkiDefinition> definitions;
};

// Pure string/CSV/JSONL formatting for curated Anki vocabulary cards.
// No HAL, SD, or StarDict dependencies so every edge case is host-testable.
namespace AnkiCsvFormatter {

inline constexpr size_t MAX_WORD_BYTES = 160;
inline constexpr size_t MAX_SENTENCE_BYTES = 320;
inline constexpr size_t MAX_DEFINITION_BYTES = 2048;
inline constexpr size_t MAX_METADATA_BYTES = 160;
inline constexpr size_t MAX_BOOK_BYTES = 256;
inline constexpr size_t MAX_DICT_NAME_BYTES = 96;
inline constexpr size_t MAX_DEFS_PER_CARD = 8;

// Strip leading/trailing whitespace and punctuation while preserving letter case
// for clean display ("“charm.”" -> "charm").
std::string stripEdgePunctuation(std::string_view word);

// Strip edge punctuation/whitespace and Unicode-lowercase for deduplicating word keys.
std::string normalizeWordKey(std::string_view word);

// Deterministic ASCII GUID ("cp-<16 lowercase hex>") derived via FNV-1a 64.
std::string computeGuid(std::string_view word);

// Convert HTML (when isHtml) to plain text, strip plain-headword markers,
// trim whitespace, and truncate cleanly on a UTF-8 word/newline boundary.
// Streams plain text up to maxBytes without duplicating large 64 KiB inputs.
std::string sanitizePlainText(std::string_view raw, bool isHtml, size_t maxBytes, char plainHeadwordMarker = '\x01');

// Sanitize a book title or dictionary name for space-free Anki hierarchical tags.
std::string sanitizeTag(std::string_view raw);

// Escape &, <, > for HTML; optionally convert \r\n/\n to <br> and \t to space.
void appendEscapedHtml(std::string& out, std::string_view text, bool newlinesToBr);

// HTML-escape sentence and bold the first occurrence of word (case-insensitive ASCII).
void appendBoldedSentenceHtml(std::string& out, std::string_view sentence, std::string_view word);

// Append one RFC-4180 CSV field, quoting whenever delimiters, quotes, newlines,
// or (for column 1) a leading '#' appear.
void appendCsvField(std::string& out, std::string_view field, bool isFirstColumn);

// Anki rslib #header block (with trailing newline) for the selected format.
const char* csvHeader(AnkiCsvFormat format);

// Format one complete single-line CSV row (with trailing '\n') into `out`.
void formatCsvRow(const AnkiCard& card, AnkiCsvFormat format, std::string& out);

// Serialize one AnkiCard to a single compact UTF-8 JSON line (with trailing '\n').
void serializeJsonLine(const AnkiCard& card, std::string& out);

// Parse one AnkiCard JSON line produced by serializeJsonLine(). Returns false on invalid input.
bool parseJsonLine(std::string_view line, AnkiCard& out);

// Fast zero-definition scanner that extracts only id and seq from a JSONL line
// without allocating definition strings (used for counting, stats, and window skips).
bool extractJsonIdAndSeq(std::string_view line, std::string& idOut, uint64_t& seqOut);

// Lightweight summary scanner that extracts id, word, book, first dictionary,
// and definition count while skipping all definition body text ("t").
bool extractJsonCardSummary(std::string_view line, std::string& idOut, std::string& wordOut, std::string& bookOut,
                            std::string& firstDictOut, uint16_t& defCountOut);

// Lightweight membership check: true when a JSONL line matches targetId and
// contains targetDictName (ASCII case-insensitive), skipping all definition text.
bool jsonLineHasDictionary(std::string_view line, std::string_view targetId, std::string_view targetDictName);

}  // namespace AnkiCsvFormatter
