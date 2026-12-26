#pragma once

#include <array>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "util/DefinitionSenses.h"

// Single-tap sense picker launched by long-pressing "+ Save" on a multi-sense
// dictionary definition. Row 0 saves the full entry; rows 1..N save the chosen
// sense immediately and return DefinitionSenseResult to the caller.
class DefinitionSensePickerActivity final : public UiListActivity {
 public:
  DefinitionSensePickerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string headword,
                                std::vector<DefinitionSense> senses);

  void onEnter() override;

 private:
  static constexpr size_t MAX_ROWS = DefinitionSenses::MAX_SENSES + 1;

  int listCount() const override { return static_cast<int>(rowCount); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  void drawChrome() override;

  std::string headword;
  std::vector<DefinitionSense> senses;
  std::array<freeink::ui::ListItem, MAX_ROWS> rowItems{};
  size_t rowCount = 0;
};
