"""Host unit tests for DefinitionSenses splitting across Oxford, Longman, WordNet, Webster 1913, and multi-entry StarDict.

Run: python3 test/test_definition_senses.py (requires a C++20 compiler).
"""

from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r"""
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include "util/DefinitionSenses.h"

int main() {
  std::vector<DefinitionSense> senses;

  // 1. Oxford Advanced Learner's style: POS headers + numbered senses
  {
    const std::string oxford =
        "noun, verb\n"
        "noun (plural studies)\n"
        "1  [U] the activity of learning or gaining knowledge.\n"
        "2  [C] a piece of research that examines a subject in detail.\n"
        "verb (studies, studying, studied)\n"
        "1  to spend time learning about a subject.\n"
        "2  to examine something carefully.\n";
    assert(DefinitionSenses::split(oxford, senses) == 4);
    assert(senses[0].title == "1. noun");
    assert(senses[0].text.find("(noun)") != std::string::npos);
    assert(senses[0].text.find("activity of learning") != std::string::npos);
    assert(senses[1].title == "2. noun");
    assert(senses[2].title == "3. verb");
    assert(senses[2].text.find("(verb)") != std::string::npos);
    assert(senses[2].text.find("spend time learning") != std::string::npos);
    assert(senses[3].title == "4. verb");
  }

  // 2. WordNet style: "n 1:", "2:", "v 1:"
  {
    const std::string wordnet =
        "study\n"
        "     n 1: a detailed critical inspection [syn: {survey}]\n"
        "     2: applying the mind to learning and understanding\n"
        "     v 1: consider in detail and subject to an analysis\n"
        "     2: be a student; follow a course of study\n";
    assert(DefinitionSenses::split(wordnet, senses) == 4);
    assert(senses[0].title == "1. noun");
    assert(senses[1].title == "2. noun");
    assert(senses[2].title == "3. verb");
    assert(senses[3].title == "4. verb");
  }

  // 3. Longman style: '//' delimiters and '--example' lines kept with their sense
  {
    const std::string longman =
        "W3S3   n   plural  studies //  ----------//    1 research: a piece of work done to find out more//"
        "  --a recent study of sleep habits//    2 learning: the process of learning//    3 subject: a field of knowledge";
    assert(DefinitionSenses::split(longman, senses) == 3);
    assert(senses[0].text.find("research") != std::string::npos);
    assert(senses[0].text.find("recent study of sleep habits") != std::string::npos);
    assert(senses[1].text.find("learning") != std::string::npos);
    assert(senses[2].text.find("subject") != std::string::npos);
  }

  // 4. Webster 1913 style: numbered senses with multi-line quotations
  {
    const std::string webster =
        "Carry \\Car\"ry\\, v. t.\n"
        "   1. To convey or transport in any manner.\n"
        "      When he dieth he shall carry nothing away.\n"
        "   2. To have or hold as a burden.\n"
        "   3. To move; to convey by force.\n";
    assert(DefinitionSenses::split(webster, senses) == 3);
    assert(senses[0].text.find("convey or transport") != std::string::npos);
    assert(senses[0].text.find("nothing away") != std::string::npos);
    assert(senses[1].text.find("burden") != std::string::npos);
    assert(senses[2].text.find("force") != std::string::npos);
  }

  // 5. Multiple StarDict .idx entries separated by DICTIONARY_PLAIN_HEADWORD_MARKER ('\x01')
  {
    const std::string multiIdx =
        "\x01light (n.)\nThe natural agent that stimulates sight.\n"
        "\x01light (v.)\nProvide with light or lighting; ignite.\n";
    assert(DefinitionSenses::split(multiIdx, senses) == 2);
    assert(senses[0].title == "1. light (n.)");
    assert(senses[1].title == "2. light (v.)");
  }

  // 6. Single-sense entry returns 1 sense cleanly
  {
    const std::string single = "adj : enduring a very short time";
    assert(DefinitionSenses::split(single, senses) == 1);
    assert(senses[0].text.find("enduring a very short time") != std::string::npos);
  }

  // 7. Blank-line paragraph fallback when unnumbered
  {
    const std::string paras =
        "First distinct meaning of the word in literary usage.\n\n"
        "Second distinct meaning used in colloquial speech.";
    assert(DefinitionSenses::split(paras, senses) == 2);
    assert(senses[0].text.find("literary usage") != std::string::npos);
    assert(senses[1].text.find("colloquial speech") != std::string::npos);
  }

  // 8. Longman TOC summary header ending in "----------" is skipped cleanly
  {
    const std::string longmanToc =
        "1 research://2 learning://3 subject: ---------- [Date: 1100-1200]//"
        "1 RESEARCH: [C] a piece of work done to find out more//"
        "2 LEARNING: [U] when you spend time learning";
    assert(DefinitionSenses::split(longmanToc, senses) == 2);
    assert(senses[0].text.find("RESEARCH") != std::string::npos);
    assert(senses[1].text.find("LEARNING") != std::string::npos);
  }

  // 9. Bounded memory on huge 64 KiB single-sense and multi-sense inputs
  {
    const std::string hugeSingle(64 * 1024, 'x');
    assert(DefinitionSenses::split(hugeSingle, senses) == 1);
    assert(senses[0].text.size() <= DefinitionSenses::MAX_SENSE_TEXT_BYTES);

    std::string hugeMulti;
    for (int i = 1; i <= 24; ++i) {
      hugeMulti += std::to_string(i) + ". " + std::string(1800, 'a') + "\n";
    }
    const size_t n = DefinitionSenses::split(hugeMulti, senses);
    assert(n >= 2);
    size_t totalBytes = 0;
    for (const auto& s : senses) {
      assert(s.text.size() <= DefinitionSenses::MAX_SENSE_TEXT_BYTES);
      totalBytes += s.text.size();
    }
    assert(totalBytes <= DefinitionSenses::MAX_TOTAL_SENSE_BYTES);
  }

  return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="def-senses-test-") as tmp:
    tmp_path = Path(tmp)
    src = tmp_path / "test.cpp"
    exe = tmp_path / "test"
    src.write_text(HARNESS)
    subprocess.run([
        os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
        "-I", str(ROOT / "src"),
        "-I", str(ROOT / "lib/Utf8"),
        str(src),
        str(ROOT / "src/util/DefinitionSenses.cpp"),
        str(ROOT / "lib/Utf8/Utf8.cpp"),
        "-o", str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)

print("DefinitionSenses splitting checks passed")
