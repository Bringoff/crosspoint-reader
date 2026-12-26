#include "SavedWordsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/reader/DictionaryDefinitionActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"
#include "util/Dictionary.h"

namespace fui = freeink::ui;

namespace {

constexpr int ENTER_DELETE_MODE_MS = 700;

std::string formatCardForViewer(const AnkiCard& card) {
  std::string out;
  out.reserve(512);
  if (!card.headword.empty() && card.headword != card.word) {
    out.push_back(DICTIONARY_PLAIN_HEADWORD_MARKER);
    out.append(card.headword);
    out.push_back('\n');
  }
  if (!card.sentence.empty()) {
    out.push_back('"');
    out.append(card.sentence);
    out.append("\"\n\n");
  }
  for (size_t i = 0; i < card.definitions.size(); ++i) {
    if (i > 0) out.append("\n\n");
    if (!card.definitions[i].dictionary.empty()) {
      out.push_back(DICTIONARY_PLAIN_HEADWORD_MARKER);
      out.append(card.definitions[i].dictionary);
      out.push_back('\n');
    }
    out.append(card.definitions[i].text);
  }
  if (!card.book.empty() || !card.author.empty()) {
    out.append("\n\n-- ");
    out.append(card.book);
    if (!card.book.empty() && !card.author.empty()) out.append(", ");
    out.append(card.author);
  }
  return out;
}

}  // namespace

SavedWordsActivity::SavedWordsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool rootMode)
    : UiListActivity("SavedWords", renderer, mappedInput, /*wantsTouchLongPress=*/true), rootMode(rootMode) {}

void SavedWordsActivity::onEnter() {
  {
    RenderLock lock;
    initialListRender = true;
    refreshCount();
    rebuildRows();
  }
  UiListActivity::onEnter();
}

const char* SavedWordsActivity::headerTitle() const { return tr(STR_SAVED_WORDS); }

void SavedWordsActivity::drawChrome() {
  const Rect headerRect = UITheme::getInstance().getHeaderRect(renderer, /*hasFrontButtonHints=*/true,
                                                               /*hasSideButtonHints=*/false);
  GUI.drawHeader(renderer, headerRect, headerTitle());
}

void SavedWordsActivity::refreshCount() { totalCount.store(AnkiVocabStore::countEntries()); }

void SavedWordsActivity::rebuildRows() {
  windowStart = -1;
  windowCount = 0;
  windowEntries.clear();
  rowItems = {};
}

void SavedWordsActivity::refreshRowWindow(const int start) {
  const int total = listCount();
  int clamped = std::max(0, start);
  if (clamped > total - ROW_WINDOW) clamped = std::max(0, total - ROW_WINDOW);
  if (clamped == windowStart && windowCount > 0) return;

  windowEntries.clear();
  rowItems = {};
  if (!AnkiVocabStore::readWindow(static_cast<size_t>(clamped), ROW_WINDOW, windowEntries, totalCount.load())) {
    windowCount = 0;
    windowStart = -1;
    return;
  }

  windowCount = static_cast<int>(windowEntries.size());
  for (int slot = 0; slot < windowCount; ++slot) {
    const auto& entry = windowEntries[static_cast<size_t>(slot)];
    std::string& sub = subtitles[static_cast<size_t>(slot)];
    sub.clear();
    if (!entry.book.empty()) {
      sub = entry.book;
    }
    if (entry.defCount > 1) {
      char countBuf[24];
      snprintf(countBuf, sizeof(countBuf), "%s(%u)", sub.empty() ? "" : " - ", static_cast<unsigned>(entry.defCount));
      sub += countBuf;
    } else if (!entry.firstDict.empty()) {
      if (!sub.empty()) sub += " - ";
      sub += entry.firstDict;
    }

    fui::ListItem item;
    item.label = entry.word.c_str();
    item.subtitle = sub.empty() ? nullptr : sub.c_str();
    item.icon = listIconFor(UIIcon::Bookmark, 32);
    item.actionValue = static_cast<int16_t>(clamped + slot);
    rowItems[static_cast<size_t>(slot)] = item;
  }
  windowStart = clamped;
}

bool SavedWordsActivity::resolveCardIdLocked(const int index, std::string& outId) const {
  if (index < 0 || index >= listCount()) return false;
  const int slot = index - windowStart;
  if (slot >= 0 && slot < windowCount) {
    outId = windowEntries[static_cast<size_t>(slot)].id;
    return !outId.empty();
  }
  std::vector<AnkiVocabStore::CardSummary> single;
  if (!AnkiVocabStore::readWindow(static_cast<size_t>(index), 1, single, totalCount.load()) || single.empty()) {
    return false;
  }
  outId = std::move(single[0].id);
  return !outId.empty();
}

