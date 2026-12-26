#include "AnkiCsvFormatter.h"

#include <Fnv1a.h>
#include <Utf8.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "util/HtmlToPlainText.h"
#include "util/StringUtils.h"

namespace AnkiCsvFormatter {
namespace {

bool isAsciiSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool isWordByte(const unsigned char c) { return c >= 0x80 || std::isalnum(c) != 0; }

// Edge punctuation outside ASCII: General Punctuation (U+2000-U+206F) and CJK
// brackets/punctuation (U+3000-U+303F, U+FF01-U+FF0F, U+FF1A-U+FF20, U+FF3B-U+FF40, U+FF5B-U+FF65).
bool isEdgePunctCodepoint(const uint32_t cp) {
  return (cp >= 0x2000 && cp <= 0x206F) || (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFF01 && cp <= 0xFF0F) ||
         (cp >= 0xFF1A && cp <= 0xFF20) || (cp >= 0xFF3B && cp <= 0xFF40) || (cp >= 0xFF5B && cp <= 0xFF65) ||
         cp == 0x00AB || cp == 0x00BB || cp == 0x00A1 || cp == 0x00BF;
}

void trimAsciiWhitespace(std::string& s) {
  size_t start = 0;
  while (start < s.size() && isAsciiSpace(s[start])) start++;
  size_t end = s.size();
  while (end > start && isAsciiSpace(s[end - 1])) end--;
  if (start == 0 && end == s.size()) return;
  s.resize(end);
  if (start > 0) s.erase(0, start);
}

std::string truncateUtf8Boundary(const std::string_view text, const size_t maxBytes) {
  if (text.size() <= maxBytes) return std::string(text);
  size_t len = static_cast<size_t>(utf8SafeTruncateBuffer(text.data(), static_cast<int>(maxBytes)));
  if (len > 0) {
    const size_t lastLine = text.rfind('\n', len - 1);
    if (lastLine != std::string_view::npos && lastLine >= len / 2) {
      len = lastLine;
    } else {
      const size_t lastSpace = text.find_last_of(" \t\r", len - 1);
      if (lastSpace != std::string_view::npos && lastSpace >= len / 2) len = lastSpace;
    }
  }
  return std::string(text.substr(0, len));
}

bool asciiCaseEquals(const char* a, const char* b, const size_t len) {
  for (size_t i = 0; i < len; i++) {
    const unsigned char ca = static_cast<unsigned char>(a[i]);
    const unsigned char cb = static_cast<unsigned char>(b[i]);
    const unsigned char la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca + 32) : ca;
    const unsigned char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb + 32) : cb;
    if (la != lb) return false;
  }
  return true;
}

void buildTags(const AnkiCard& card, std::string& out) {
  out = "crosspoint";
  const std::string bookTag = sanitizeTag(card.book);
  if (!bookTag.empty()) {
    out += " book::";
    out += bookTag;
  }
  std::vector<std::string> seenDicts;
  seenDicts.reserve(card.definitions.size());
  for (const auto& def : card.definitions) {
    const std::string dictTag = sanitizeTag(def.dictionary);
    if (dictTag.empty()) continue;
    if (std::find(seenDicts.begin(), seenDicts.end(), dictTag) != seenDicts.end()) continue;
    seenDicts.push_back(dictTag);
    out += " dict::";
    out += dictTag;
  }
}

void appendJsonString(std::string& out, const std::string_view text) {
  static constexpr char HEX_DIGITS[] = "0123456789abcdef";
  out.push_back('"');
  for (const char ch : text) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c == '"' || c == '\\') {
      out.push_back('\\');
      out.push_back(ch);
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else if (c == '\t') {
      out += "\\t";
    } else if (c < 0x20) {
      out += "\\u00";
      out.push_back(HEX_DIGITS[c >> 4]);
      out.push_back(HEX_DIGITS[c & 0x0F]);
    } else {
      out.push_back(ch);
    }
  }
  out.push_back('"');
}

// Minimal recursive-descent JSON reader for AnkiCard records (no DOM heap pool).
struct JsonCursor {
  std::string_view s;
  size_t pos = 0;

  void skipWs() {
    while (pos < s.size() && isAsciiSpace(s[pos])) pos++;
  }

