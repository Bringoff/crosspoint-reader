#include "DictionaryWordSelectActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <Memory.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <vector>

#include "CrossPointSettings.h"
#include "DictionaryDefinitionActivity.h"
#include "components/UITheme.h"
#include "util/DictionaryRegistry.h"
#include "util/TaskWatchdog.h"

namespace {

constexpr unsigned long POPUP_DURATION_MS = 1500;

void indexBuildYield(void*) { vTaskDelay(1); }

StrId messageForLookupFailure(const Dictionary::LookupResult result) {
  switch (result) {
    case Dictionary::LookupResult::Decompress:
      return StrId::STR_DICT_DECOMPRESS_ERROR;
    case Dictionary::LookupResult::LowMemory:
      return StrId::STR_DICT_LOW_MEMORY;
    case Dictionary::LookupResult::ReadError:
      return StrId::STR_DICT_READ_FAILED;
    case Dictionary::LookupResult::Found:
    case Dictionary::LookupResult::NotFound:
      return StrId::STR_DICT_NOT_FOUND;
  }
  return StrId::STR_DICT_NOT_FOUND;
}

StrId messageForIndexFailure(const Dictionary::IndexResult result) {
  switch (result) {
    case Dictionary::IndexResult::LowMemory:
      return StrId::STR_DICT_LOW_MEMORY;
    case Dictionary::IndexResult::ReadError:
      return StrId::STR_DICT_READ_FAILED;
    case Dictionary::IndexResult::Ok:
      return StrId::STR_DICT_ERROR;
  }
  return StrId::STR_DICT_ERROR;
}

}  // namespace

void DictionaryWordSelectActivity::onEnter() {
  Activity::onEnter();
  fontId = SETTINGS.getReaderFontId();
  lookupPending = true;
  popupMsg = StrId::STR_DICT_LOOKING_UP;
  popup = Popup::Busy;
  requestUpdate();
}

