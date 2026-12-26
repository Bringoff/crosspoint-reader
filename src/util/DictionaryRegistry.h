#pragma once

#include <cstddef>
#include <string>
#include <vector>

// One StarDict dictionary found under /dictionaries or /.dictionaries: a
// subfolder holding <stem>.idx plus <stem>.dict or <stem>.dict.dz.
struct DictionaryEntry {
  std::string name;         // subfolder name (shown to the user, stored in settings)
  std::string stem;         // index basename without .idx
  std::string displayName;  // catalog-wide disambiguated .ifo bookname= (populated by orderedForLookup)
};

// Configured dictionary entry combining SD discovery with persisted order and enabled state.
struct ConfiguredDictionary {
  std::string name;         // subfolder name ("oxford-learners" or "fr/larousse")
  std::string stem;         // index basename without .idx
  std::string displayName;  // .ifo bookname= (populated when requested), falling back to name
  bool enabled = true;
};

namespace DictionaryRegistry {

// Buffer size, in bytes with the terminator, for a dictionary folder name or
// index stem read from the SD card. SETTINGS.dictionaryName is the same size,
// so every folder the registry lists can be stored as the selected dictionary.
inline constexpr size_t MAX_NAME_BYTES = 128;

// Persisted JSON array of {"name":"...","enabled":true|false} in priority order.
inline constexpr const char* CONFIG_PATH = "/.crosspoint/dictionaries.json";
inline constexpr size_t MAX_CONFIGURED = 32;

// Scan /dictionaries/*/ and /.dictionaries/*/ (plus 2-level <lang>/<name>/
// subfolders) for dictionaries. Folders with multiple index stems are ambiguous
// and skipped. Result is deduplicated and sorted case-insensitively by name.
void discover(std::vector<DictionaryEntry>& out);

// Load discovered dictionaries merged with /.crosspoint/dictionaries.json
// (saved order + enabled flags; new SD dictionaries appended enabled by default).
// Falls back to legacyPreferredName first when no config file exists yet.
void loadConfigured(const char* legacyPreferredName, std::vector<ConfiguredDictionary>& out,
                    bool includeDisplayNames = false);

// Atomically persist dictionary order and enabled flags to CONFIG_PATH.
bool saveConfigured(const std::vector<ConfiguredDictionary>& items);

// Discover enabled local dictionaries ordered for lookup: respects configured
// order from CONFIG_PATH (or legacyPreferredName first when unconfigured),
// prioritizing enabled <lang>/ subfolders matching bookLanguage while keeping
// relative configured order within each tier.
void orderedForLookup(const char* preferredName, const char* bookLanguage, std::vector<DictionaryEntry>& out);

// Fast check whether at least one valid StarDict dictionary exists on SD.
bool hasAnyDictionary();

// True if at least one installed dictionary is currently enabled for lookup.
bool hasEnabledDictionary();

// Resolve a folder name ("<folder>" or "<lang>/<folder>") to its extensionless
// base path ("/dictionaries/<folder>/<stem>" or "/.dictionaries/<folder>/<stem>").
// Returns false if the folder holds no usable dictionary in either root.
bool resolveBasePath(const char* folderName, std::string& basePathOut);

}  // namespace DictionaryRegistry
