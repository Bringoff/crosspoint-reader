#include "DictionaryRegistry.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Utf8.h>

#include <algorithm>
#include <cctype>
#include <cstring>

#include "StringUtils.h"

namespace DictionaryRegistry {
namespace {

// Dictionaries are looked up in both roots, in order. The hidden variant
// lets users keep the folder out of the file browser (hidden by default,
// see FileBrowserActivity's showHiddenFiles check).
constexpr const char* DICT_ROOTS[] = {"/dictionaries", "/.dictionaries"};
constexpr const char* CONFIG_TMP_PATH = "/.crosspoint/dictionaries.json.tmp";
constexpr const char* CONFIG_BAK_PATH = "/.crosspoint/dictionaries.json.bak";
constexpr size_t MAX_CONFIG_FILE_BYTES = 8 * 1024;

struct SavedConfigEntry {
  std::string name;
  bool enabled = true;
};

void recoverConfigBackupIfNeeded() {
  if (!Storage.exists(CONFIG_PATH) && Storage.exists(CONFIG_BAK_PATH)) {
    Storage.rename(CONFIG_BAK_PATH, CONFIG_PATH);
  }
}

void skipWs(const std::string& s, size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
}

bool parseJsonString(const std::string& s, size_t& i, std::string& out) {
  out.clear();
  if (i >= s.size() || s[i] != '"') return false;
  ++i;
  while (i < s.size()) {
    const char c = s[i++];
    if (c == '"') return true;
    if (c == '\\') {
      if (i >= s.size()) return false;
      const char esc = s[i++];
      switch (esc) {
        case '"':
        case '\\':
        case '/':
          out.push_back(esc);
          break;
        case 'n':
          out.push_back('\n');
          break;
        case 'r':
          out.push_back('\r');
          break;
        case 't':
          out.push_back('\t');
          break;
        default:
          out.push_back(esc);
          break;
      }
      continue;
    }
    if (out.size() < MAX_NAME_BYTES) out.push_back(c);
  }
  return false;
}

void appendJsonEscaped(std::string& out, const std::string& s) {
  out.push_back('"');
  for (const char c : s) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
      out.push_back(c);
    } else if (static_cast<unsigned char>(c) >= 0x20) {
      out.push_back(c);
    }
  }
  out.push_back('"');
}

bool readConfigFile(std::vector<SavedConfigEntry>& out) {
  out.clear();
  recoverConfigBackupIfNeeded();
  if (!Storage.exists(CONFIG_PATH)) return false;

  std::string raw;
  if (!Storage.readFileToString("DREG", CONFIG_PATH, MAX_CONFIG_FILE_BYTES, raw)) {
    HalFile check;
    if (Storage.openFileForRead("DREG", CONFIG_PATH, check)) {
      const bool isEmpty = check.fileSize() == 0;
      check.close();
      return isEmpty;
    }
    return false;
  }

  size_t i = 0;
  skipWs(raw, i);
  if (i >= raw.size() || raw[i] != '[') return false;
  ++i;

  while (i < raw.size() && out.size() < MAX_CONFIGURED) {
    skipWs(raw, i);
    if (i < raw.size() && raw[i] == ']') break;
    if (i < raw.size() && raw[i] == ',') {
      ++i;
      continue;
    }
    if (i >= raw.size() || raw[i] != '{') break;
    ++i;

    SavedConfigEntry entry;
    bool hasName = false;
    while (i < raw.size()) {
      skipWs(raw, i);
      if (i < raw.size() && raw[i] == '}') {
        ++i;
        break;
      }
      if (i < raw.size() && raw[i] == ',') {
        ++i;
        continue;
      }
      std::string key;
      if (!parseJsonString(raw, i, key)) return !out.empty();
      skipWs(raw, i);
      if (i >= raw.size() || raw[i] != ':') return !out.empty();
      ++i;
      skipWs(raw, i);
      if (key == "name") {
        if (!parseJsonString(raw, i, entry.name)) return !out.empty();
        hasName = !entry.name.empty();
      } else if (key == "enabled") {
        if (raw.compare(i, 4, "true") == 0) {
          entry.enabled = true;
          i += 4;
        } else if (raw.compare(i, 5, "false") == 0) {
          entry.enabled = false;
          i += 5;
        } else if (i < raw.size() && (raw[i] == '0' || raw[i] == '1')) {
          entry.enabled = raw[i++] == '1';
        } else {
          return !out.empty();
        }
      } else {
        // Skip unknown primitive/string value cleanly.
        if (i < raw.size() && raw[i] == '"') {
          std::string ignored;
          if (!parseJsonString(raw, i, ignored)) return !out.empty();
        } else {
          while (i < raw.size() && raw[i] != ',' && raw[i] != '}') ++i;
        }
      }
    }
    if (hasName) out.push_back(std::move(entry));
  }
  return true;
}