  bool consume(const char expected) {
    skipWs();
    if (pos >= s.size() || s[pos] != expected) return false;
    pos++;
    return true;
  }

  bool readHex4(uint32_t& out) {
    if (pos + 4 > s.size()) return false;
    uint32_t value = 0;
    for (int i = 0; i < 4; i++) {
      const char c = s[pos++];
      uint32_t digit = 0;
      if (c >= '0' && c <= '9') {
        digit = static_cast<uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        digit = static_cast<uint32_t>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        digit = static_cast<uint32_t>(c - 'A' + 10);
      } else {
        return false;
      }
      value = (value << 4) | digit;
    }
    out = value;
    return true;
  }

  bool skipString() {
    skipWs();
    if (pos >= s.size() || s[pos] != '"') return false;
    pos++;
    while (pos < s.size()) {
      const char c = s[pos++];
      if (c == '"') return true;
      if (c == '\\') {
        if (pos >= s.size()) return false;
        const char esc = s[pos++];
        if (esc == 'u') {
          uint32_t cp = 0;
          if (!readHex4(cp)) return false;
        }
      }
    }
    return false;
  }

  bool readString(std::string& out) {
    skipWs();
    if (pos >= s.size() || s[pos] != '"') return false;
    pos++;
    out.clear();
    // Reserve up to the closing quote so strings don't reallocate char-by-char.
    const size_t approxEnd = s.find('"', pos);
    if (approxEnd != std::string_view::npos && approxEnd > pos) {
      out.reserve(std::min<size_t>(approxEnd - pos, MAX_DEFINITION_BYTES + 64));
    }
    while (pos < s.size()) {
      const char c = s[pos++];
      if (c == '"') return true;
      if (c == '\\') {
        if (pos >= s.size()) return false;
        const char esc = s[pos++];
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
          case 'b':
            out.push_back('\b');
            break;
          case 'f':
            out.push_back('\f');
            break;
          case 'u': {
            uint32_t cp = 0;
            if (!readHex4(cp)) return false;
            utf8AppendCodepoint(cp, out);
            break;
          }
          default:
            return false;
        }
      } else {
        out.push_back(c);
      }
    }
    return false;
  }

  bool readUint64(uint64_t& out) {
    skipWs();
    if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) return false;
    uint64_t val = 0;
    while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
      val = val * 10 + static_cast<uint64_t>(s[pos++] - '0');
    }
    out = val;
    return true;
  }

  // Zero-allocation value skipper for bounded recursion depth on 8 KB stacks.
  bool skipValue(const int depth = 0) {
    if (depth > 8) return false;
    skipWs();
    if (pos >= s.size()) return false;
    const char c = s[pos];
    if (c == '"') return skipString();
    if (c == '{') {
      pos++;
      skipWs();
      if (pos < s.size() && s[pos] == '}') {
        pos++;
        return true;
      }
      while (true) {
        if (!skipString() || !consume(':') || !skipValue(depth + 1)) return false;
        skipWs();
        if (pos < s.size() && s[pos] == ',') {
          pos++;
          continue;
        }
        return consume('}');
      }
    }
    if (c == '[') {
      pos++;
      skipWs();
      if (pos < s.size() && s[pos] == ']') {
        pos++;
        return true;
      }
      while (true) {
        if (!skipValue(depth + 1)) return false;
        skipWs();
        if (pos < s.size() && s[pos] == ',') {
          pos++;
          continue;
        }
        return consume(']');
      }
    }
    while (pos < s.size() && !isAsciiSpace(s[pos]) && s[pos] != ',' && s[pos] != '}' && s[pos] != ']') pos++;
    return true;
  }
};

}  // namespace

