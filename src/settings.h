#pragma once

#include <stddef.h>
#include <stdint.h>

// Device settings: the stick's key mapping, idle power ladder, click beep
// and screen brightness as data. One JSON document, settings.json at the
// root of the LittleFS data partition, holds any number of named profiles
// - each mapping the two buttons' three gestures ("front"/"side", each
// "short"/"long"/"double") to paced key sequences - plus the device-wide
// "power", "beep" and "screen" sections. The settings travel with the
// firmware, not inside it: the flashers write the LittleFS image built
// from the repo's data/settings.json (CLI `pio run -t uploadfs`, or the
// web flasher's data-partition part). The profiles have no embedded
// default - with no valid settings file every gesture is disabled, the
// screen says "no settings" and the [cfg] serial line names the reason -
// while the power/beep/screen sections fall back to built-in values (the
// pre-settings firmware constants) so a stick without a file still blanks,
// sleeps and beeps on its own. See the README for the file format.
//
// The active profile is not necessarily the file's first one: the stick
// remembers the chosen index in NVS (one number) and the side button's
// triple press advances it, so several profiles in one file are usable
// without rewriting it. The file's order is the cycle order.
//
// There is no layout translation anywhere: a profile names the exact keys
// to transmit and the host keyboard layout applies on top, as with any HID
// keyboard. Layout decisions are made when the file is written.
namespace settings {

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

// The three gestures a button can run, named "short"/"long"/"double" in
// the file. The enum value indexes ButtonActions::steps/count rows.
// ("short" and "long" are C++ keywords, so the enum spells them k-prefixed.)
enum class Gesture : uint8_t {
  kShort = 0,
  kLong = 1,
  kDouble = 2,
};
constexpr size_t kGestureCount = 3;

// One button's gesture sequences. An empty sequence disables that gesture
// (it sends nothing).
struct ButtonActions {
  KeyStep steps[kGestureCount][kMaxSteps];
  uint8_t count[kGestureCount];
};

// One profile: the two buttons' gesture sequences plus the strings for the
// hint rows. The file's "labels" keeps its "tap"/"hold"/"side" keys: they
// label the front-short, front-long and side-short rows.
struct Profile {
  char name[kMaxNameLen];
  char label_tap[kMaxLabelLen + 1];
  char label_hold[kMaxLabelLen + 1];
  char label_side[kMaxLabelLen + 1];
  ButtonActions front;  // the big button
  ButtonActions side;   // the small side button
};

// Idle power ladder, in seconds of stillness; 0 disables a stage. The
// built-in defaults reproduce the pre-settings firmware: blank after 10 s,
// deep sleep after 60 s, no full power-off.
struct PowerSettings {
  uint16_t screen_off_s;  // screen blanks, device stays awake and connected
  uint16_t deepsleep_s;   // motion-wakeable deep sleep / PMU sleep
  uint16_t poweroff_s;    // full power-off; only the power button or USB revive
};

// Click feedback: the big button's single-tone chirp and the profile
// switch's two-tone chirp both derive from this section. Built-in
// defaults are the old CLICK_BEEP_* constants.
struct BeepSettings {
  bool enabled;
  uint16_t freq_hz;
  uint16_t duration_ms;
  uint8_t volume;  // 0-255; scales the buzzer duty / I2S speaker level
};

// Screen brightness, 0-100, scaled once in setup() to the 0-255 range
// M5.Lcd.setBrightness takes. Built-in default: 16 on the C Plus (reproduces
// the old 2.5 V backlight level on its wider LDO2 span), 12 on the StickS3.
struct ScreenSettings {
  uint8_t brightness;
};

// Mount LittleFS, parse /littlefs/settings.json, read the NVS-remembered
// active profile index and clamp it to the file's profile count. Logs one
// [cfg] line to Serial. Call from setup() before anything else here: it
// always leaves a valid profile - with no usable file, a synthetic "no
// settings" profile whose every gesture is disabled - and never writes to
// the filesystem (the flashers own its contents; the NVS number is only
// ever written by select_next_profile). power()/beep()/screen() keep their
// built-in fallbacks when the file is absent or leaves a section
// unconfigured.
void init();

// The profile the buttons run: the NVS-remembered index into the parsed
// file (the first profile after a fresh flash, since NVS starts at 0).
const Profile& profile();

// Number of profiles in the parsed file (>= 1 after init()).
size_t profile_count();

// Advance the active profile to the next one, wrapping around, and
// persist the choice in NVS (namespace "m5yes", key "profile": a single
// uint8, nothing else). Returns the new active index. A single-profile
// file is a no-op that writes nothing.
size_t select_next_profile();

// The device-wide sections, with built-in fallbacks when unconfigured.
const PowerSettings& power();
const BeepSettings& beep();
const ScreenSettings& screen();

}  // namespace settings
