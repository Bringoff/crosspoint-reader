#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Pure string lemmatization/deconjugation candidates for StarDict fallback
// lookup after exact and .syn probes miss. All rule tables live in constexpr
// flash storage (.rodata) with no HAL or SD dependencies.
namespace InflectionRules {

inline constexpr size_t MAX_VARIANTS = 12;
inline constexpr size_t MAX_KOREAN_VARIANTS = 24;

enum class Language : uint8_t {
  Generic,  // English fallback rules
  French,
  German,
  Spanish,
  Italian,
  Portuguese,
  Russian,
  Korean,
};

// Map a BCP-47 or ISO 639-1/639-2 tag ("fr", "fr-FR", "deu", "ger", "ru",
// "ko") to a rule set. Unrecognized tags map to Generic.
Language languageFromCode(const char* code);

// Pick the best inflection rule set using script detection first (Hangul ->
// Korean, Cyrillic -> Russian), then the book's language tag, then a dictionary
// folder language prefix ("fr/larousse" -> French), falling back to Generic.
Language resolveLanguage(const char* bookLanguage, const char* folderName, const std::string& word);

// Fill `out` with lemma candidates in probe order. `word` should be a cleaned
// lookup key (Dictionary::cleanWord). Clears `out`, never emits `word` itself
// or duplicates, and caps the list so SD index probes stay bounded.
void variants(Language language, const std::string& word, std::vector<std::string>& out);

}  // namespace InflectionRules