std::string stripEdgePunctuation(const std::string_view word) {
  if (word.empty()) return "";
  const auto* b = reinterpret_cast<const unsigned char*>(word.data());
  size_t start = 0;
  size_t end = word.size();

  while (start < end) {
    if (!isWordByte(b[start])) {
      start++;
    } else {
      const unsigned char* p = b + start;
      const uint32_t cp = utf8NextCodepoint(&p);
      if (isEdgePunctCodepoint(cp)) {
        start = static_cast<size_t>(p - b);
      } else {
        break;
      }
    }
  }
  while (end > start) {
    if (!isWordByte(b[end - 1])) {
      end--;
    } else {
      size_t lastStart = end - 1;
      while (lastStart > start && (b[lastStart] & 0xC0) == 0x80) lastStart--;
      const unsigned char* p = b + lastStart;
      const uint32_t cp = utf8NextCodepoint(&p);
      if (isEdgePunctCodepoint(cp)) {
        end = lastStart;
      } else {
        break;
      }
    }
  }
  return start < end ? std::string(word.substr(start, end - start)) : "";
}

std::string normalizeWordKey(const std::string_view word) {
  const std::string stripped = stripEdgePunctuation(word);
  std::string out;
  out.reserve(stripped.size());
  const auto* p = reinterpret_cast<const unsigned char*>(stripped.c_str());
  while (*p) {
    const uint32_t cp = utf8NextCodepoint(&p);
    utf8AppendCodepoint(utf8ToLower(cp), out);
  }
  return out;
}

std::string computeGuid(const std::string_view word) {
  const std::string key = normalizeWordKey(word);
  const uint64_t hash = fnv1a::hash64(key.data(), key.size());
  char buf[24];
  snprintf(buf, sizeof(buf), "cp-%016llx", static_cast<unsigned long long>(hash));
  return std::string(buf);
}

std::string sanitizePlainText(const std::string_view raw, const bool isHtml, const size_t maxBytes,
                              const char plainHeadwordMarker) {
  if (raw.empty() || maxBytes == 0) return "";
  std::string htmlConverted;
  std::string_view source = raw;
  if (isHtml) {
    // Bound HTML conversion window to 4 KiB to avoid heap spikes on ESP32-C3.
    constexpr size_t MAX_HTML_INPUT = 4096;
    const size_t scanBytes = raw.size() <= MAX_HTML_INPUT
                                 ? raw.size()
                                 : static_cast<size_t>(utf8SafeTruncateBuffer(raw.data(), MAX_HTML_INPUT));
    htmlConverted = htmlToPlainText(std::string(raw.substr(0, scanBytes)), plainHeadwordMarker);
    source = htmlConverted;
  }

  // Skip leading whitespace before copying so large 64 KiB plain definitions
  // only copy up to maxBytes + small boundary slack (never full 64 KiB).
  size_t pos = 0;
  while (pos < source.size() && (isAsciiSpace(source[pos]) || source[pos] == plainHeadwordMarker)) pos++;

  const size_t copyCap = maxBytes + 64;
  std::string cleaned;
  cleaned.reserve(std::min(source.size() - pos, copyCap));
  for (size_t i = pos; i < source.size() && cleaned.size() < copyCap; i++) {
    const char c = source[i];
    if (c == plainHeadwordMarker) {
      if (!cleaned.empty() && cleaned.back() != '\n') cleaned.push_back('\n');
      continue;
    }
    if (c == '\r') continue;
    cleaned.push_back(c);
  }
  trimAsciiWhitespace(cleaned);
  return truncateUtf8Boundary(cleaned, maxBytes);
}

std::string sanitizeTag(const std::string_view raw) {
  std::string out;
  out.reserve(std::min<size_t>(raw.size(), 48));
  bool lastUnderscore = true;
  const auto* p = reinterpret_cast<const unsigned char*>(raw.data());
  const auto* end = p + raw.size();
  while (p < end && out.size() < 48) {
    const unsigned char* start = p;
    const uint32_t cp = utf8NextCodepoint(&p);
    const bool forbidden = cp <= 0x20 || cp == '"' || cp == ',' || cp == ';' || cp == ':' || cp == '\\' || cp == '/';
    if (forbidden) {
      if (!lastUnderscore && out.size() < 48) {
        out.push_back('_');
        lastUnderscore = true;
      }
      continue;
    }
    const size_t bytes = static_cast<size_t>(p - start);
    if (out.size() + bytes > 48) break;
    out.append(reinterpret_cast<const char*>(start), bytes);
    lastUnderscore = false;
  }
  while (!out.empty() && out.back() == '_') out.pop_back();
  return out;
}

