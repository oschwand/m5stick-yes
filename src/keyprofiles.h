#pragma once

#include <stddef.h>
#include <stdint.h>

// Key profiles: the stick's key mapping as data. One JSON document,
// settings.json at the root of the LittleFS data partition, holds any
// number of named profiles;
// each maps the three gestures (big-button tap, big-button hold, side
// button) to paced key sequences, and the document's "active" field picks
// the one the buttons run. The settings travel with the firmware, not
// inside it: the flashers write the LittleFS image built from the repo's
// data/settings.json (CLI `pio run -t uploadfs`, or the web flasher's
// data-partition part). Nothing is embedded in the sources: with no valid
// settings file every gesture is disabled, the screen says "no settings"
// and the [cfg] serial line names the reason. See the README for the
// file format.
//
// There is no layout translation anywhere: a profile names the exact keys
// to transmit and the host keyboard layout applies on top, as with any HID
// keyboard. Layout decisions are made when the file is written.
namespace keyprofiles {

constexpr size_t kMaxProfiles = 16;
constexpr size_t kMaxSteps = 16;     // per action
constexpr size_t kMaxNameLen = 24;   // 23 chars + NUL
constexpr size_t kMaxLabelLen = 11;  // "Side: macro" fits a size-2 LCD row
constexpr size_t kMaxConfigBytes = 4096;

// HID modifier bitmask, one bit per modifier. The sequence executor in
// main.cpp presses the matching KEY_LEFT/RIGHT_* usage for each set bit.
enum Mod : uint8_t {
  kModCtrl = 0x01,
  kModShift = 0x02,
  kModAlt = 0x04,
  kModGui = 0x08,
  kModRCtrl = 0x10,
  kModRShift = 0x20,
  kModRAlt = 0x40,
  kModRGui = 0x80,
};

// One key press: a key code plus the modifiers held with it. A printable
// ASCII code is sent through the keyboard library's QWERTY map (uppercase
// auto-shifts); any other code is a raw HID usage from its KEY_* set.
struct KeyStep {
  uint8_t key;
  uint8_t mods;
};

// One profile: the three gesture sequences plus the strings for the hint
// rows. An empty sequence disables that gesture (it sends nothing).
struct Profile {
  char name[kMaxNameLen];
  char label_tap[kMaxLabelLen + 1];
  char label_hold[kMaxLabelLen + 1];
  char label_side[kMaxLabelLen + 1];
  KeyStep tap[kMaxSteps];
  uint8_t tap_count;
  KeyStep hold[kMaxSteps];
  uint8_t hold_count;
  KeyStep side[kMaxSteps];
  uint8_t side_count;
};

// Mount LittleFS, parse /littlefs/settings.json and select the active
// profile (the document's "active" field). Logs one [cfg] line to Serial.
// Call from setup() before anything else here: it always leaves a valid
// profile - with no usable file, a synthetic "no settings" profile whose
// every gesture is disabled - and never writes to the filesystem (the
// flashers own its contents).
void init();

// The profile the buttons currently run.
const Profile& active();

}  // namespace keyprofiles
