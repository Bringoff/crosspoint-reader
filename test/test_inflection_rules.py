"""Host tests for multi-language InflectionRules (English, French, German, Spanish, Italian, Portuguese, Russian, Korean).

Run: python3 test/test_inflection_rules.py (requires a C++20 compiler).
"""

from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r"""
#include <algorithm>
#include <cassert>
#include <string>
#include <vector>

#include "util/InflectionRules.h"

using namespace InflectionRules;

static bool contains(const std::vector<std::string>& v, const std::string& target) {
  return std::find(v.begin(), v.end(), target) != v.end();
}

int main() {
  // Language tag parsing (ISO 639-1, BCP-47, ISO 639-2)
  assert(languageFromCode("fr") == Language::French);
  assert(languageFromCode("fr-FR") == Language::French);
  assert(languageFromCode("fra") == Language::French);
  assert(languageFromCode("de-AT") == Language::German);
  assert(languageFromCode("ger") == Language::German);
  assert(languageFromCode("es_MX") == Language::Spanish);
  assert(languageFromCode("ita") == Language::Italian);
  assert(languageFromCode("pt-BR") == Language::Portuguese);
  assert(languageFromCode("ru") == Language::Russian);
  assert(languageFromCode("ko-KR") == Language::Korean);
  assert(languageFromCode("en-US") == Language::Generic);
  assert(languageFromCode(nullptr) == Language::Generic);

  // Script auto-detection overrides empty book language
  assert(resolveLanguage("", "", "학교에서") == Language::Korean);
  assert(resolveLanguage("", "", "книгами") == Language::Russian);
  // Folder language prefix fallback
  assert(resolveLanguage("", "fr/larousse", "parlaient") == Language::French);
  assert(resolveLanguage("de-DE", "flat-dict", "gemacht") == Language::German);

  std::vector<std::string> out;

  // English (Generic)
  variants(Language::Generic, "stories", out);
  assert(contains(out, "story"));
  variants(Language::Generic, "carried", out);
  assert(contains(out, "carry"));
  variants(Language::Generic, "hated", out);
  assert(contains(out, "hate"));
  variants(Language::Generic, "running", out);
  assert(contains(out, "run"));
  variants(Language::Generic, "happier", out);
  assert(contains(out, "happy"));
  variants(Language::Generic, "dog\xE2\x80\x99s", out);
  assert(contains(out, "dog"));
  assert(out.size() <= MAX_VARIANTS);

  // French
  variants(Language::French, "l'eau", out);
  assert(contains(out, "eau"));
  variants(Language::French, "parlaient", out);
  assert(contains(out, "parler"));
  variants(Language::French, "journaux", out);
  assert(contains(out, "journal"));
  variants(Language::French, "connaît", out);
  assert(contains(out, "connaître"));
  variants(Language::French, "peignent", out);
  assert(contains(out, "peindre"));

  // German
  variants(Language::German, "gemacht", out);
  assert(contains(out, "machen"));
  variants(Language::German, "gelesen", out);
  assert(contains(out, "lesen"));
  variants(Language::German, "häuser", out);
  assert(contains(out, "haus"));
  variants(Language::German, "spielten", out);
  assert(contains(out, "spielen"));

  // Spanish
  variants(Language::Spanish, "hablando", out);
  assert(contains(out, "hablar"));
  variants(Language::Spanish, "comieron", out);
  assert(contains(out, "comer"));
  variants(Language::Spanish, "luces", out);
  assert(contains(out, "luz"));
  variants(Language::Spanish, "decirme", out);
  assert(contains(out, "decir"));

  // Italian
  variants(Language::Italian, "l'amico", out);
  assert(contains(out, "amico"));
  variants(Language::Italian, "parlavano", out);
  assert(contains(out, "parlare"));

  // Portuguese
  variants(Language::Portuguese, "aviões", out);
  assert(contains(out, "avião"));
  variants(Language::Portuguese, "falando", out);
  assert(contains(out, "falar"));

  // Russian
  variants(Language::Russian, "книгами", out);
  assert(contains(out, "книга"));
  variants(Language::Russian, "большого", out);
  assert(contains(out, "большой"));
  variants(Language::Russian, "читают", out);
  assert(contains(out, "читать"));

  // Korean
  variants(Language::Korean, "학교에서", out);
  assert(contains(out, "학교"));
  variants(Language::Korean, "학생이에요", out);
  assert(contains(out, "학생"));
  variants(Language::Korean, "먹었습니다", out);
  assert(contains(out, "먹다"));
  variants(Language::Korean, "갔어요", out);
  assert(contains(out, "가다"));
  variants(Language::Korean, "더워요", out);
  assert(contains(out, "덥다"));
  assert(out.size() <= MAX_KOREAN_VARIANTS);

  // Never emits input itself or duplicates; empty input stays empty.
  variants(Language::Generic, "", out);
  assert(out.empty());
  variants(Language::Korean, std::string(200, 'a'), out);
  assert(out.empty());

  return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="inflection-rules-") as tmp:
    src = Path(tmp) / "test.cpp"
    exe = Path(tmp) / "test"
    src.write_text(HARNESS)
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(ROOT / "src"),
        "-I", str(ROOT / "lib/Utf8"),
        str(src),
        str(ROOT / "src/util/InflectionRules.cpp"),
        str(ROOT / "lib/Utf8/Utf8.cpp"),
        "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)

print("Multi-language inflection rule checks passed")