void appendEscapedHtml(std::string& out, const std::string_view text, const bool newlinesToBr) {
  for (size_t i = 0; i < text.size(); i++) {
    const char c = text[i];
    if (c == '&') {
      out += "&amp;";
    } else if (c == '<') {
      out += "&lt;";
    } else if (c == '>') {
      out += "&gt;";
    } else if (c == '\r') {
      if (i + 1 < text.size() && text[i + 1] == '\n') i++;
      out += newlinesToBr ? "<br>" : " ";
    } else if (c == '\n') {
      out += newlinesToBr ? "<br>" : " ";
    } else if (c == '\t') {
      out.push_back(' ');
    } else {
      out.push_back(c);
    }
  }
}

void appendBoldedSentenceHtml(std::string& out, const std::string_view sentence, const std::string_view word) {
  if (sentence.empty()) return;
  size_t matchPos = std::string_view::npos;
  if (!word.empty() && word.size() <= sentence.size()) {
    for (size_t i = 0; i + word.size() <= sentence.size(); i++) {
      if (!asciiCaseEquals(sentence.data() + i, word.data(), word.size())) continue;
      const bool leftOk = i == 0 || !isWordByte(static_cast<unsigned char>(sentence[i - 1]));
      const bool rightOk =
          i + word.size() == sentence.size() || !isWordByte(static_cast<unsigned char>(sentence[i + word.size()]));
      if (leftOk && rightOk) {
        matchPos = i;
        break;
      }
      if (matchPos == std::string_view::npos) matchPos = i;
    }
  }
  if (matchPos == std::string_view::npos) {
    appendEscapedHtml(out, sentence, false);
    return;
  }
  appendEscapedHtml(out, sentence.substr(0, matchPos), false);
  out += "<b>";
  appendEscapedHtml(out, sentence.substr(matchPos, word.size()), false);
  out += "</b>";
  appendEscapedHtml(out, sentence.substr(matchPos + word.size()), false);
}

void appendCsvField(std::string& out, const std::string_view field, const bool isFirstColumn) {
  bool needsQuotes = isFirstColumn && !field.empty() && field.front() == '#';
  for (const char c : field) {
    if (c == ',' || c == '"' || c == '\r' || c == '\n') {
      needsQuotes = true;
      break;
    }
  }
  if (!needsQuotes) {
    out.append(field);
    return;
  }
  out.push_back('"');
  for (const char c : field) {
    if (c == '"') out.push_back('"');
    out.push_back(c);
  }
  out.push_back('"');
}

const char* csvHeader(const AnkiCsvFormat format) {
  switch (format) {
    case AnkiCsvFormat::Basic:
      return "#separator:comma\n"
             "#html:true\n"
             "#guid column:1\n"
             "#tags column:4\n"
             "#deck column:5\n"
             "#columns:GUID,Front,Back,Tags,Deck\n";
    case AnkiCsvFormat::Structured:
      return "#separator:comma\n"
             "#html:true\n"
             "#guid column:1\n"
             "#tags column:9\n"
             "#deck column:10\n"
             "#columns:GUID,Word,Headword,Sentence,Definition,Book,Author,Dictionary,Tags,Deck\n";
  }
  return "";
}

