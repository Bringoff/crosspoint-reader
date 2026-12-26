#include "DefinitionSenses.h"

#include <Utf8.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace DefinitionSenses {
namespace {

bool isAsciiSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string_view trimView(std::string_view s) {
  while (!s.empty() && isAsciiSpace(s.front())) s.remove_prefix(1);
  while (!s.empty() && isAsciiSpace(s.back())) s.remove_suffix(1);
  return s;
}

bool startsWithNoCase(const std::string_view s, const char* prefix) {
  const size_t n = strlen(prefix);
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; ++i) {
    if (std::tolower(static_cast<unsigned char>(s[i])) != std::tolower(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
  }
  return true;
}

std::string truncateUtf8(const std::string_view s, const size_t maxBytes) {
  if (s.size() <= maxBytes) return std::string(s);
  const size_t n = static_cast<size_t>(utf8SafeTruncateBuffer(s.data(), static_cast<int>(maxBytes)));
  return std::string(s.substr(0, n));
}

void appendBounded(std::string& dst, const std::string_view src, const size_t maxBytes) {
  if (dst.size() >= maxBytes || src.empty()) return;
  const size_t remaining = maxBytes - dst.size();
  if (src.size() <= remaining) {
    dst.append(src.data(), src.size());
  } else {
    const size_t n = static_cast<size_t>(utf8SafeTruncateBuffer(src.data(), static_cast<int>(remaining)));
    dst.append(src.data(), n);
  }
}

bool isDividerLine(const std::string_view line) {
  if (line.size() < 3) return false;
  for (const char c : line) {
    if (c != '-' && c != '=' && c != '_' && c != '*' && c != ' ') return false;
  }
  return true;
}

// Match a standalone or leading POS token ("noun", "verb", "adj", "n", "v", etc.).
// Sets posOut to a clean short label and returns how many leading bytes were consumed
// (or 0 if no POS prefix matched).
size_t matchPosPrefix(const std::string_view line, std::string& posOut, const bool allowStandaloneOnly) {
  static constexpr const char* kPosWords[] = {
      "adjective",  "adverb",   "conjunction", "interjection", "preposition", "pronoun", "determiner",
      "noun",       "verb",     "adj.",        "adv.",         "adj",         "adv",     "prep.",
      "prep",       "conj.",    "conj",        "pron.",        "pron",        "interj.", "interj",
      "v. t.",      "v. i.",    "v.t.",        "v.i.",         "n.",          "v.",      "a.",
      "substantiv", "adjektiv", "nom",         "verbe",        "adjectif",    "сущ.",    "гл.",
      "прил.",      "нареч.",   "명사",        "동사",         "형용사",      "부사",
  };

  for (const char* kw : kPosWords) {
    const size_t len = strlen(kw);
    if (!startsWithNoCase(line, kw)) continue;
    if (line.size() == len) {
      posOut.assign(line.substr(0, len));
      return len;
    }
    const char next = line[len];
    if (next == ' ' || next == '\t' || next == ':' || next == '(' || next == '[') {
      // Avoid matching Oxford's summary header line "noun, verb" as a single POS section.
      if (allowStandaloneOnly && next == ',') return 0;
      posOut.assign(line.substr(0, len));
      return len;
    }
  }
  // Single-letter WordNet POS markers ("n 1:", "n :", "v 1:", "v :").
  if (line.size() >= 2 && (line[0] == 'n' || line[0] == 'v') && (line[1] == ' ' || line[1] == '\t')) {
    const std::string_view rest = trimView(line.substr(1));
    if (!rest.empty() && (rest[0] == ':' || std::isdigit(static_cast<unsigned char>(rest[0])))) {
      posOut = (line[0] == 'n') ? "noun" : "verb";
      return 1;
    }
  }
  return 0;
}

// True when a line is purely a POS header (e.g. "noun", "verb (carries, carried)", "noun (plural studies)").
bool isStandalonePosHeader(const std::string_view line, std::string& posOut) {
  if (line.empty() || line.size() > 72) return false;
  // Oxford's top summary line lists multiple parts of speech ("noun, verb").
  if (line.find(", verb") != std::string_view::npos || line.find(", noun") != std::string_view::npos ||
      line.find(", adjective") != std::string_view::npos) {
    return false;
  }
  std::string matched;
  const size_t consumed = matchPosPrefix(line, matched, true);
  if (consumed == 0) return false;
  const std::string_view tail = trimView(line.substr(consumed));
  if (tail.empty()) {
    posOut = std::move(matched);
    return true;
  }
  // Accept parenthesized or bracketed inflection info right after POS ("noun (plural studies)", "verb [T]").
  if ((tail.front() == '(' && tail.back() == ')') || (tail.front() == '[' && tail.back() == ']')) {
    posOut = std::move(matched);
    return true;
  }
  return false;
}

// Match a numbered sense start: optional POS prefix + integer 1..50 + delimiter (., :, ), or spaces).
bool matchNumberedSense(const std::string_view line, std::string& inlinePosOut, int& senseNumOut) {
  inlinePosOut.clear();
  senseNumOut = 0;
  std::string_view s = trimView(line);
  if (s.empty()) return false;

  std::string pos;
  const size_t posLen = matchPosPrefix(s, pos, false);
  if (posLen > 0) {
    const std::string_view afterPos = trimView(s.substr(posLen));
    if (!afterPos.empty() && std::isdigit(static_cast<unsigned char>(afterPos[0]))) {
      inlinePosOut = std::move(pos);
      s = afterPos;
    }
  }

  size_t i = 0;
  int value = 0;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) && i < 3) {
    value = value * 10 + (s[i] - '0');
    ++i;
  }
  if (i == 0 || value < 1 || value > 50 || i >= s.size()) return false;