// Read bookname= from <basePath>.ifo with bounded stack buffers (192 bytes).
// Matches Dictionary::readIfoFacts(): trims whitespace and UTF-8-truncates at 63 bytes
// instead of discarding long titles.
std::string readIfoBookName(const std::string& basePath, const std::string& fallbackName) {
  const std::string ifoPath = basePath + ".ifo";
  if (!Storage.exists(ifoPath.c_str())) return fallbackName;

  HalFile file;
  if (!Storage.openFileForRead("DREG", ifoPath.c_str(), file)) return fallbackName;

  constexpr size_t MAX_BOOKNAME_BYTES = 63;
  char chunk[96];
  char line[96];
  size_t lineLen = 0;
  std::string result;

  const auto finishLine = [&]() -> bool {
    if (lineLen > 0) {
      while (lineLen > 0 && (line[lineLen - 1] == '\r' || line[lineLen - 1] == ' ' || line[lineLen - 1] == '\t')) {
        lineLen--;
      }
      line[lineLen] = '\0';
      if (strncmp(line, "bookname=", 9) == 0) {
        const char* val = line + 9;
        while (*val == ' ' || *val == '\t') ++val;
        const size_t valLen = strlen(val);
        if (valLen > 0) {
          const size_t kept = valLen <= MAX_BOOKNAME_BYTES
                                  ? valLen
                                  : static_cast<size_t>(utf8SafeTruncateBuffer(val, MAX_BOOKNAME_BYTES));
          result.assign(val, kept);
          return !result.empty();
        }
      }
    }
    lineLen = 0;
    return false;
  };

  while (true) {
    const int n = file.read(chunk, sizeof(chunk));
    if (n <= 0) break;
    for (int i = 0; i < n; ++i) {
      if (chunk[i] == '\n') {
        if (finishLine()) {
          file.close();
          return result;
        }
      } else if (lineLen + 1 < sizeof(line)) {
        line[lineLen++] = chunk[i];
      }
    }
  }
  finishLine();
  file.close();
  return result.empty() ? fallbackName : result;
}

// Find the single .idx stem inside one dictionary folder. Returns false when
// the folder holds no .idx or more than one distinct stem (ambiguous).
// Uses a single stack name buffer so nested calls stay under the 256-byte limit.
bool findStem(const char* folderPath, std::string& stemOut) {
  auto dir = Storage.open(folderPath);
  if (!dir || !dir.isDirectory()) return false;

  dir.rewindDirectory();
  char name[MAX_NAME_BYTES];
  std::string foundStem;
  for (auto entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    entry.getName(name, sizeof(name));
    // Skip macOS metadata files (AppleDouble resource forks)
    if (entry.isDirectory() || strncmp(name, "._", 2) == 0) continue;

    const size_t len = strlen(name);
    if (len <= 4 || strcmp(name + len - 4, ".idx") != 0) continue;

    name[len - 4] = '\0';
    if (!foundStem.empty() && foundStem != name) {
      LOG_DBG("DREG", "Skipping %s: multiple index stems found", folderPath);
      return false;
    }
    foundStem = name;
  }

  if (foundStem.empty()) return false;

  // Require dictionary data next to the index, so folders holding only an
  // .idx never surface as selectable dictionaries that fail at lookup time.
  const std::string base = std::string(folderPath) + "/" + foundStem;
  if (!Storage.exists((base + ".dict").c_str()) && !Storage.exists((base + ".dict.dz").c_str())) {
    LOG_DBG("DREG", "Skipping %s: no .dict or .dict.dz", folderPath);
    return false;
  }

  stemOut = std::move(foundStem);
  return true;
}