void SavedWordsActivity::readSelected() {
  const int index = nav.selected;
  if (confirmPopup.isActive() || index < 0 || index >= listCount()) return;

  AnkiCard card;
  {
    RenderLock lock;
    std::string id;
    if (!resolveCardIdLocked(index, id) || !AnkiVocabStore::readCardById(id, card)) {
      LOG_ERR("ANKI", "Failed to load saved word at index %d", index);
      return;
    }
  }
  std::string body = formatCardForViewer(card);
  auto detail = makeUniqueNoThrow<DictionaryDefinitionActivity>(renderer, mappedInput, std::move(card.word),
                                                                std::move(body), false);
  if (!detail) {
    LOG_ERR("ANKI", "OOM: saved word detail viewer");
    return;
  }
  startActivityForResult(std::move(detail), [this](const ActivityResult&) { requestUpdate(); });
}

void SavedWordsActivity::activateIndex(const int index) {
  if (confirmPopup.isActive() || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  readSelected();
}

void SavedWordsActivity::onRowLongPress(const int index) {
  if (confirmPopup.isActive() || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  showDeleteConfirmation();
}

void SavedWordsActivity::onBackButton() {
  if (rootMode) {
    activityManager.goHome(HomeMenuItem::SAVED_WORDS);
  } else {
    finish();
  }
}

void SavedWordsActivity::showDeleteConfirmation() {
  if (listCount() == 0 || confirmPopup.isActive()) return;
  confirmingDelete = true;
  const char* options[] = {tr(STR_CANCEL), tr(STR_DELETE)};
  confirmPopup.show(tr(STR_DELETE_WORD_CONFIRM), options, 2, 0, [this](const int index) {
    confirmingDelete = false;
    if (index == 1) deleteSelected();
    requestUpdate();
  });
  requestUpdate();
}

void SavedWordsActivity::deleteSelected() {
  const int index = nav.selected;
  if (index < 0 || index >= listCount()) return;
  RenderLock lock;
  std::string id;
  if (!resolveCardIdLocked(index, id)) return;
  const auto csvFormat = AnkiVocabStore::formatFromSetting(SETTINGS.ankiCsvFormat);
  if (!AnkiVocabStore::deleteCardById(id, csvFormat)) {
    LOG_ERR("ANKI", "Failed to delete saved word %s", id.c_str());
    return;
  }
  refreshCount();
  rebuildRows();
  const int remaining = listCount();
  if (remaining == 0) {
    nav.selected = 0;
    nav.top = 0;
    return;
  }
  if (nav.selected >= remaining) nav.selected = remaining - 1;
  nav.follow(remaining);
}

bool SavedWordsActivity::handleCustomInput() {
  if (confirmPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return true;
  if (confirmingDelete) {
    confirmingDelete = false;
    requestUpdate();
    return true;
  }
  return false;
}

bool SavedWordsActivity::handleButtons() {
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, ENTER_DELETE_MODE_MS)) {
    showDeleteConfirmation();
    return true;
  }
  return UiListActivity::handleButtons();
}

void SavedWordsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
  if (listCount() == 0) {
    screen.centeredText(tr(STR_NO_SAVED_WORDS), screen.theme().bodyText);
    return;
  }

  if (!mappedInput.hasTouch()) {
    const int helpHeight = renderer.getLineHeight(UI_10_FONT_ID);
    const fui::Rect band = screen.takeBottom(static_cast<int16_t>(helpHeight + metrics.verticalSpacing));
    GUI.drawHelpText(renderer, Rect{band.x, band.y + metrics.verticalSpacing, band.width, helpHeight},
                     tr(STR_HOLD_SELECT_TO_DELETE));
  }

  fui::ListProps props = makeListProps();
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  syncListViewport(screen, props);
  refreshRowWindow(nav.top);
  if (windowCount <= 0) {
    screen.centeredText(tr(STR_MEMORY_ERROR), screen.theme().bodyText);
    return;
  }
  props.items = rowItems.data();
  props.itemsWindowFirst = static_cast<uint16_t>(windowStart);
  props.itemsWindowCount = static_cast<uint16_t>(windowCount);
  screen.list(props);
}

void SavedWordsActivity::render(RenderLock&& lock) {
  if (confirmPopup.processRender(renderer, mappedInput)) return;
  if (initialListRender && listCount() > 0) {
    renderer.clearScreen();
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  }
  initialListRender = false;
  UiListActivity::render(std::move(lock));
}