  const char delim = s[i];
  if (delim == '.' || delim == ':' || delim == ')') {
    if (i + 1 >= s.size()) return false;
    // Require whitespace after '.' so decimals like "1.5" don't split.
    if (delim == '.' && !isAsciiSpace(s[i + 1])) return false;
    senseNumOut = value;
    return true;
  }
  // Oxford/Longman style: "1  [U] the activity..." or "1 research: ..."
  if (delim == ' ' || delim == '\t') {
    const std::string_view rest = trimView(s.substr(i));
    if (rest.size() >= 3 && (rest[0] == '[' || std::isalpha(static_cast<unsigned char>(rest[0])) ||
                             static_cast<unsigned char>(rest[0]) >= 0x80)) {
      senseNumOut = value;
      return true;
    }
  }
  return false;
}

// WordNet unnumbered single-sense POS line ("adj : enduring a very short time", "n : good luck...").
bool matchColonPosSense(const std::string_view line, std::string& posOut) {
  std::string pos;
  const size_t len = matchPosPrefix(line, pos, false);
  if (len == 0) return false;
  const std::string_view rest = trimView(line.substr(len));
  if (rest.size() >= 3 && rest[0] == ':' && isAsciiSpace(rest[1])) {
    posOut = std::move(pos);
    return true;
  }
  return false;
}