void DictionaryWordSelectActivity::performLookup() {
  {
    RenderLock lock;
    popupMsg = StrId::STR_DICT_LOOKING_UP;
    popup = Popup::Busy;
  }
  requestUpdateAndWait();

  std::vector<DictionaryEntry> discovered;
  DictionaryRegistry::orderedForLookup(SETTINGS.dictionaryName, vocabulary.language.c_str(), discovered);
  if (discovered.empty()) {
    popup = Popup::Error;
    popupMsg = DictionaryRegistry::hasAnyDictionary() ? StrId::STR_DICT_NONE_ENABLED : StrId::STR_DICT_NONE_INSTALLED;
    popupTime = millis();
    requestUpdate();
    return;
  }

  // Index-only probe across all local dictionaries, reusing a single Dictionary
  // object so zero .dict/.dict.dz payloads coexist in RAM during discovery.
  // Only entries that open and index cleanly are passed down to nested lookups,
  // carrying their catalog-wide disambiguated displayName from DictionaryRegistry.
  std::vector<DictionaryDefinitionActivity::DictHit> indexedCatalog;
  indexedCatalog.reserve(discovered.size());
  std::vector<DictionaryDefinitionActivity::DictHit> hits;
  hits.reserve(discovered.size());
  bool anyOpened = false;
  Dictionary::IndexResult firstIndexError = Dictionary::IndexResult::Ok;
  Dictionary::LookupResult firstLookupError = Dictionary::LookupResult::NotFound;

  std::string probedHeadword;
  for (const auto& entry : discovered) {
    resetTaskWatchdogIfSubscribed();
    vTaskDelay(1);
    const std::string& folder = entry.name;
    if (!dict.open(folder.c_str(), vocabulary.language.c_str())) continue;
    if (dict.needsIndex()) {
      {
        RenderLock lock;
        popupMsg = StrId::STR_DICT_INDEXING;
        popup = Popup::Busy;
      }
      requestUpdateAndWait();
      Dictionary::IndexResult indexResult = Dictionary::IndexResult::Ok;
      if (!dict.buildIndex(&indexBuildYield, nullptr, &indexResult)) {
        if (firstIndexError == Dictionary::IndexResult::Ok) firstIndexError = indexResult;
        continue;
      }
      {
        RenderLock lock;
        popupMsg = StrId::STR_DICT_LOOKING_UP;
        popup = Popup::Busy;
      }
      requestUpdateAndWait();
    }
    anyOpened = true;
    const std::string& displayName = entry.displayName.empty() ? dict.displayName() : entry.displayName;
    indexedCatalog.push_back({folder, displayName});
    Dictionary::LookupResult probeResult = Dictionary::LookupResult::NotFound;
    if (dict.probe(lookupText.c_str(), probedHeadword, &probeResult)) {
      hits.push_back({folder, displayName});
    } else if (probeResult != Dictionary::LookupResult::NotFound &&
               firstLookupError == Dictionary::LookupResult::NotFound) {
      firstLookupError = probeResult;
    }
  }

  if (hits.empty()) {
    if (!anyOpened) {
      popup = Popup::Error;
      popupMsg = messageForIndexFailure(firstIndexError);
    } else if (firstLookupError != Dictionary::LookupResult::NotFound) {
      popup = Popup::Error;
      popupMsg = messageForLookupFailure(firstLookupError);
    } else {
      popup = Popup::NotFound;
      popupMsg = StrId::STR_DICT_NOT_FOUND;
    }
    popupTime = millis();
    requestUpdate();
    return;
  }

  // Inflate ONLY the first matching dictionary into RAM.
  std::string definition;
  std::string headword;
  Dictionary::LookupResult result = Dictionary::LookupResult::NotFound;
  size_t activeHitIndex = 0;
  bool found = false;
  for (size_t i = 0; i < hits.size(); ++i) {
    if (dict.folderName() != hits[i].folderName &&
        !dict.open(hits[i].folderName.c_str(), vocabulary.language.c_str())) {
      continue;
    }
    if (dict.lookup(lookupText.c_str(), definition, headword, &result)) {
      activeHitIndex = i;
      found = true;
      break;
    }
    if (result != Dictionary::LookupResult::NotFound && firstLookupError == Dictionary::LookupResult::NotFound) {
      firstLookupError = result;
    }
  }

  if (found) {
    {
      RenderLock lock;
      popup = Popup::None;
      page.reset();
    }
    if (SETTINGS.vocabularyHistoryEnabled &&
        !VocabularyStore::append(vocabulary, lookupText, headword, definition, dict.definitionsAreHtml())) {
      LOG_ERR("VOCAB", "Could not save successful dictionary lookup");
    }
    auto activity = makeUniqueNoThrow<DictionaryDefinitionActivity>(renderer, mappedInput, std::move(headword),
                                                                    std::move(definition), dict.definitionsAreHtml());
    if (!activity || !activity->enableLookup(dict, std::move(lookupText), std::move(indexedCatalog), std::move(hits),
                                             activeHitIndex, std::move(vocabulary))) {
      LOG_ERR("DICT", "OOM: definition activity");
      popup = Popup::Error;
      popupMsg = StrId::STR_DICT_LOW_MEMORY;
      popupTime = millis();
      requestUpdate();
      return;
    }
    startActivityForResult(std::move(activity), [this](const ActivityResult& result) {
      setResult(ActivityResult{result});
      finish();
    });
    return;
  }

  const auto failure = result != Dictionary::LookupResult::NotFound ? result : firstLookupError;
  popup = failure == Dictionary::LookupResult::NotFound ? Popup::NotFound : Popup::Error;
  popupMsg = messageForLookupFailure(failure);
  popupTime = millis();
  requestUpdate();
}

void DictionaryWordSelectActivity::loop() {
  if (lookupPending) {
    lookupPending = false;
    performLookup();
    return;
  }
  if (popup == Popup::NotFound || popup == Popup::Error) {
    if (millis() - popupTime >= POPUP_DURATION_MS) {
      result.isCancelled = popup == Popup::Error;
      finish();
    }
  }
}

void DictionaryWordSelectActivity::render(RenderLock&&) {
  renderer.clearScreen();

  auto* fcm = renderer.getFontCacheManager();
  auto scope = fcm->createPrewarmScope();
  if (page) page->render(renderer, fontId, marginLeft, marginTop);
  scope.endScanAndPrewarm();
  if (page) page->render(renderer, fontId, marginLeft, marginTop);

  if (popup != Popup::None) {
    GUI.drawPopup(renderer, I18N.get(popupMsg));
    return;
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