void formatCsvRow(const AnkiCard& card, const AnkiCsvFormat format, std::string& out) {
  out.clear();
  // Reuse a single scratch field buffer instead of holding up to 10 strings at once.
  std::string field;
  field.reserve(512);
  const std::string& guid = card.id.empty() ? computeGuid(card.word) : card.id;
  constexpr std::string_view kDeck = "CrossPoint";

  switch (format) {
    case AnkiCsvFormat::Basic: {
      appendCsvField(out, guid, true);
      out.push_back(',');

      field.clear();
      field += "<b>";
      appendEscapedHtml(field, card.word, false);
      field += "</b>";
      if (!card.sentence.empty()) {
        field += "<br><br><small>";
        appendBoldedSentenceHtml(field, card.sentence, card.word);
        field += "</small>";
      }
      appendCsvField(out, field, false);
      out.push_back(',');

      field.clear();
      if (!card.headword.empty() && normalizeWordKey(card.headword) != normalizeWordKey(card.word)) {
        field += "<i>";
        appendEscapedHtml(field, card.headword, false);
        field += "</i><br>";
      }
      for (size_t i = 0; i < card.definitions.size(); i++) {
        if (i > 0) field += "<hr>";
        const auto& def = card.definitions[i];
        appendEscapedHtml(field, def.text, true);
        if (card.definitions.size() > 1 && !def.dictionary.empty()) {
          field += "<br><small><i>";
          appendEscapedHtml(field, def.dictionary, false);
          field += "</i></small>";
        }
      }
      if (!card.book.empty()) {
        field += "<br><br><small>";
        appendEscapedHtml(field, card.book, false);
        if (!card.author.empty()) {
          field += " — ";
          appendEscapedHtml(field, card.author, false);
        }
        field += "</small>";
      }
      if (card.definitions.size() == 1 && !card.definitions[0].dictionary.empty()) {
        field += card.book.empty() ? "<br><br><small><i>" : "<br><small><i>";
        appendEscapedHtml(field, card.definitions[0].dictionary, false);
        field += "</i></small>";
      }
      appendCsvField(out, field, false);
      out.push_back(',');

      buildTags(card, field);
      appendCsvField(out, field, false);
      out.push_back(',');
      appendCsvField(out, kDeck, false);
      out.push_back('\n');
      break;
    }
    case AnkiCsvFormat::Structured: {
      appendCsvField(out, guid, true);
      out.push_back(',');

      field.clear();
      appendEscapedHtml(field, card.word, false);
      appendCsvField(out, field, false);
      out.push_back(',');

      field.clear();
      appendEscapedHtml(field, card.headword, false);
      appendCsvField(out, field, false);
      out.push_back(',');

      field.clear();
      appendBoldedSentenceHtml(field, card.sentence, card.word);
      appendCsvField(out, field, false);
      out.push_back(',');

      field.clear();
      for (size_t i = 0; i < card.definitions.size(); i++) {
        const auto& def = card.definitions[i];
        if (i > 0) field += "<hr>";
        appendEscapedHtml(field, def.text, true);
        if (card.definitions.size() > 1 && !def.dictionary.empty()) {
          field += "<br><small><i>";
          appendEscapedHtml(field, def.dictionary, false);
          field += "</i></small>";
        }
      }
      appendCsvField(out, field, false);
      out.push_back(',');

      field.clear();
      appendEscapedHtml(field, card.book, false);
      appendCsvField(out, field, false);
      out.push_back(',');

      field.clear();
      appendEscapedHtml(field, card.author, false);
      appendCsvField(out, field, false);
      out.push_back(',');

      field.clear();
      for (size_t i = 0; i < card.definitions.size(); i++) {
        if (i > 0) field += ", ";
        appendEscapedHtml(field, card.definitions[i].dictionary, false);
      }
      appendCsvField(out, field, false);
      out.push_back(',');

      buildTags(card, field);
      appendCsvField(out, field, false);
      out.push_back(',');
      appendCsvField(out, kDeck, false);
      out.push_back('\n');
      break;
    }
  }
}

void serializeJsonLine(const AnkiCard& card, std::string& out) {
  out.clear();
  out += "{\"v\":1,\"id\":";
  appendJsonString(out, card.id);
  char num[32];
  snprintf(num, sizeof(num), ",\"seq\":%llu,\"ts\":%lu", static_cast<unsigned long long>(card.seq),
           static_cast<unsigned long>(card.timestamp));
  out += num;
  out += ",\"word\":";
  appendJsonString(out, card.word);
  out += ",\"headword\":";
  appendJsonString(out, card.headword);
  out += ",\"sentence\":";
  appendJsonString(out, card.sentence);
  out += ",\"book\":";
  appendJsonString(out, card.book);
  out += ",\"author\":";
  appendJsonString(out, card.author);
  out += ",\"defs\":[";
  for (size_t i = 0; i < card.definitions.size(); i++) {
    if (i > 0) out.push_back(',');
    out += "{\"d\":";
    appendJsonString(out, card.definitions[i].dictionary);
    out += ",\"t\":";
    appendJsonString(out, card.definitions[i].text);
    out.push_back('}');
  }
  out += "]}\n";
}

