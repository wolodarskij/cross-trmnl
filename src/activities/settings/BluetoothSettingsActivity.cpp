#include "BluetoothSettingsActivity.h"

#include <BleKeyboardHost.h>
#include <GfxRenderer.h>

#include <cstring>

#include "BleButtonMapActivity.h"
#include "BleInput.h"
#include "BleKeyboardLayouts.h"
#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/SimpleList.h"
#include "components/UITheme.h"

void BluetoothSettingsActivity::onEnter() {
  Activity::onEnter();
  view = View::Menu;
  menuIndex = 0;
  lastConnected = BleHid.isConnected();
  rebuildMenuRows();
  requestUpdate();
}

void BluetoothSettingsActivity::rebuildMenuRows() {
  menuRows.clear();
  menuRows.reserve(4);
  menuRows.push_back({Action::ToggleKeyboard, StrId::STR_BT_KEYBOARD});
  if (SETTINGS.bluetoothEnabled) {
    menuRows.push_back({Action::MapButtons, StrId::STR_BT_MAP_BUTTONS});
    menuRows.push_back({Action::KeyboardLayout, StrId::STR_BT_KEYBOARD_LAYOUT});
    menuRows.push_back({Action::HideOsk, StrId::STR_BT_HIDE_OSK});
  }
  if (menuIndex >= static_cast<int>(menuRows.size())) menuIndex = 0;
}

void BluetoothSettingsActivity::selectLayout(int index) {
  if (index < 0 || index >= blelayout::count()) return;
  const char* id = blelayout::at(static_cast<uint8_t>(index)).id;
  if (strcmp(SETTINGS.bleKeyboardLayout, id) != 0) {
    strncpy(SETTINGS.bleKeyboardLayout, id, sizeof(SETTINGS.bleKeyboardLayout) - 1);
    SETTINGS.bleKeyboardLayout[sizeof(SETTINGS.bleKeyboardLayout) - 1] = '\0';
    SETTINGS.saveToFile();
  }
  view = View::Menu;
  requestUpdate();
}

void BluetoothSettingsActivity::handleMenuConfirm() {
  if (menuRows.empty()) return;
  switch (menuRows[menuIndex].action) {
    case Action::ToggleKeyboard:
      // The main loop reads the switch (bleinput::keyboardWanted) and keeps the radio up to match.
      SETTINGS.bluetoothEnabled = SETTINGS.bluetoothEnabled ? 0 : 1;
      SETTINGS.saveToFile();
      rebuildMenuRows();
      requestUpdate();
      break;
    case Action::MapButtons:
      startActivityForResult(std::make_unique<BleButtonMapActivity>(renderer, mappedInput),
                             [this](const ActivityResult&) {
                               rebuildMenuRows();
                               requestUpdate();
                             });
      break;
    case Action::KeyboardLayout:
      view = View::Layout;
      layoutIndex = blelayout::indexOf(bleinput::activeLayout());
      requestUpdate();
      break;
    case Action::HideOsk:
      SETTINGS.bleHideOnScreenKeyboard = SETTINGS.bleHideOnScreenKeyboard ? 0 : 1;
      SETTINGS.saveToFile();
      requestUpdate();
      break;
  }
}

void BluetoothSettingsActivity::loop() {
  // The sub-header shows the link.
  const bool connected = BleHid.isConnected();
  if (connected != lastConnected) {
    lastConnected = connected;
    requestUpdate();
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    if (view == View::Menu) {
      finish();
    } else {
      view = View::Menu;
      requestUpdate();
    }
    return;
  }

  const int count = view == View::Menu ? static_cast<int>(menuRows.size()) : blelayout::count();
  int* idx = view == View::Menu ? &menuIndex : &layoutIndex;
  buttonNavigator.onNext([this, count, idx] {
    if (count > 0) *idx = ButtonNavigator::nextIndex(*idx, count);
    requestUpdate();
  });
  buttonNavigator.onPrevious([this, count, idx] {
    if (count > 0) *idx = ButtonNavigator::previousIndex(*idx, count);
    requestUpdate();
  });

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    if (view == View::Menu) {
      handleMenuConfirm();
    } else {
      selectLayout(layoutIndex);
    }
  }
}

std::string BluetoothSettingsActivity::menuValue(int index) const {
  switch (menuRows[index].action) {
    case Action::ToggleKeyboard:
      return SETTINGS.bluetoothEnabled ? tr(STR_STATE_ON) : tr(STR_STATE_OFF);
    case Action::HideOsk:
      return SETTINGS.bleHideOnScreenKeyboard ? tr(STR_STATE_ON) : tr(STR_STATE_OFF);
    case Action::KeyboardLayout:
      return I18N.get(bleinput::activeLayout().nameId);
    default:
      return "";
  }
}

void BluetoothSettingsActivity::render(RenderLock&&) {
  renderer.clearScreen();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_BT_KEYBOARD));

  // Sub-header: the linked remote, or the picker's own title in the Layout view.
  const char* status = view == View::Layout   ? tr(STR_BT_KEYBOARD_LAYOUT)
                       : BleHid.isConnected() ? BleHid.connectedName()
                                              : tr(STR_BT_NOT_CONNECTED);
  GUI.drawSubHeader(renderer, Rect{0, metrics.topPadding + metrics.headerHeight, pageWidth, metrics.tabBarHeight},
                    status);

  const int topOffset = metrics.topPadding + metrics.headerHeight + metrics.tabBarHeight + metrics.verticalSpacing;
  const int contentHeight = pageHeight - topOffset - metrics.buttonHintsHeight - metrics.verticalSpacing;
  const Rect listRect{0, topOffset, pageWidth, contentHeight};

  if (view == View::Menu) {
    simplelist::draw(
        renderer, listRect, static_cast<int>(menuRows.size()), menuIndex,
        [this](int i) { return std::string(I18N.get(menuRows[i].label)); }, [this](int i) { return menuValue(i); });
  } else {
    simplelist::draw(renderer, listRect, blelayout::count(), layoutIndex,
                     [](int i) { return std::string(I18N.get(blelayout::at(static_cast<uint8_t>(i)).nameId)); });
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer();
}
