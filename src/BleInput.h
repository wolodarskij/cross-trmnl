#pragma once

// CrossPoint <-> FreeInk BLE HID host glue.
//
// Key helpers for the Bluetooth keyboard over freeink::BleKeyboardHost (the
// `BleHid` singleton), whose radio lib/BlePageTurner starts and stops.
//
// The (kind, value) pair produced by encodeKey() is the stable identity stored in
// CrossPointSettings::bleKeyMap. Page-turner remotes emit "special" keys
// (PageUp/PageDown/arrows); plain keyboards emit usage codes. We deliberately
// ignore modifiers and the printable char for matching (page turners don't use
// modifiers), keeping the persisted entry a trivial two-byte comparison.

#include <BleKeyboardHost.h>

#include <cstdint>

#include "BleKeyboardLayouts.h"

class GfxRenderer;
class MappedInputManager;

namespace bleinput {

// The Bluetooth keyboard is wanted on the screens the page turner does not serve:
// the page turner switch (SETTINGS.ble.enabled, the radio's master switch) and
// the keyboard switch (SETTINGS.bluetoothEnabled) are on, and Wi-Fi is off. The
// radio itself belongs to lib/BlePageTurner (bleturner::Where::Keyboard).
bool keyboardWanted();

// Stop the radio before Wi-Fi comes up (the C3 shares one radio and a tight heap
// between the two stacks). False: the radio is still up, so Wi-Fi must not start.
// keyboardWanted() keeps it down while Wi-Fi is on.
bool stop();

// Encode a decoded key event into the stable (kind, value) identity used by the
// settings map. kind: 0 = SpecialKey, 1 = HID usage. Returns false when the event
// carries no usable identity (no special key and no usage code).
bool encodeKey(const freeink::KeyEvent& ev, uint8_t& kind, uint8_t& value);

// Human-readable name for a stored (kind, value) identity, for the mapping UI.
// Writes a null-terminated string into out (e.g. "Page Down", "Key 0x4B").
void describeKey(uint8_t kind, uint8_t value, char* out, size_t outLen);

// --- Text entry (keyboard layouts) --------------------------------------------

// Feed every decoded key event through here (MappedInputManager::pollBle does)
// so lock-state keys are tracked regardless of which consumer gets the event.
// Today that is Caps Lock, which HID reports do not carry as a modifier bit.
void observeKey(const freeink::KeyEvent& ev);

// The layout selected in SETTINGS.bleKeyboardLayout (US when the id is unknown).
const blelayout::Layout& activeLayout();

// Translate a key event into the UTF-8 text it types under the active layout.
// Writes a null-terminated string of at most 3 bytes + NUL into out (outLen must
// be >= 5). Returns false when the event types nothing: special keys, unknown
// usages, empty levels, and Ctrl/Alt/GUI chords (AltGr is a level, not a
// chord). Text consumers must use this instead of KeyEvent::ch, which the SDK
// resolves as US QWERTY only.
bool keyText(const freeink::KeyEvent& ev, char* out, size_t outLen);

}  // namespace bleinput
