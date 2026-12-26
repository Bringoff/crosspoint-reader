#pragma once

#include <array>
#include <atomic>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"
#include "vocabulary/AnkiVocabStore.h"

// Sliding-window viewer for words saved to the Anki vocabulary list.
// Opens entries in DictionaryDefinitionActivity and supports deleting cards
// with confirmation, matching EpubReaderClippingListActivity's low-RAM pattern.
class SavedWordsActivity final : public UiListActivity {
 public:
  SavedWordsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, bool rootMode = false);

  void onEnter() override;
  void render(RenderLock&&) override;

 private:
  void refreshCount();
  void rebuildRows();
  void refreshRowWindow(int start);
  bool resolveCardIdLocked(int index, std::string& outId) const;
  void readSelected();
  void showDeleteConfirmation();
  void deleteSelected();

  int listCount() const override { return static_cast<int>(totalCount.load()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  void onBackButton() override;
  bool handleCustomInput() override;
  bool handleButtons() override;
  const char* headerTitle() const override;
  void drawChrome() override;

  static constexpr int ROW_WINDOW = 8;
  const bool rootMode;
  std::atomic<uint32_t> totalCount{0};
  std::vector<AnkiVocabStore::CardSummary> windowEntries;
  std::array<std::string, ROW_WINDOW> subtitles;
  std::array<freeink::ui::ListItem, ROW_WINDOW> rowItems;
  int windowStart = -1;
  int windowCount = 0;
  OptionPopup confirmPopup;
  bool confirmingDelete = false;
  bool initialListRender = true;
};
