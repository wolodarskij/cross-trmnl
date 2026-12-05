# Bluetooth keyboard on the page turner radio

This fork adds a Bluetooth keyboard to upstream's Bluetooth page turner. The
page turner (`lib/BlePageTurner`) owns the radio. The keyboard functions use the
same radio and the same paired remote.

## Settings

- **Settings → Connectivity → Bluetooth Page Turner** (`BleSettingsActivity`):
  the master switch (`SETTINGS.ble.enabled`), scan, pair, forget and the reader
  button map of upstream.
- **Bluetooth Keyboard** row on that screen (enabled only when the page turner
  is on) opens `BluetoothSettingsActivity`:
  - **Bluetooth Keyboard**: the keyboard switch (`SETTINGS.bluetoothEnabled`).
  - These rows show only while the keyboard switch is on:
    - **Map Buttons**: `BleButtonMapActivity`, the menu button map
      (`SETTINGS.bleKeyMap`).
    - **Keyboard layout**: `SETTINGS.bleKeyboardLayout`
      (`src/BleKeyboardLayouts.cpp`).
    - **Hide on-screen keyboard**: `SETTINGS.bleHideOnScreenKeyboard`.

Pair the keyboard or the remote on the page turner screen. The keyboard uses the
chosen remote (`SETTINGS.ble.peerAddr`). A device that was paired on the fork's
earlier Bluetooth screen is not the chosen remote: turn on the page turner and
pair it again on the page turner screen.

## Where the radio runs

`bleinput::keyboardWanted()` (`src/BleInput.cpp`) is true when the page turner
switch and the keyboard switch are on and Wi-Fi is off. `loop()` in
`src/main.cpp` sets the scene for `bleturner::tick()`:

| Screen | `bleturner::Where` | Keys go to |
| --- | --- | --- |
| A book or its menus (`isRemoteReaderContext()`) | `Reader` | the page turner (`SETTINGS.ble` button tables) |
| The page turner screen (`readsBluetoothRemote()`) | `Elsewhere` | the page turner screen (pairing, page-key learning) |
| A screen with no book open, keyboard wanted | `Keyboard` | `MappedInputManager::pollBle()` |
| A screen over an open book, keyboard wanted, radio running | `Keyboard` | `MappedInputManager::pollBle()` |
| Every other screen | `Home` or `Elsewhere` | nobody (`pollBle()` discards them) |

In the `Keyboard` scene:

- `radioVerdict()` (`lib/BlePageTurner/src/RadioPolicy.h`) lets the radio start
  when a remote is chosen and the screen has painted its first frame
  (`ActivityManager::isForegroundShown()`). It never stops the radio for
  idleness. The heap check before the start is the same as for the reader.
- `tick()` (`lib/BlePageTurner/src/Runtime.cpp`) arms the reconnect, polls the
  host and empties only the raw edge ring. The decoded keys stay in the
  `BleHid` key queue for `pollBle()`.
- `ActivityManager::loop()` passes `keepForKeyboard` to
  `bleturner::beforeScreenChange()`, so a screen change does not stop a running
  radio. A screen change into a book stops it: the book load needs the heap, and
  the reader starts the radio again after its first page.
- The CPU stays at full speed while the radio runs (`holdsCpu`), so the battery
  drains faster on these screens than with the keyboard switch off.

`pollBle(keyboardScene)` reads the key queue only in the `Keyboard` scene. It
skips release events (`KeyEvent::pressed` is false). The capture mode, the text
sink and the button map work as before.

## Wi-Fi

The C3 has one radio and no heap for the two stacks together.
`bleinput::stop()` calls `bleturner::stopNow(5000)` and returns false when the
radio did not stop. Then no Wi-Fi starts:

- `WifiSelectionActivity`: the scan and an automatic connection end the
  screen as cancelled. A connection that the user started shows the
  connection error.
- `CrossPointWebServerActivity::startAccessPoint()` goes home.
- `WifiConnector::connectToSaved()` returns false.
- `CrossPointWebServerActivity`, `OtaUpdateActivity` and
  `FontDownloadActivity` leave Wi-Fi off and open `WifiSelectionActivity`,
  which stops the radio again.

While Wi-Fi is on, `keyboardWanted()` is false, so the radio stays off.
`enterDeepSleep()` stops the radio with `bleturner::beforeSleep()`. The
dashboard sleep screen fetches a new image only when `BleHid.isRunning()` is
false.

## Build switch

`scripts/features.py` owns `FREEINK_CAP_BLE_HID_HOST`. It removes the `-D` of
`[ble_page_turner]` from `BUILD_FLAGS` and defines the switch from
`CROSSPOINT_FEATURE_BLUETOOTH` (off with `build.bat --no-bluetooth`). With the
switch at 0, `lib/BlePageTurner/src/NoRadio.cpp` and the SDK stubs link.