bool isValidFolderName(const char* folderName) {
  if (!folderName || folderName[0] == '\0' || folderName[0] == '.' || folderName[0] == '/') return false;
  if (strchr(folderName, '\\') != nullptr) return false;

  const char* slash = strchr(folderName, '/');
  if (!slash) return true;
  // Allow at most one "<lang>/<child>" separator, rejecting empty segments or
  // dot-prefixed segments ("../", "/.", "en/.hidden").
  const char* child = slash + 1;
  if (child[0] == '\0' || child[0] == '.' || strchr(child, '/') != nullptr) return false;
  return true;
}

bool hasDuplicateName(const std::vector<DictionaryEntry>& entries, const char* name) {
  return std::any_of(entries.begin(), entries.end(), [name](const DictionaryEntry& existing) {
    return StringUtils::asciiCaseCmp(existing.name.c_str(), name) == 0;
  });
}

void appendUnique(std::vector<DictionaryEntry>& out, std::string name, std::string stem) {
  if (name.size() >= MAX_NAME_BYTES) return;
  if (hasDuplicateName(out, name.c_str())) return;
  DictionaryEntry e;
  e.name = std::move(name);
  e.stem = std::move(stem);
  out.push_back(std::move(e));
}

bool extractLanguagePrefix(const char* bookLanguage, char* out, const size_t outSize) {
  if (!bookLanguage || bookLanguage[0] == '\0' || outSize < 4) return false;
  while (*bookLanguage == ' ' || *bookLanguage == '\t') bookLanguage++;
  size_t len = 0;
  while (bookLanguage[len] != '\0' && bookLanguage[len] != '-' && bookLanguage[len] != '_' &&
         bookLanguage[len] != ' ') {
    if (len + 1 >= outSize) break;
    out[len] = static_cast<char>(std::tolower(static_cast<unsigned char>(bookLanguage[len])));
    len++;
  }
  out[len] = '\0';
  return len >= 2;
}

bool matchesLanguageFolder(const std::string& entryName, const char* langPrefix) {
  if (!langPrefix || langPrefix[0] == '\0') return false;
  const size_t slash = entryName.find('/');
  if (slash == std::string::npos || slash == 0) return false;
  const size_t prefixLen = strlen(langPrefix);
  if (slash != prefixLen) return false;
  for (size_t i = 0; i < prefixLen; i++) {
    if (std::tolower(static_cast<unsigned char>(entryName[i])) != static_cast<unsigned char>(langPrefix[i])) {
      return false;
    }
  }
  return true;
}

}  // namespace

void discover(std::vector<DictionaryEntry>& out) {
  out.clear();
  out.reserve(8);

  for (const char* dictRoot : DICT_ROOTS) {
    auto rootDir = Storage.open(dictRoot);
    if (!rootDir || !rootDir.isDirectory()) {
      LOG_DBG("DREG", "No %s directory on SD card", dictRoot);
      continue;
    }

    rootDir.rewindDirectory();
    char name[MAX_NAME_BYTES];
    for (auto entry = rootDir.openNextFile(); entry; entry = rootDir.openNextFile()) {
      entry.getName(name, sizeof(name));
      if (!entry.isDirectory() || name[0] == '.') continue;

      std::string folderPath = std::string(dictRoot) + "/" + name;
      std::string stem;
      if (findStem(folderPath.c_str(), stem)) {
        appendUnique(out, name, std::move(stem));
        LOG_DBG("DREG", "Found dictionary: %s", name);
        continue;
      }

      // Check one level deeper for optional <lang>/<name>/ organization.
      const std::string parentName(name);
      auto subDir = Storage.open(folderPath.c_str());
      if (!subDir || !subDir.isDirectory()) continue;
      subDir.rewindDirectory();
      for (auto child = subDir.openNextFile(); child; child = subDir.openNextFile()) {
        child.getName(name, sizeof(name));
        if (!child.isDirectory() || name[0] == '.') continue;
        std::string childPath = folderPath + "/" + name;
        std::string childStem;
        if (!findStem(childPath.c_str(), childStem)) continue;
        std::string relName = parentName + "/" + name;
        appendUnique(out, std::move(relName), std::move(childStem));
        LOG_DBG("DREG", "Found dictionary: %s/%s", parentName.c_str(), name);
      }
    }
  }

  // Case-insensitive sort by folder name (matches FileBrowserActivity ordering).
  std::sort(out.begin(), out.end(), [](const DictionaryEntry& a, const DictionaryEntry& b) {
    return StringUtils::asciiCaseCmp(a.name.c_str(), b.name.c_str()) < 0;
  });
}

