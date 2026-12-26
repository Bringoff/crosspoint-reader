#include "DictionarySettingsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <utility>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"

namespace fui = freeink::ui;

namespace {

constexpr unsigned long REORDER_HOLD_MS = 500;

enum class RowAction : uint8_t {
  Toggle,
  MoveUp,
  MoveDown,
  MoveToTop,
};

}  // namespace

void DictionarySettingsActivity::onEnter() {
  {
    RenderLock lock;
    DictionaryRegistry::loadConfigured(SETTINGS.dictionaryName, items, /*includeDisplayNames=*/true);
    edited = false;
    rebuildRowLabels();
  }
  UiListActivity::onEnter();
}

void DictionarySettingsActivity::onExit() {
  if (edited && !DictionaryRegistry::saveConfigured(items)) {
    LOG_ERR("DREG", "Failed to save dictionary configuration");
  }
  UiListActivity::onExit();
}

const char* DictionarySettingsActivity::headerTitle() const { return tr(STR_DICTIONARIES); }

void DictionarySettingsActivity::rebuildRowLabels() {
  const size_t count = std::min(items.size(), DictionaryRegistry::MAX_CONFIGURED);
  for (size_t i = 0; i < count; ++i) {
    char prefix[12];
    snprintf(prefix, sizeof(prefix), "%u. ", static_cast<unsigned>(i + 1));
    rowLabels[i] = std::string(prefix) + items[i].displayName;
    rowItems[i] = fui::ListItem{};
    rowItems[i].label = rowLabels[i].c_str();
    rowItems[i].actionValue = static_cast<int16_t>(i);
  }
}

void DictionarySettingsActivity::activateIndex(const int index) {
  if (actionPopup.isActive() || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  {
    RenderLock lock;
    items[static_cast<size_t>(index)].enabled = !items[static_cast<size_t>(index)].enabled;
    edited = true;
  }
  requestUpdate();
}

void DictionarySettingsActivity::onRowLongPress(const int index) {
  if (actionPopup.isActive() || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  nav.selected = index;
  showItemActions(index);
}

void DictionarySettingsActivity::showItemActions(const int index) {
  if (actionPopup.isActive() || index < 0 || index >= listCount()) return;

  const auto idx = static_cast<size_t>(index);
  const int total = listCount();
  std::array<RowAction, 4> actions{};
  std::array<const char*, 4> labels{};
  int actionCount = 0;

  actions[actionCount] = RowAction::Toggle;
  labels[actionCount++] = items[idx].enabled ? tr(STR_DICT_DISABLE) : tr(STR_DICT_ENABLE);

  if (index > 0) {
    actions[actionCount] = RowAction::MoveUp;
    labels[actionCount++] = tr(STR_DICT_MOVE_UP);
  }
  if (index + 1 < total) {
    actions[actionCount] = RowAction::MoveDown;
    labels[actionCount++] = tr(STR_DICT_MOVE_DOWN);
  }
  if (index > 1) {
    actions[actionCount] = RowAction::MoveToTop;
    labels[actionCount++] = tr(STR_DICT_MOVE_TOP);
  }

  actionPopup.show(items[idx].displayName.c_str(), labels.data(), actionCount, 0,
                   [this, index, actions, actionCount](const int chosen) {
                     if (chosen < 0 || chosen >= actionCount) {
                       requestUpdate();
                       return;
                     }
                     RenderLock lock;
                     if (index < 0 || index >= listCount()) return;
                     const auto pos = static_cast<size_t>(index);
                     int newSelected = index;
                     switch (actions[static_cast<size_t>(chosen)]) {
                       case RowAction::Toggle:
                         items[pos].enabled = !items[pos].enabled;
                         break;
                       case RowAction::MoveUp:
                         if (pos > 0) {
                           std::swap(items[pos], items[pos - 1]);
                           newSelected = index - 1;
                         }
                         break;
                       case RowAction::MoveDown:
                         if (pos + 1 < items.size()) {
                           std::swap(items[pos], items[pos + 1]);
                           newSelected = index + 1;
                         }
                         break;
                       case RowAction::MoveToTop:
                         if (pos > 0) {
                           std::rotate(items.begin(), items.begin() + static_cast<long>(pos),
                                       items.begin() + static_cast<long>(pos + 1));
                           newSelected = 0;
                         }
                         break;
                     }
                     edited = true;
                     rebuildRowLabels();
                     nav.selected = newSelected;
                     nav.follow(listCount());
                     requestUpdate();
                   });
  requestUpdate();
}

bool DictionarySettingsActivity::handleCustomInput() {
  return actionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool DictionarySettingsActivity::handleButtons() {
  if (mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, REORDER_HOLD_MS)) {
    showItemActions(nav.selected);
    return true;
  }
  return UiListActivity::handleButtons();
}

void DictionarySettingsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fullWidthContentMargin());

  if (items.empty()) {
    screen.centeredText(tr(STR_DICT_NONE_INSTALLED), screen.theme().bodyText);
    return;
  }

  const int helpHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const fui::Rect band = screen.takeBottom(static_cast<int16_t>(helpHeight + metrics.verticalSpacing));
  GUI.drawHelpText(renderer, Rect{band.x, band.y + metrics.verticalSpacing, band.width, helpHeight},
                   mappedInput.hasTouch() ? tr(STR_DICT_ORDER_HINT_TOUCH) : tr(STR_DICT_ORDER_HINT_BUTTONS));

  const size_t count = std::min(items.size(), DictionaryRegistry::MAX_CONFIGURED);
  for (size_t i = 0; i < count; ++i) {
    GUI.setCheckboxRow(rowItems[i], items[i].enabled);
  }

  fui::ListProps props = makeListProps();
  props.items = rowItems.data();
  props.count = static_cast<uint16_t>(count);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  syncListViewport(screen, props);
  screen.list(props);
}

void DictionarySettingsActivity::render(RenderLock&& lock) {
  if (actionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}
