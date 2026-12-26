#pragma once

#include <Epub/Page.h>

#include <memory>
#include <string>
#include <vector>

class GfxRenderer;

// Lays out a StarDict HTML definition through the EPUB chapter parser,
// yielding the same styled, paginated Pages the reader renders. Returns false
// when the fragment cannot be normalized into parseable XHTML (or on OOM) —
// the caller falls back to the plain-text viewer path.
bool buildDictionaryHtmlPages(GfxRenderer& renderer, const std::string& definition, uint16_t viewportWidth,
                              uint16_t viewportHeight, std::vector<std::unique_ptr<Page>>& pagesOut);

// Extract bounded plain text directly from laid-out dictionary Pages in logical
// reading order (handling RTL, inline spans, CJK, and discretionary hyphens)
// without re-reading or inflating .dict.dz from SD.
std::string extractDictionaryPagesPlainText(const std::vector<std::unique_ptr<Page>>& pages, size_t maxBytes);