std::string makePreview(const std::string_view text, const char headwordMarker) {
  std::string out;
  out.reserve(MAX_PREVIEW_BYTES + 4);
  bool prevSpace = true;
  for (const char c : text) {
    if (c == headwordMarker) continue;
    if (isAsciiSpace(c)) {
      if (!prevSpace && !out.empty()) {
        out.push_back(' ');
        prevSpace = true;
      }
      continue;
    }
    prevSpace = false;
    if (out.size() >= MAX_PREVIEW_BYTES) break;
    out.push_back(c);
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  if (out.size() >= MAX_PREVIEW_BYTES) {
    out = truncateUtf8(out, MAX_PREVIEW_BYTES - 3);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    out += "...";
  }
  return out;
}

struct RawLine {
  std::string_view text;
  bool isHeadword = false;
  bool isBlank = false;
  bool isDivider = false;
};

constexpr size_t MAX_SCANNED_LINES = 512;

void tokenizeLines(const std::string_view input, std::vector<RawLine>& lines, const char headwordMarker) {
  lines.clear();
  lines.reserve(64);
  size_t i = 0;
  while (i < input.size() && lines.size() < MAX_SCANNED_LINES) {
    // Split on '\n', Longman's "//" delimiter, or inline "-----" section dividers.
    size_t end = i;
    size_t sepLen = 1;
    bool hitDivider = false;
    while (end < input.size() && input[end] != '\n') {
      if (input[end] == '/' && end + 1 < input.size() && input[end + 1] == '/') {
        sepLen = 2;
        break;
      }
      if (input[end] == '-') {
        size_t run = 0;
        while (end + run < input.size() && input[end + run] == '-') ++run;
        if (run >= 5) {
          sepLen = run;
          hitDivider = true;
          break;
        }
      }
      ++end;
    }
    std::string_view raw = input.substr(i, end - i);
    const bool isHw = !raw.empty() && raw[0] == headwordMarker;
    if (isHw) raw.remove_prefix(1);
    raw = trimView(raw);
    if (isDividerLine(raw)) {
      lines.push_back({{}, false, false, true});
    } else {
      lines.push_back({raw, isHw, raw.empty(), false});
      if (hitDivider) lines.push_back({{}, false, false, true});
    }
    i = end + sepLen;
  }
}

bool isTocIndexStub(const std::string_view text) {
  const std::string_view t = trimView(text);
  // Longman prepends numbered summary links like "1 research:" / "2 move quickly:"
  // before the full definitions; skip one-line stubs that end with a bare colon.
  return !t.empty() && t.size() < 80 && t.back() == ':' && t.find('\n') == std::string_view::npos;
}

void pushSense(std::vector<DefinitionSense>& out, size_t& totalTextBytes, const std::string& posTag,
               const std::string& headword, const std::string& rawBody, const char headwordMarker) {
  if (out.size() >= MAX_SENSES) return;
  const std::string_view trimmed = trimView(rawBody);
  if (trimmed.empty()) return;

  std::string fullText;
  const size_t prefixLen = (!posTag.empty() && !startsWithNoCase(trimmed, posTag.c_str())) ? posTag.size() + 3 : 0;
  fullText.reserve(std::min<size_t>(MAX_SENSE_TEXT_BYTES, trimmed.size() + prefixLen));
  if (prefixLen > 0) {
    fullText = "(" + posTag + ") ";
  }
  appendBounded(fullText, trimmed, MAX_SENSE_TEXT_BYTES);
  if (!out.empty() && totalTextBytes + fullText.size() > MAX_TOTAL_SENSE_BYTES) return;
  totalTextBytes += fullText.size();

  DefinitionSense sense;
  char numBuf[16];
  snprintf(numBuf, sizeof(numBuf), "%u.", static_cast<unsigned>(out.size() + 1));
  sense.title = numBuf;
  if (!posTag.empty()) {
    sense.title += " ";
    sense.title += posTag;
  } else if (!headword.empty()) {
    sense.title += " ";
    sense.title += truncateUtf8(headword, 32);
  }
  sense.preview = makePreview(trimmed, headwordMarker);
  sense.text = std::move(fullText);
  out.push_back(std::move(sense));
}

}  // namespace

