#include "DefinitionSensePickerActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <utility>

#include "activities/ActivityResult.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"

namespace fui = freeink::ui;

DefinitionSensePickerActivity::DefinitionSensePickerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                             std::string headword, std::vector<DefinitionSense> senses)
    : UiListActivity("DefinitionSensePicker", renderer, mappedInput, /*wantsTouchLongPress=*/false),
      headword(std::move(headword)),
      senses(std::move(senses)) {}

void DefinitionSensePickerActivity::onEnter() {
  {
    RenderLock lock;
    const size_t senseCount = std::min(senses.size(), DefinitionSenses::MAX_SENSES);
    rowCount = 1 + senseCount;

    rowItems[0] = fui::ListItem{};
    rowItems[0].label = tr(STR_SAVE_FULL_ENTRY);
    rowItems[0].actionValue = 0;

    for (size_t i = 0; i < senseCount; ++i) {
      fui::ListItem item{};
      item.label = senses[i].title.c_str();
      item.subtitle = senses[i].preview.empty() ? nullptr : senses[i].preview.c_str();
      item.actionValue = static_cast<int16_t>(i + 1);
      rowItems[i + 1] = item;
    }
  }
  UiListActivity::onEnter();
}

void DefinitionSensePickerActivity::drawChrome() {
  const Rect headerRect = UITheme::getInstance().getHeaderRect(renderer, /*hasFrontButtonHints=*/true,
                                                               /*hasSideButtonHints=*/false);
  if (headword.empty()) {
    GUI.drawHeader(renderer, headerRect, tr(STR_PICK_DEFINITION));
  } else {
    GUI.drawHeader(renderer, headerRect, headword.c_str(), tr(STR_PICK_DEFINITION));
  }
}

void DefinitionSensePickerActivity::buildScreen(UiScreen& screen) {
  screen.setContentMarginFromScreen(safeAreaContentMargin(renderer));
  fui::ListProps props = makeListProps();
  props.items = rowItems.data();
  props.count = static_cast<uint16_t>(rowCount);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  syncListViewport(screen, props);
  screen.list(props);
}

void DefinitionSensePickerActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  DefinitionSenseResult result;
  if (index > 0) {
    result.text = std::move(senses[static_cast<size_t>(index - 1)].text);
  }
  setResult(std::move(result));
  finish();
}

void DefinitionSensePickerActivity::onBackButton() {
  ActivityResult result;
  result.isCancelled = true;
  setResult(std::move(result));
  finish();
}