void loadConfigured(const char* legacyPreferredName, std::vector<ConfiguredDictionary>& out,
                    const bool includeDisplayNames) {
  std::vector<DictionaryEntry> discovered;
  discover(discovered);

  out.clear();
  if (discovered.empty()) return;
  out.reserve(std::min(discovered.size(), MAX_CONFIGURED));

  std::vector<SavedConfigEntry> saved;
  const bool hasConfig = readConfigFile(saved);

  std::vector<bool> used(discovered.size(), false);
  const auto findDiscovered = [&](const char* name) -> int {
    for (size_t i = 0; i < discovered.size(); ++i) {
      if (!used[i] && StringUtils::asciiCaseCmp(discovered[i].name.c_str(), name) == 0) {
        return static_cast<int>(i);
      }
    }
    return -1;
  };

  if (hasConfig) {
    for (const auto& cfg : saved) {
      if (out.size() >= MAX_CONFIGURED) break;
      const int idx = findDiscovered(cfg.name.c_str());
      if (idx < 0) continue;
      used[static_cast<size_t>(idx)] = true;
      out.push_back(
          {discovered[static_cast<size_t>(idx)].name, discovered[static_cast<size_t>(idx)].stem, {}, cfg.enabled});
    }
  } else if (legacyPreferredName && legacyPreferredName[0] != '\0') {
    const int idx = findDiscovered(legacyPreferredName);
    if (idx >= 0) {
      used[static_cast<size_t>(idx)] = true;
      out.push_back({discovered[static_cast<size_t>(idx)].name, discovered[static_cast<size_t>(idx)].stem, {}, true});
    }
  }

  // Append newly discovered dictionaries in alphabetical order, enabled by default.
  for (size_t i = 0; i < discovered.size() && out.size() < MAX_CONFIGURED; ++i) {
    if (used[i]) continue;
    out.push_back({discovered[i].name, discovered[i].stem, {}, true});
  }

  if (includeDisplayNames) {
    std::string basePath;
    for (auto& item : out) {
      if (resolveBasePath(item.name.c_str(), basePath)) {
        item.displayName = readIfoBookName(basePath, item.name);
      } else {
        item.displayName = item.name;
      }
    }
    // Disambiguate duplicate display names so the settings list and web UI stay distinct.
    std::vector<bool> dup(out.size(), false);
    for (size_t i = 0; i < out.size(); ++i) {
      for (size_t j = i + 1; j < out.size(); ++j) {
        if (out[i].displayName == out[j].displayName) dup[i] = dup[j] = true;
      }
    }
    for (size_t i = 0; i < out.size(); ++i) {
      if (dup[i]) out[i].displayName += " (" + out[i].name + ")";
    }
  }
}