bool parseJsonLine(const std::string_view line, AnkiCard& out) {
  out = AnkiCard{};
  JsonCursor cur{line, 0};
  if (!cur.consume('{')) return false;
  cur.skipWs();
  if (cur.pos < cur.s.size() && cur.s[cur.pos] == '}') return false;

  std::string key;
  while (true) {
    if (!cur.readString(key) || !cur.consume(':')) return false;
    if (key == "id") {
      if (!cur.readString(out.id)) return false;
    } else if (key == "seq") {
      if (!cur.readUint64(out.seq)) return false;
    } else if (key == "ts") {
      uint64_t ts = 0;
      if (!cur.readUint64(ts)) return false;
      out.timestamp = static_cast<uint32_t>(ts);
    } else if (key == "word") {
      if (!cur.readString(out.word)) return false;
    } else if (key == "headword") {
      if (!cur.readString(out.headword)) return false;
    } else if (key == "sentence") {
      if (!cur.readString(out.sentence)) return false;
    } else if (key == "book") {
      if (!cur.readString(out.book)) return false;
    } else if (key == "author") {
      if (!cur.readString(out.author)) return false;
    } else if (key == "defs") {
      if (!cur.consume('[')) return false;
      cur.skipWs();
      if (cur.pos < cur.s.size() && cur.s[cur.pos] == ']') {
        cur.pos++;
      } else {
        out.definitions.reserve(2);
        while (true) {
          if (!cur.consume('{')) return false;
          AnkiDefinition def;
          cur.skipWs();
          if (cur.pos < cur.s.size() && cur.s[cur.pos] == '}') {
            cur.pos++;
          } else {
            std::string dk;
            while (true) {
              if (!cur.readString(dk) || !cur.consume(':')) return false;
              if (dk == "d") {
                if (!cur.readString(def.dictionary)) return false;
              } else if (dk == "t") {
                if (!cur.readString(def.text)) return false;
              } else if (!cur.skipValue()) {
                return false;
              }
              cur.skipWs();
              if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
                cur.pos++;
                continue;
              }
              if (!cur.consume('}')) return false;
              break;
            }
          }
          if (out.definitions.size() < MAX_DEFS_PER_CARD) out.definitions.push_back(std::move(def));
          cur.skipWs();
          if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
            cur.pos++;
            continue;
          }
          if (!cur.consume(']')) return false;
          break;
        }
      }
    } else if (!cur.skipValue()) {
      return false;
    }

    cur.skipWs();
    if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
      cur.pos++;
      continue;
    }
    if (!cur.consume('}')) return false;
    break;
  }

  return !out.id.empty() && !out.word.empty();
}

bool extractJsonIdAndSeq(const std::string_view line, std::string& idOut, uint64_t& seqOut) {
  idOut.clear();
  seqOut = 0;
  JsonCursor cur{line, 0};
  if (!cur.consume('{')) return false;
  cur.skipWs();
  if (cur.pos < cur.s.size() && cur.s[cur.pos] == '}') return false;

  bool hasWord = false;
  std::string key;
  while (true) {
    if (!cur.readString(key) || !cur.consume(':')) return false;
    if (key == "id") {
      if (!cur.readString(idOut)) return false;
    } else if (key == "seq") {
      if (!cur.readUint64(seqOut)) return false;
    } else if (key == "word") {
      const size_t before = cur.pos;
      if (!cur.skipString()) return false;
      // Non-empty JSON string has at least 3 bytes ("x").
      hasWord = (cur.pos - before) > 2;
    } else if (!cur.skipValue()) {
      return false;
    }
    cur.skipWs();
    if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
      cur.pos++;
      continue;
    }
    if (!cur.consume('}')) return false;
    break;
  }
  return !idOut.empty() && hasWord;
}

