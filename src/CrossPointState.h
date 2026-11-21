#pragma once
#include <ArduinoJson.h>
#include <PersistableStore.h>

#include <cstdint>
#include <string>

class CrossPointState : public PersistableStore<CrossPointState> {
  CrossPointState() = default;

  friend class PersistableStore<CrossPointState>;

 public:
  static constexpr uint8_t SLEEP_RECENT_COUNT = 16;

  std::string openEpubPath;
  uint16_t recentSleepImages[SLEEP_RECENT_COUNT] = {};
  uint8_t recentSleepPos = 0;
  uint8_t recentSleepFill = 0;
  uint16_t recentOverlaySleepImages[SLEEP_RECENT_COUNT] = {};
  uint8_t recentOverlaySleepPos = 0;
  uint8_t recentOverlaySleepFill = 0;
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

  bool isRecentSleep(uint16_t idx, uint8_t checkCount) const;
  bool isRecentOverlaySleep(uint16_t idx, uint8_t checkCount) const;

  void pushRecentSleep(uint16_t idx);
  void pushRecentOverlaySleep(uint16_t idx);
};

#define APP_STATE CrossPointState::getInstance()
