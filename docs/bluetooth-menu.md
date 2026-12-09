# Bluetooth menu

`BleSettingsActivity` (`src/activities/settings/BleSettingsActivity.h`,
`src/activities/settings/BleSettingsActivity.cpp`) is the Bluetooth menu.
**Settings → Connectivity → Bluetooth** (`SettingAction::Bluetooth` in
`src/activities/settings/SettingsActivity.cpp`) opens it.

The page turner and the keyboard are two separate parts of this menu. The radio
switch and the pairing rows belong to the menu, because both parts use them.

## Views

The activity is a `UiListActivity` with one list. `view` selects its rows.

| View | Title | Rows |
| --- | --- | --- |
| `Menu` | Bluetooth (`STR_BLUETOOTH`) | **Bluetooth** switch, **Scan for Devices**, **Paired Devices**, **Page Turner**, **Keyboard** |
| `Scan` | Scan for Devices (`STR_BT_SCAN`) | scan/stop row, the found devices |
| `Paired` | Paired Devices (`STR_BT_PAIRED_REMOTES`) | the bonded devices, each with **Forget** |
| `PageTurner` | Page Turner (`STR_BT_PAGE_TURNER`) | **Map Buttons** |
| `Mapping` | Map Buttons | the reader actions of the page turner (`MAP_ACTIONS`) |

Rows of the `Menu` view:

- **Bluetooth**: toggles `SETTINGS.ble.enabled`, the radio switch, and calls
  `bleturner::switchOn()` or `bleturner::switchOff()`. Its subtitle shows the
  radio status, the name of the linked device or the last connect failure.
- **Scan for Devices**: starts a 15 s scan (`bleturner::scan()`) and opens the
  `Scan` view. A device chosen there is paired (`bleturner::pair()`), and the
  `Menu` view comes back. Remotes and keyboards pair here. Enabled only while the
  radio runs.
- **Paired Devices**: opens the `Paired` view. Enabled only while the radio runs.
- **Page Turner**: opens the `PageTurner` view. Enabled only while the Bluetooth
  switch is on.
- **Keyboard**: opens `BluetoothSettingsActivity`
  (`src/activities/settings/BluetoothSettingsActivity.h`): the keyboard switch
  (`SETTINGS.bluetoothEnabled`), the menu button map, the keyboard layout and
  the on-screen keyboard option. Enabled only while the Bluetooth switch is on.

Rows of the `PageTurner` view:

- **Map Buttons**: opens the `Mapping` view. Enabled only while a remote is
  connected. Confirm on a row learns the next remote button; a hold of Confirm
  (or a long touch) clears the row.

## Back

- `Scan`, `Paired` → `Menu` (a running scan stops).
- `Mapping` → `PageTurner`.
- `PageTurner` → `Menu`.
- `Menu` → closes the activity.
- While a button is being learned, Back stops the learning only.

## What uses it

- `SettingsActivity` (`SettingAction::Bluetooth`).

The reader menu row **Bluetooth** (`MenuAction::BLUETOOTH` in
`src/activities/reader/EpubReaderMenuActivity.cpp`) toggles the same radio
switch, `SETTINGS.ble.enabled`.

## What it uses

- `lib/BlePageTurner` (`BlePageTurner.h`): the radio, the scan, the bonds, the
  linked device and the button tables.
- `SETTINGS.ble` (`src/CrossPointSettings.h`): the radio switch and the remote
  tables, saved with `SETTINGS.saveToFile()`.
- `BluetoothSettingsActivity`: the keyboard part.

`readsBluetoothRemote()` is true, so the main loop gives the remote's keys to
this screen (pairing, button learning). See
[bluetooth-keyboard.md](./bluetooth-keyboard.md) for the radio scenes and the
keyboard.