bool extractJsonCardSummary(const std::string_view line, std::string& idOut, std::string& wordOut, std::string& bookOut,
                            std::string& firstDictOut, uint16_t& defCountOut) {
  idOut.clear();
  wordOut.clear();
  bookOut.clear();
  firstDictOut.clear();
  defCountOut = 0;

  JsonCursor cur{line, 0};
  if (!cur.consume('{')) return false;
  cur.skipWs();
  if (cur.pos < cur.s.size() && cur.s[cur.pos] == '}') return false;

  std::string key;
  std::string dk;
  std::string dictBuf;
  while (true) {
    if (!cur.readString(key) || !cur.consume(':')) return false;
    if (key == "id") {
      if (!cur.readString(idOut)) return false;
    } else if (key == "word") {
      if (!cur.readString(wordOut)) return false;
    } else if (key == "book") {
      if (!cur.readString(bookOut)) return false;
    } else if (key == "defs") {
      if (!cur.consume('[')) return false;
      cur.skipWs();
      if (cur.pos < cur.s.size() && cur.s[cur.pos] == ']') {
        cur.pos++;
      } else {
        while (true) {
          if (!cur.consume('{')) return false;
          dictBuf.clear();
          cur.skipWs();
          if (cur.pos < cur.s.size() && cur.s[cur.pos] == '}') {
            cur.pos++;
          } else {
            while (true) {
              if (!cur.readString(dk) || !cur.consume(':')) return false;
              if (dk == "d" && defCountOut == 0) {
                if (!cur.readString(dictBuf)) return false;
              } else if (!cur.skipValue()) {
                return false;
              }
              cur.skipWs();
              if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
                cur.pos++;
                continue;
              }
              if (!cur.consume('}')) return false;
              break;
            }
          }
          if (defCountOut < MAX_DEFS_PER_CARD) {
            if (defCountOut == 0) firstDictOut = std::move(dictBuf);
            defCountOut++;
          }
          cur.skipWs();
          if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
            cur.pos++;
            continue;
          }
          if (!cur.consume(']')) return false;
          break;
        }
      }
    } else if (!cur.skipValue()) {
      return false;
    }
    cur.skipWs();
    if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
      cur.pos++;
      continue;
    }
    if (!cur.consume('}')) return false;
    break;
  }
  return !idOut.empty() && !wordOut.empty();
}

bool jsonLineHasDictionary(const std::string_view line, const std::string_view targetId,
                           const std::string_view targetDictName) {
  if (targetId.empty()) return false;
  JsonCursor cur{line, 0};
  if (!cur.consume('{')) return false;
  cur.skipWs();
  if (cur.pos < cur.s.size() && cur.s[cur.pos] == '}') return false;

  std::string key;
  std::string id;
  std::string dk;
  std::string dictBuf;
  std::string targetDict(targetDictName);
  bool idMatched = false;
  bool dictMatched = false;

  while (true) {
    if (!cur.readString(key) || !cur.consume(':')) return false;
    if (key == "id") {
      if (!cur.readString(id)) return false;
      idMatched = (id == targetId);
      if (!idMatched) return false;
    } else if (key == "defs") {
      if (!cur.consume('[')) return false;
      cur.skipWs();
      if (cur.pos < cur.s.size() && cur.s[cur.pos] == ']') {
        cur.pos++;
      } else {
        while (true) {
          if (!cur.consume('{')) return false;
          cur.skipWs();
          if (cur.pos < cur.s.size() && cur.s[cur.pos] == '}') {
            cur.pos++;
          } else {
            while (true) {
              if (!cur.readString(dk) || !cur.consume(':')) return false;
              if (dk == "d") {
                if (!cur.readString(dictBuf)) return false;
                if (StringUtils::asciiCaseCmp(dictBuf.c_str(), targetDict.c_str()) == 0) dictMatched = true;
              } else if (!cur.skipValue()) {
                return false;
              }
              cur.skipWs();
              if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
                cur.pos++;
                continue;
              }
              if (!cur.consume('}')) return false;
              break;
            }
          }
          cur.skipWs();
          if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
            cur.pos++;
            continue;
          }
          if (!cur.consume(']')) return false;
          break;
        }
      }
    } else if (!cur.skipValue()) {
      return false;
    }
    cur.skipWs();
    if (cur.pos < cur.s.size() && cur.s[cur.pos] == ',') {
      cur.pos++;
      continue;
    }
    if (!cur.consume('}')) return false;
    break;
  }
  return idMatched && dictMatched;
}

}  // namespace AnkiCsvFormatter
