"""Host tests for DictionaryRegistry multi-dictionary discovery, deduplication, ordering, and path validation.

Run: python3 test/test_dictionary_registry.py (requires a C++20 compiler).
"""

from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

STUBS = {
    "Logging.h": r"""
#pragma once
#define LOG_ERR(...) ((void)0)
#define LOG_INF(...) ((void)0)
#define LOG_DBG(...) ((void)0)
""",
    "HalStorage.h": r"""
#pragma once
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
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
  HalFile(HalFile&& o) noexcept
      : fp_(o.fp_), path_(std::move(o.path_)), open_(o.open_), children_(std::move(o.children_)), idx_(o.idx_) {
    o.fp_ = nullptr;
    o.open_ = false;
    o.idx_ = 0;
  }
  HalFile& operator=(HalFile&& o) noexcept {
    if (this != &o) {
      close();
      fp_ = o.fp_;
      path_ = std::move(o.path_);
      open_ = o.open_;
      children_ = std::move(o.children_);
      idx_ = o.idx_;
      o.fp_ = nullptr;
      o.open_ = false;
      o.idx_ = 0;
    }
    return *this;
  }
  explicit HalFile(std::filesystem::path p) : path_(std::move(p)), open_(std::filesystem::exists(path_)) {
    if (open_ && std::filesystem::is_directory(path_)) {
      for (const auto& entry : std::filesystem::directory_iterator(path_)) {
        children_.push_back(entry.path());
      }
    }
  }
  ~HalFile() { close(); }

  explicit operator bool() const { return fp_ != nullptr || open_; }
  bool isDirectory() const { return open_ && std::filesystem::is_directory(path_); }
  void rewindDirectory() { idx_ = 0; }
  HalFile openNextFile() {
    if (idx_ >= children_.size()) return HalFile{};
    return HalFile(children_[idx_++]);
  }
  void getName(char* buf, size_t size) const {
    const std::string name = path_.filename().string();
    std::strncpy(buf, name.c_str(), size - 1);
    buf[size - 1] = '\0';
  }
  bool openFile(const std::filesystem::path& p, const char* mode) {
    close();
    path_ = p;
    fp_ = std::fopen(p.c_str(), mode);
    if (fp_) {
      open_ = true;
      gOpenPaths.push_back(path_);
    }
    return fp_ != nullptr;
  }
  bool close() {
    open_ = false;
    children_.clear();
    idx_ = 0;
    if (!fp_) return true;
    const int rc = std::fclose(fp_);
    fp_ = nullptr;
    auto it = std::find(gOpenPaths.begin(), gOpenPaths.end(), path_);
    if (it != gOpenPaths.end()) gOpenPaths.erase(it);
    return rc == 0;
  }
  int read(void* buf, size_t len) { return fp_ ? static_cast<int>(std::fread(buf, 1, len, fp_)) : -1; }
  int write(const void* buf, size_t len) { return fp_ ? static_cast<int>(std::fwrite(buf, 1, len, fp_)) : -1; }
  size_t fileSize() const {
    if (!fp_) return 0;
    const long cur = std::ftell(fp_);
    std::fseek(fp_, 0, SEEK_END);
    const long end = std::ftell(fp_);
    std::fseek(fp_, cur, SEEK_SET);
    return end < 0 ? 0 : static_cast<size_t>(end);
  }

 private:
  FILE* fp_ = nullptr;
  std::filesystem::path path_;
  bool open_ = false;
  std::vector<std::filesystem::path> children_;
  size_t idx_ = 0;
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
  HalFile open(const char* p) const { return HalFile(mapPath(p)); }
  bool exists(const char* p) const { return std::filesystem::exists(mapPath(p)); }
  bool remove(const char* p) {
    const auto full = mapPath(p);
    assert(std::find(gOpenPaths.begin(), gOpenPaths.end(), full) == gOpenPaths.end());
    std::error_code ec;
    return std::filesystem::remove(full, ec);
  }
  bool rename(const char* from, const char* to) {
    const auto src = mapPath(from);
    const auto dst = mapPath(to);
    assert(std::find(gOpenPaths.begin(), gOpenPaths.end(), src) == gOpenPaths.end());
    assert(std::find(gOpenPaths.begin(), gOpenPaths.end(), dst) == gOpenPaths.end());
    if (std::filesystem::exists(dst)) return false;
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
  bool readFileToString(const char*, const std::string& p, size_t cap, std::string& out) {
    out.clear();
    HalFile f;
    if (!openFileForRead("", p.c_str(), f)) return false;
    const size_t sz = f.fileSize();
    if (sz == 0 || sz > cap) { f.close(); return false; }
    out.assign(sz, '\0');
    const int n = f.read(out.data(), sz);
    f.close();
    if (n != static_cast<int>(sz)) { out.clear(); return false; }
    return true;
  }
  bool openFileForRead(const char*, const char* p, HalFile& f) { return f.openFile(mapPath(p), "rb"); }
  bool openFileForWrite(const char*, const char* p, HalFile& f) {
    const auto full = mapPath(p);
    std::filesystem::create_directories(full.parent_path());
    return f.openFile(full, "wb");
  }
};
inline HalStorage Storage;
""",
}

