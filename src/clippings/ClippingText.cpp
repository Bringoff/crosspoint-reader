#include "ClippingText.h"

#include <Utf8.h>

#include <algorithm>
#include <cstddef>

namespace clippingText {
namespace {

bool isAsciiSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool isSentenceBoundaryByte(const std::string_view text, const size_t i, size_t& tokenLen) {
  const unsigned char c = static_cast<unsigned char>(text[i]);
  if (c == '.' || c == '!' || c == '?' || c == '\n') {
    tokenLen = 1;
    return true;
  }
  if (i + 2 < text.size()) {
    const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
    const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
    // UTF-8: 。(E3 80 82), ！(EF BC 81), ？(EF BC 9F), …(E2 80 A6)
    if ((c == 0xE3 && b1 == 0x80 && b2 == 0x82) || (c == 0xEF && b1 == 0xBC && (b2 == 0x81 || b2 == 0x9F)) ||
        (c == 0xE2 && b1 == 0x80 && b2 == 0xA6)) {
      tokenLen = 3;
      return true;
    }
  }
  return false;
}

bool isClosingQuoteOrParen(const std::string_view text, const size_t i, size_t& tokenLen) {
  const unsigned char c = static_cast<unsigned char>(text[i]);
  if (c == '"' || c == '\'' || c == ')' || c == ']') {
    tokenLen = 1;
    return true;
  }
  if (i + 2 < text.size()) {
    const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
    const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
    // ” (E2 80 9D), ’ (E2 80 99), 」 (E3 80 8D), 』 (E3 80 8F)
    if ((c == 0xE2 && b1 == 0x80 && (b2 == 0x9D || b2 == 0x99)) ||
        (c == 0xE3 && b1 == 0x80 && (b2 == 0x8D || b2 == 0x8F))) {
      tokenLen = 3;
      return true;
    }
  }
  if (i + 1 < text.size() && c == 0xC2 && static_cast<unsigned char>(text[i + 1]) == 0xBB) {
    tokenLen = 2;
    return true;
  }
  return false;
}

std::string truncateUtf8Boundary(const std::string_view text, const size_t maxBytes) {
  if (text.size() <= maxBytes) return std::string(text);
  size_t len = static_cast<size_t>(utf8SafeTruncateBuffer(text.data(), static_cast<int>(maxBytes)));
  if (len > 0) {
    const size_t lastSpace = text.find_last_of(" \t\r\n", len - 1);
    if (lastSpace != std::string_view::npos && lastSpace >= len / 2) len = lastSpace;
  }
  return std::string(text.substr(0, len));
}

}  // namespace

std::string extractContextSentence(const std::string_view pageText, const size_t selectionStart,
                                   const size_t selectionLen, const size_t maxBytes) {
  if (pageText.empty() || selectionStart >= pageText.size() || maxBytes == 0) return "";
  const size_t selEnd = std::min(pageText.size(), selectionStart + selectionLen);

  size_t sentStart = 0;
  for (size_t i = selectionStart; i > 0;) {
    i--;
    if ((static_cast<unsigned char>(pageText[i]) & 0xC0) == 0x80) continue;
    size_t tokLen = 0;
    if (isSentenceBoundaryByte(pageText, i, tokLen)) {
      size_t after = i + tokLen;
      while (after < selectionStart) {
        size_t qLen = 0;
        if (isClosingQuoteOrParen(pageText, after, qLen)) {
          after += qLen;
        } else {
          break;
        }
      }
      while (after < selectionStart && isAsciiSpace(pageText[after])) after++;
      sentStart = after;
      break;
    }
  }

  size_t sentEnd = pageText.size();
  for (size_t i = selEnd; i < pageText.size();) {
    size_t tokLen = 0;
    if (isSentenceBoundaryByte(pageText, i, tokLen)) {
      if (pageText[i] == '\n') {
        sentEnd = i;
        break;
      }
      size_t endPos = i + tokLen;
      while (endPos < pageText.size()) {
        size_t nextLen = 0;
        if (pageText[endPos] != '\n' && isSentenceBoundaryByte(pageText, endPos, nextLen)) {
          endPos += nextLen;
        } else {
          break;
        }
      }
      while (endPos < pageText.size()) {
        size_t qLen = 0;
        if (isClosingQuoteOrParen(pageText, endPos, qLen)) {
          endPos += qLen;
        } else {
          break;
        }
      }
      sentEnd = endPos;
      break;
    }
    i++;
  }

  std::string collapsed;
  collapsed.reserve(std::min(sentEnd - sentStart, maxBytes + 64));
  size_t wordStartCollapsed = 0;
  size_t wordEndCollapsed = 0;
  bool inSpace = true;
  for (size_t i = sentStart; i < sentEnd; i++) {
    if (i == selectionStart) wordStartCollapsed = collapsed.size();
    const char c = pageText[i];
    if (isAsciiSpace(c)) {
      if (!inSpace) {
        collapsed.push_back(' ');
        inSpace = true;
      }
    } else {
      collapsed.push_back(c);
      inSpace = false;
    }
    if (i + 1 == selEnd) wordEndCollapsed = collapsed.size();
  }
  while (!collapsed.empty() && collapsed.back() == ' ') collapsed.pop_back();
  if (wordEndCollapsed > collapsed.size()) wordEndCollapsed = collapsed.size();

  if (collapsed.size() <= maxBytes) return collapsed;

  const size_t wordLen = wordEndCollapsed > wordStartCollapsed ? wordEndCollapsed - wordStartCollapsed : 0;
  const size_t budget = maxBytes > 8 ? maxBytes - 8 : maxBytes;  // room for "... " / " ..."
  if (wordLen >= budget) {
    return truncateUtf8Boundary(std::string_view(collapsed).substr(wordStartCollapsed), maxBytes);
  }

  const size_t beforeTarget = wordStartCollapsed;
  const size_t half = (budget - wordLen) / 2;
  size_t winStart = beforeTarget > half ? beforeTarget - half : 0;
  while (winStart < wordStartCollapsed && (static_cast<unsigned char>(collapsed[winStart]) & 0xC0) == 0x80) winStart++;
  if (winStart > 0) {
    const size_t nextSpace = collapsed.find(' ', winStart);
    if (nextSpace != std::string::npos && nextSpace < wordStartCollapsed) winStart = nextSpace + 1;
  }
  size_t winEnd = std::min(collapsed.size(), winStart + budget);
  winEnd = winStart + static_cast<size_t>(
                          utf8SafeTruncateBuffer(collapsed.data() + winStart, static_cast<int>(winEnd - winStart)));
  if (winEnd < collapsed.size() && winEnd > wordEndCollapsed) {
    const size_t prevSpace = collapsed.rfind(' ', winEnd - 1);
    if (prevSpace != std::string::npos && prevSpace >= wordEndCollapsed) winEnd = prevSpace;
  }

  std::string clipped;
  if (winStart > 0) clipped += "... ";
  clipped.append(collapsed.data() + winStart, winEnd - winStart);
  if (winEnd < collapsed.size()) clipped += " ...";
  return clipped;
}

}  // namespace clippingText
