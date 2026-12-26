#pragma once

#include <array>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"
#include "util/DictionaryRegistry.h"

// Manage local StarDict dictionaries: enable/disable individual dictionaries
// (tap/short Confirm) and set lookup priority order (long-press / hold Confirm).
class DictionarySettingsActivity final : public UiListActivity {
 public:
  explicit DictionarySettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("DictionarySettings", renderer, mappedInput, /*wantsTouchLongPress=*/true) {}

  void onEnter() override;
  void onExit() override;
  void render(RenderLock&&) override;

 private:
  void rebuildRowLabels();
  void showItemActions(int index);

  int listCount() const override { return static_cast<int>(items.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  const char* headerTitle() const override;

  std::vector<ConfiguredDictionary> items;
  std::array<std::string, DictionaryRegistry::MAX_CONFIGURED> rowLabels;
  std::array<freeink::ui::ListItem, DictionaryRegistry::MAX_CONFIGURED> rowItems{};
  OptionPopup actionPopup;
  bool edited = false;
};