HARNESS = r"""
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <HalStorage.h>
#include "util/DictionaryRegistry.h"

namespace fs = std::filesystem;

static void touch(const fs::path& p) {
  fs::create_directories(p.parent_path());
  std::ofstream out(p);
  out << "x";
}

int main(int argc, char** argv) {
  assert(argc == 2);
  gFakeSdRoot = argv[1];

  // Initially empty
  assert(!DictionaryRegistry::hasAnyDictionary());

  // Flat dictionary in /dictionaries
  touch(gFakeSdRoot / "dictionaries/webster/web.idx");
  touch(gFakeSdRoot / "dictionaries/webster/web.dict.dz");

  // Duplicate name in /.dictionaries must be deduplicated
  touch(gFakeSdRoot / ".dictionaries/Webster/web2.idx");
  touch(gFakeSdRoot / ".dictionaries/Webster/web2.dict");

  // Hidden-root only dictionary
  touch(gFakeSdRoot / ".dictionaries/oxford/ox.idx");
  touch(gFakeSdRoot / ".dictionaries/oxford/ox.dict");

  // Two-level <lang>/<name> dictionaries
  touch(gFakeSdRoot / "dictionaries/fr/larousse/lar.idx");
  touch(gFakeSdRoot / "dictionaries/fr/larousse/lar.dict.dz");
  touch(gFakeSdRoot / "dictionaries/de/duden/dud.idx");
  touch(gFakeSdRoot / "dictionaries/de/duden/dud.dict");

  // Ambiguous folder (2 .idx stems) must be skipped
  touch(gFakeSdRoot / "dictionaries/ambiguous/a.idx");
  touch(gFakeSdRoot / "dictionaries/ambiguous/b.idx");
  touch(gFakeSdRoot / "dictionaries/ambiguous/a.dict");

  // Missing .dict/.dict.dz must be skipped
  touch(gFakeSdRoot / "dictionaries/nodata/only.idx");

  assert(DictionaryRegistry::hasAnyDictionary());

  std::vector<DictionaryEntry> found;
  DictionaryRegistry::discover(found);
  assert(found.size() == 4);
  assert(found[0].name == "de/duden");
  assert(found[1].name == "fr/larousse");
  assert(found[2].name == "oxford");
  assert(found[3].name == "webster");

  // Ordering without saved config: matching book language <lang>/ first, legacy preferred next, rest alphabetically
  std::vector<DictionaryEntry> ordered;
  DictionaryRegistry::orderedForLookup("webster", "fr-FR", ordered);
  assert(ordered.size() == 4);
  assert(ordered[0].name == "fr/larousse");
  assert(ordered[1].name == "webster");
  assert(ordered[2].name == "de/duden");
  assert(ordered[3].name == "oxford");

  // Add .ifo files (including duplicate bookname to verify disambiguation)
  {
    std::ofstream f1(gFakeSdRoot / "dictionaries/webster/web.ifo");
    f1 << "StarDict's dict ifo file\nbookname=Shared Name\n";
    std::ofstream f2(gFakeSdRoot / ".dictionaries/oxford/ox.ifo");
    f2 << "StarDict's dict ifo file\nbookname=Shared Name\n";
    std::ofstream f3(gFakeSdRoot / "dictionaries/fr/larousse/lar.ifo");
    f3 << "StarDict's dict ifo file\nbookname=Larousse FR\n";
  }

  // Load configured defaults, reorder & disable webster, persist, and reload
  std::vector<ConfiguredDictionary> cfg;
  DictionaryRegistry::loadConfigured("webster", cfg, true);
  assert(cfg.size() == 4);
  assert(cfg[0].name == "webster" && cfg[0].displayName == "Shared Name (webster)");
  assert(cfg[3].name == "oxford" && cfg[3].displayName == "Shared Name (oxford)");
  assert(cfg[2].name == "fr/larousse" && cfg[2].displayName == "Larousse FR");

  // Custom order: oxford (on), de/duden (on), webster (OFF), fr/larousse (on)
  std::vector<ConfiguredDictionary> custom = {
      {"oxford", "ox", "", true},
      {"de/duden", "dud", "", true},
      {"webster", "web", "", false},
      {"fr/larousse", "lar", "", true},
  };
  assert(DictionaryRegistry::saveConfigured(custom));
  assert(DictionaryRegistry::hasEnabledDictionary());

  // English book follows exact custom order and skips disabled webster
  DictionaryRegistry::orderedForLookup("", "en", ordered);
  assert(ordered.size() == 3);
  assert(ordered[0].name == "oxford");
  assert(ordered[1].name == "de/duden");
  assert(ordered[2].name == "fr/larousse");

  // French book promotes enabled fr/larousse while keeping remaining custom order
  DictionaryRegistry::orderedForLookup("", "fr-FR", ordered);
  assert(ordered.size() == 3);
  assert(ordered[0].name == "fr/larousse");
  assert(ordered[1].name == "oxford");
  assert(ordered[2].name == "de/duden");

  // Newly added SD dictionary with a long >95-byte .ifo bookname is truncated cleanly (not discarded)
  // and orderedForLookup() carries catalog-wide displayName.
  touch(gFakeSdRoot / "dictionaries/wordnet/wn.idx");
  touch(gFakeSdRoot / "dictionaries/wordnet/wn.dict.dz");
  {
    std::ofstream ifo(gFakeSdRoot / "dictionaries/wordnet/wn.ifo");
    ifo << "StarDict's dict ifo file\nbookname=   " << std::string(110, 'W') << "   \n";
  }
  DictionaryRegistry::orderedForLookup("", "en", ordered);
  assert(ordered.size() == 4 && ordered[3].name == "wordnet");
  assert(ordered[3].displayName.size() == 63 && ordered[3].displayName == std::string(63, 'W'));

  // Disabling all dictionaries makes hasEnabledDictionary() false while hasAnyDictionary() stays true
  DictionaryRegistry::loadConfigured("", cfg, false);
  for (auto& d : cfg) d.enabled = false;
  assert(DictionaryRegistry::saveConfigured(cfg));
  assert(DictionaryRegistry::hasAnyDictionary());
  assert(!DictionaryRegistry::hasEnabledDictionary());
  DictionaryRegistry::orderedForLookup("", "en", ordered);
  assert(ordered.empty());

  // Simulated interrupted atomic rename (.bak recovery)
  const std::string bakPath = std::string(DictionaryRegistry::CONFIG_PATH) + ".bak";
  assert(Storage.rename(DictionaryRegistry::CONFIG_PATH, bakPath.c_str()));
  assert(!DictionaryRegistry::hasEnabledDictionary());
  assert(Storage.exists(DictionaryRegistry::CONFIG_PATH));

  // Path resolution accepts flat and 2-level <lang>/<name>, rejects traversal
  std::string base;
  assert(DictionaryRegistry::resolveBasePath("webster", base) && base == "/dictionaries/webster/web");
  assert(DictionaryRegistry::resolveBasePath("fr/larousse", base) && base == "/dictionaries/fr/larousse/lar");
  assert(!DictionaryRegistry::resolveBasePath("../secret", base));
  assert(!DictionaryRegistry::resolveBasePath("fr/..hidden", base));
  assert(!DictionaryRegistry::resolveBasePath("a/b/c", base));
  assert(!DictionaryRegistry::resolveBasePath(".hidden", base));
  assert(!DictionaryRegistry::resolveBasePath("fr\\larousse", base));

  return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="dict-registry-test-") as tmp:
    tmp_path = Path(tmp)
    stubs_dir = tmp_path / "stubs"
    sd_dir = tmp_path / "sd"
    sd_dir.mkdir()
    for rel, content in STUBS.items():
        p = stubs_dir / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(content)
    src = tmp_path / "test.cpp"
    exe = tmp_path / "test"
    src.write_text(HARNESS)
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(stubs_dir),
        "-I", str(ROOT / "src"),
        "-I", str(ROOT / "lib/Utf8"),
        str(src),
        str(ROOT / "src/util/DictionaryRegistry.cpp"),
        str(ROOT / "src/util/StringUtils.cpp"),
        str(ROOT / "lib/Utf8/Utf8.cpp"),
        "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe), str(sd_dir)], check=True)

print("DictionaryRegistry multi-dictionary checks passed")
