#pragma once

#include <I18n.h>

#include <vector>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"

// Bluetooth keyboard settings, opened from the Bluetooth menu (BleSettingsActivity). Two views:
//   Menu   - keyboard on/off, map remote buttons, keyboard layout, hide on-screen keyboard.
//   Layout - keyboard layout picker (see BleKeyboardLayouts.h).
// The keyboard is paired in the Bluetooth menu; lib/BlePageTurner owns the radio.
class BluetoothSettingsActivity final : public Activity {
 public:
  explicit BluetoothSettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("BluetoothSettings", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class View { Menu, Layout };

  enum class Action { ToggleKeyboard, MapButtons, KeyboardLayout, HideOsk };
  struct MenuRow {
    Action action;
    StrId label;
  };

  View view = View::Menu;
  std::vector<MenuRow> menuRows;
  int menuIndex = 0;
  int layoutIndex = 0;
  bool lastConnected = false;

  ButtonNavigator buttonNavigator;

  void rebuildMenuRows();
  void handleMenuConfirm();
  void selectLayout(int index);
  std::string menuValue(int index) const;  // right-hand value of a menu row
};