bool saveConfigured(const std::vector<ConfiguredDictionary>& items) {
  Storage.mkdir("/.crosspoint");
  std::string json;
  json.reserve(items.size() * 48 + 4);
  json.push_back('[');
  const size_t count = std::min(items.size(), MAX_CONFIGURED);
  for (size_t i = 0; i < count; ++i) {
    if (i > 0) json.push_back(',');
    json += "{\"name\":";
    appendJsonEscaped(json, items[i].name);
    json += ",\"enabled\":";
    json += items[i].enabled ? "true" : "false";
    json.push_back('}');
  }
  json += "]\n";

  bool ok = false;
  bool closed = false;
  {
    HalFile tmp;
    if (!Storage.openFileForWrite("DREG", CONFIG_TMP_PATH, tmp)) return false;
    ok = tmp.write(json.data(), json.size()) == static_cast<int>(json.size());
    closed = tmp.close();
  }
  if (!ok || !closed) {
    Storage.remove(CONFIG_TMP_PATH);
    return false;
  }

  if (!Storage.replaceFile(CONFIG_TMP_PATH, CONFIG_PATH)) {
    Storage.remove(CONFIG_TMP_PATH);
    return false;
  }
  return true;
}

void orderedForLookup(const char* preferredName, const char* bookLanguage, std::vector<DictionaryEntry>& out) {
  std::vector<ConfiguredDictionary> configured;
  loadConfigured(preferredName, configured, /*includeDisplayNames=*/true);

  out.clear();
  out.reserve(configured.size());
  for (auto& item : configured) {
    if (!item.enabled) continue;
    out.push_back({std::move(item.name), std::move(item.stem), std::move(item.displayName)});
  }

  char langPrefix[8] = {};
  const bool hasLang = extractLanguagePrefix(bookLanguage, langPrefix, sizeof(langPrefix));
  if (!hasLang || out.size() <= 1) return;

  // Keep user's exact configured order within each tier; promote enabled <lang>/
  // dictionaries matching the current book's language ahead of other tiers.
  std::stable_sort(out.begin(), out.end(), [&](const DictionaryEntry& a, const DictionaryEntry& b) {
    return matchesLanguageFolder(a.name, langPrefix) && !matchesLanguageFolder(b.name, langPrefix);
  });
}

bool hasEnabledDictionary() {
  recoverConfigBackupIfNeeded();
  if (!Storage.exists(CONFIG_PATH)) return hasAnyDictionary();

  std::vector<ConfiguredDictionary> configured;
  loadConfigured("", configured, /*includeDisplayNames=*/false);
  return std::any_of(configured.begin(), configured.end(),
                     [](const ConfiguredDictionary& item) { return item.enabled; });
}

bool hasAnyDictionary() {
  for (const char* dictRoot : DICT_ROOTS) {
    auto rootDir = Storage.open(dictRoot);
    if (!rootDir || !rootDir.isDirectory()) continue;

    rootDir.rewindDirectory();
    char name[MAX_NAME_BYTES];
    for (auto entry = rootDir.openNextFile(); entry; entry = rootDir.openNextFile()) {
      entry.getName(name, sizeof(name));
      if (!entry.isDirectory() || name[0] == '.') continue;

      std::string folderPath = std::string(dictRoot) + "/" + name;
      std::string stem;
      if (findStem(folderPath.c_str(), stem)) return true;

      auto subDir = Storage.open(folderPath.c_str());
      if (!subDir || !subDir.isDirectory()) continue;
      subDir.rewindDirectory();
      for (auto child = subDir.openNextFile(); child; child = subDir.openNextFile()) {
        child.getName(name, sizeof(name));
        if (!child.isDirectory() || name[0] == '.') continue;
        std::string childPath = folderPath + "/" + name;
        if (findStem(childPath.c_str(), stem)) return true;
      }
    }
  }
  return false;
}

bool resolveBasePath(const char* folderName, std::string& basePathOut) {
  if (!isValidFolderName(folderName)) return false;

  for (const char* dictRoot : DICT_ROOTS) {
    std::string folderPath = std::string(dictRoot) + "/" + folderName;
    std::string stem;
    if (!findStem(folderPath.c_str(), stem)) continue;
    basePathOut = folderPath + "/" + stem;
    return true;
  }
  return false;
}

}  // namespace DictionaryRegistry
