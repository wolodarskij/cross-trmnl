#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <cstdint>
#include <string>

class CrossPointState : public PersistableStore<CrossPointState> {
  CrossPointState() = default;

  friend class PersistableStore<CrossPointState>;

 public:
  static constexpr uint8_t SLEEP_AVOID_REPEAT_LOOKBACK = 5;

  std::string openEpubPath;
  uint32_t sleepLcgCount = 0;
  uint32_t sleepLcgState = 0;
  uint32_t sleepOverlayLcgCount = 0;
  uint32_t sleepOverlayLcgState = 0;
  uint8_t readerActivityLoadCount = 0;
  bool lastSleepFromReader = false;
  bool showBootScreen = true;
  // Not persisted: set by enterDeepSleep() when the dashboard activity is on
  // screen, read by SleepActivity to keep the dashboard visible during sleep.
  bool sleepingFromDashboard = false;
  // Which screen in /dashboards the user last selected (DashboardSet id, no
  // extension). State rather than a setting: the user picks it by pressing
  // Left/Right on the dashboard, never from the settings menu. Empty means
  // "no pick yet" - the dashboard then shows the first screen it finds.
  std::string dashboardScreenId;
  // Which list in /tasks was last opened (file stem, no extension), so the
  // list picker reopens on it. Nothing else follows it.
  std::string taskListId;
  // Which list the Tasks sleep screen shows. Chosen explicitly ("Show on sleep
  // screen" in the list picker) and never moved by merely opening a list.
  // Empty or missing on the card means the first list — see
  // tasks::sleepListId(), which both the picker's marker and the sleep screen
  // go through so the two can never disagree.
  std::string taskSleepListId;

  static const char* getFilePath() { return "/.crosspoint/state.json"; }
  void toJson(JsonDocument& doc) const;
  bool fromJson(JsonVariantConst doc);

  void getSleepLCG(uint32_t& seed, uint32_t& state, uint16_t& indexesLeft, uint16_t& indexesTotal) const;
  void getSleepOverlayLCG(uint32_t& seed, uint32_t& state, uint16_t& indexesLeft, uint16_t& indexesTotal) const;

  void setSleepLCG(uint32_t seed, uint32_t state, uint16_t indexesLeft, uint16_t indexesTotal);
  void setSleepOverlayLCG(uint32_t seed, uint32_t state, uint16_t indexesLeft, uint16_t indexesTotal);
};

#define APP_STATE CrossPointState::getInstance()