size_t split(const std::string_view plainDefinition, std::vector<DefinitionSense>& out, const char headwordMarker) {
  out.clear();
  if (plainDefinition.empty()) return 0;
  out.reserve(8);

  std::vector<RawLine> lines;
  tokenizeLines(plainDefinition, lines, headwordMarker);
  if (lines.empty()) return 0;

  // Pass 1: structured split on headword markers, numbered senses, and POS sections.
  std::string activeHeadword;
  std::string activePos;
  std::string currentPos;
  std::string currentHeadword;
  std::string currentBody;
  bool seenSenseStart = false;
  size_t totalTextBytes = 0;

  const auto flushCurrent = [&]() {
    if (!currentBody.empty()) {
      if (!isTocIndexStub(currentBody)) {
        pushSense(out, totalTextBytes, currentPos, currentHeadword, currentBody, headwordMarker);
      }
      currentBody.clear();
    }
  };

  for (const auto& ln : lines) {
    if (out.size() >= MAX_SENSES || totalTextBytes >= MAX_TOTAL_SENSE_BYTES) break;
    if (ln.isDivider) {
      flushCurrent();
      seenSenseStart = false;
      continue;
    }
    if (ln.isBlank) {
      if (!currentBody.empty() && currentBody.back() != '\n' && currentBody.size() < MAX_SENSE_TEXT_BYTES) {
        currentBody.push_back('\n');
      }
      continue;
    }
    if (ln.isHeadword) {
      flushCurrent();
      activeHeadword.assign(ln.text.data(), std::min<size_t>(ln.text.size(), 64));
      activePos.clear();
      seenSenseStart = false;
      continue;
    }

    std::string headerPos;
    if (isStandalonePosHeader(ln.text, headerPos)) {
      flushCurrent();
      activePos = std::move(headerPos);
      seenSenseStart = false;
      continue;
    }

    std::string inlinePos;
    int senseNum = 0;
    if (matchNumberedSense(ln.text, inlinePos, senseNum)) {
      flushCurrent();
      if (!inlinePos.empty()) activePos = inlinePos;
      currentPos = activePos;
      currentHeadword = activeHeadword;
      currentBody.clear();
      appendBounded(currentBody, ln.text, MAX_SENSE_TEXT_BYTES);
      seenSenseStart = true;
      continue;
    }

    std::string colonPos;
    if (matchColonPosSense(ln.text, colonPos)) {
      flushCurrent();
      activePos = colonPos;
      currentPos = activePos;
      currentHeadword = activeHeadword;
      currentBody.clear();
      appendBounded(currentBody, ln.text, MAX_SENSE_TEXT_BYTES);
      seenSenseStart = true;
      continue;
    }

    // Continuation line (belongs to the current sense, or to an unnumbered POS block).
    if (!seenSenseStart && !activePos.empty() && currentBody.empty()) {
      currentPos = activePos;
      currentHeadword = activeHeadword;
      appendBounded(currentBody, ln.text, MAX_SENSE_TEXT_BYTES);
      seenSenseStart = true;
    } else if (seenSenseStart) {
      if (!currentBody.empty() && currentBody.size() < MAX_SENSE_TEXT_BYTES) currentBody.push_back('\n');
      appendBounded(currentBody, ln.text, MAX_SENSE_TEXT_BYTES);
    } else if (!activeHeadword.empty()) {
      // Unnumbered body directly under a '\x01Headword' entry.
      currentPos = activePos;
      currentHeadword = activeHeadword;
      if (!currentBody.empty() && currentBody.size() < MAX_SENSE_TEXT_BYTES) currentBody.push_back('\n');
      appendBounded(currentBody, ln.text, MAX_SENSE_TEXT_BYTES);
    }
  }
  flushCurrent();

  if (out.size() >= 2) return out.size();

  // Pass 2: blank-line paragraph fallback when no numbered/POS structure was found.
  out.clear();
  totalTextBytes = 0;
  std::string para;
  for (const auto& ln : lines) {
    if (out.size() >= MAX_SENSES || totalTextBytes >= MAX_TOTAL_SENSE_BYTES) break;
    if (ln.isBlank || ln.isDivider) {
      if (trimView(para).size() >= 12) {
        pushSense(out, totalTextBytes, "", "", para, headwordMarker);
      }
      para.clear();
      continue;
    }
    if (!para.empty() && para.size() < MAX_SENSE_TEXT_BYTES) para.push_back('\n');
    appendBounded(para, ln.text, MAX_SENSE_TEXT_BYTES);
  }
  if (trimView(para).size() >= 12) {
    pushSense(out, totalTextBytes, "", "", para, headwordMarker);
  }
  if (out.size() >= 2) return out.size();

  // Single-sense entry: copy at most MAX_SENSE_TEXT_BYTES cleanly (never full 64 KiB).
  out.clear();
  totalTextBytes = 0;
  std::string bounded;
  bounded.reserve(std::min<size_t>(plainDefinition.size(), MAX_SENSE_TEXT_BYTES));
  for (size_t i = 0; i < plainDefinition.size() && bounded.size() < MAX_SENSE_TEXT_BYTES; ++i) {
    const char c = plainDefinition[i];
    if (c != headwordMarker) bounded.push_back(c);
  }
  if (bounded.size() == MAX_SENSE_TEXT_BYTES) {
    bounded = truncateUtf8(bounded, MAX_SENSE_TEXT_BYTES);
  }
  pushSense(out, totalTextBytes, "", "", bounded, headwordMarker);
  return out.size();
}

}  // namespace DefinitionSenses
