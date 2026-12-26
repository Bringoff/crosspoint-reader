#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// One selectable sense/definition extracted from a StarDict entry for the
// on-device Sense Picker (long-press "+ Save").
struct DefinitionSense {
  std::string title;    // Short row title (e.g. "1. noun" or "2. verb")
  std::string preview;  // Compact 1-line meaning preview for the list subtitle
  std::string text;     // Full clean sense text saved into the Anki card
};

namespace DefinitionSenses {

inline constexpr size_t MAX_SENSES = 24;
inline constexpr size_t MAX_SENSE_TEXT_BYTES = 2048;
inline constexpr size_t MAX_TOTAL_SENSE_BYTES = 16 * 1024;
inline constexpr size_t MAX_PREVIEW_BYTES = 96;

// Split plain-text definition content (which may contain DICTIONARY_PLAIN_HEADWORD_MARKER
// '\x01' headword labels) into individual selectable senses. Handles:
//   - Multiple StarDict .idx/.syn entries marked by '\x01'
//   - Part-of-speech sections + numbered senses (Oxford, WordNet, Webster 1913, HTML lists)
//   - Longman '//' sense separators
//   - Blank-line paragraph fallback
// Returns the number of extracted senses (capped at MAX_SENSES).
size_t split(std::string_view plainDefinition, std::vector<DefinitionSense>& out, char headwordMarker = '\x01');

}  // namespace DefinitionSenses
