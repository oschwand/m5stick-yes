#include "settings.h"

#include <ArduinoJson.h>
#include <BleKeyboard.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_partition.h>
#include <stdio.h>
#include <string.h>

namespace settings {
namespace {

// Opened through the Arduino LittleFS wrapper, which prefixes the
// /littlefs VFS mount point itself: this path is filesystem-relative (the
// file sits at the FS root). A "/littlefs/" prefix here would double the
// path and every exists()/open() would fail.
constexpr const char* kConfigPath = "/settings.json";
constexpr size_t kNoteLen = 96;  // reason/warning text carried to the [cfg] line

// The active profile index lives in NVS as one number - nothing else. A
// missing namespace (fresh flash, or the whole chip was erased) reads back
// 0, i.e. the file's first profile. NVS is never touched by the flashers
// (the web tabs write only their own flash regions), so the choice
// survives reboots, firmware re-flashes and settings rewrites alike.
constexpr const char* kNvsNamespace = "m5yes";
constexpr const char* kNvsProfileKey = "profile";

// Key names accepted in a step's "key" field, mapped to the BLE keyboard
// library's KEY_* usage codes. "f1".."f24" are parsed instead of tabulated.
struct KeyNameEntry {
  const char* name;
  uint8_t code;
};

const KeyNameEntry kKeyNameEntries[] = {
    {"enter", KEY_RETURN},        {"return", KEY_RETURN},
    {"esc", KEY_ESC},             {"escape", KEY_ESC},
    {"backspace", KEY_BACKSPACE}, {"bs", KEY_BACKSPACE},
    {"tab", KEY_TAB},             {"space", ' '},
    {"capslock", KEY_CAPS_LOCK},  {"delete", KEY_DELETE},
    {"del", KEY_DELETE},          {"insert", KEY_INSERT},
    {"ins", KEY_INSERT},          {"printscreen", KEY_PRTSC},
    {"prtsc", KEY_PRTSC},         {"home", KEY_HOME},
    {"end", KEY_END},             {"pgup", KEY_PAGE_UP},
    {"pageup", KEY_PAGE_UP},      {"pgdn", KEY_PAGE_DOWN},
    {"pagedown", KEY_PAGE_DOWN},  {"up", KEY_UP_ARROW},
    {"down", KEY_DOWN_ARROW},     {"left", KEY_LEFT_ARROW},
    {"right", KEY_RIGHT_ARROW},
};

// Modifier names accepted in a step's "mods" array, mapped to Mod bits.
struct ModNameEntry {
  const char* name;
  Mod mod;
};

const ModNameEntry kModNameEntries[] = {
    {"ctrl", kModCtrl},  {"shift", kModShift}, {"alt", kModAlt}, {"gui", kModGui},
    {"win", kModGui},    {"cmd", kModGui},     {"altgr", kModRAlt},
    {"rctrl", kModRCtrl}, {"rshift", kModRShift}, {"rgui", kModRGui},
};

// Parsed state. init() guarantees g_profile_count >= 1; a failed parse
// leaves it at 0 until init() installs the synthetic no-settings profile.
// g_active_profile indexes into it: 0 on a fresh flash, then whatever the
// side button's triple press last selected.
Profile g_profiles[kMaxProfiles];
size_t g_profile_count = 0;
size_t g_active_profile = 0;

// Device-wide sections with built-in fallbacks (the pre-settings firmware
// values), used whenever the file leaves a field or the whole file out.
// Brightness: the StickS3's PWM backlight preferred 12 where the C Plus's
// LDO2-voltage light wanted 16 (its wider span lands a step dimmer).
PowerSettings g_power = {10, 60, 0};
BeepSettings g_beep = {true, 3200, 60, 128};
#if defined(BOARD_M5STICK_S3)
ScreenSettings g_screen = {12};
#else
ScreenSettings g_screen = {16};
#endif

// Config file scratch buffer (bss, not stack: the C Plus keeps loopTask
// stack headroom tight). Reused across boots' parses.
char g_file_buf[kMaxConfigBytes + 1];

bool parse_f_key(const char* name, uint8_t* code) {
  if ((name[0] != 'f' && name[0] != 'F') || name[1] == '\0') {
    return false;
  }
  int fn = 0;
  for (const char* p = name + 1; *p != '\0'; ++p) {
    if (*p < '0' || *p > '9' || fn > 99) {
      return false;
    }
    fn = fn * 10 + (*p - '0');
  }
  if (fn >= 1 && fn <= 12) {
    *code = static_cast<uint8_t>(KEY_F1 + (fn - 1));
    return true;
  }
  if (fn >= 13 && fn <= 24) {
    *code = static_cast<uint8_t>(KEY_F13 + (fn - 13));
    return true;
  }
  return false;
}

bool lookup_key_name(const char* name, uint8_t* code) {
  if (parse_f_key(name, code)) {
    return true;
  }
  for (const KeyNameEntry& entry : kKeyNameEntries) {
    if (strcasecmp(name, entry.name) == 0) {
      *code = entry.code;
      return true;
    }
  }
  return false;
}

bool lookup_mod_name(const char* name, Mod* mod) {
  for (const ModNameEntry& entry : kModNameEntries) {
    if (strcasecmp(name, entry.name) == 0) {
      *mod = entry.mod;
      return true;
    }
  }
  return false;
}

// Append text to buf, truncating at cap-1 characters.
void append_truncated(char* buf, size_t cap, const char* text) {
  size_t pos = strlen(buf);
  size_t i = 0;
  while (text[i] != '\0' && pos + i + 1 < cap) {
    buf[pos + i] = text[i];
    ++i;
  }
  buf[pos + i] = '\0';
}

// Canonical display text for a key code (fallback labels; explicit
// "labels" in the file win). Printable chars show as typed, named keys as
// their uppercase name, F-keys as F<n>.
void key_display(char* buf, size_t cap, uint8_t code) {
  if (code == ' ') {
    snprintf(buf, cap, "SPACE");
    return;
  }
  if (code >= 0x20 && code < 0x7F) {
    buf[0] = static_cast<char>(code);
    buf[1] = '\0';
    return;
  }
  for (const KeyNameEntry& entry : kKeyNameEntries) {
    if (entry.code == code) {
      snprintf(buf, cap, "%s", entry.name);
      for (char* p = buf; *p != '\0'; ++p) {
        if (*p >= 'a' && *p <= 'z') {
          *p = static_cast<char>(*p - 'a' + 'A');
        }
      }
      return;
    }
  }
  if (code >= KEY_F1 && code <= KEY_F12) {
    snprintf(buf, cap, "F%d", code - KEY_F1 + 1);
    return;
  }
  if (code >= KEY_F13 && code <= KEY_F24) {
    snprintf(buf, cap, "F%d", code - KEY_F13 + 13);
    return;
  }
  snprintf(buf, cap, "?");
}

// Fallback label for one action: "-" when disabled, "macro" for a sequence,
// and the step's name with modifier prefixes ("Ctrl+B") for a single step.
void derive_label(char* buf, size_t cap, const KeyStep* steps, uint8_t count) {
  if (count == 0) {
    snprintf(buf, cap, "-");
    return;
  }
  if (count > 1) {
    snprintf(buf, cap, "macro");
    return;
  }
  buf[0] = '\0';
  const struct {
    uint8_t bit;
    const char* prefix;
  } mod_prefixes[] = {
      {kModCtrl, "Ctrl+"},   {kModShift, "Shift+"},  {kModAlt, "Alt+"},
      {kModGui, "Gui+"},     {kModRAlt, "AltGr+"},   {kModRCtrl, "RCtrl+"},
      {kModRShift, "RShift+"}, {kModRGui, "RGui+"},
  };
  for (const auto& mod : mod_prefixes) {
    if (steps[0].mods & mod.bit) {
      append_truncated(buf, cap, mod.prefix);
    }
  }
  char key_name[12];
  key_display(key_name, sizeof(key_name), steps[0].key);
  append_truncated(buf, cap, key_name);
}

// One integer setting: absent keeps the current value; present must be an
// integer in [0, max], else the whole file is rejected. path names the
// field in the [cfg] reason (e.g. "power.deepsleep").
bool parse_int_field(const JsonObject& obj, const char* key, const char* path, uint32_t max,
                     uint16_t* out, char* note) {
  const JsonVariant value = obj[key];
  if (value.isNull()) {
    return true;
  }
  if (!value.is<int>()) {
    snprintf(note, kNoteLen, "parse error: %s is not an integer", path);
    return false;
  }
  const int raw = value.as<int>();
  if (raw < 0 || static_cast<uint32_t>(raw) > max) {
    snprintf(note, kNoteLen, "parse error: %s out of range (0-%u)", path, (unsigned)max);
    return false;
  }
  *out = static_cast<uint16_t>(raw);
  return true;
}

// One boolean setting: absent keeps the current value; present must be a
// JSON boolean, else the whole file is rejected.
bool parse_bool_field(const JsonObject& obj, const char* key, const char* path, bool* out,
                      char* note) {
  const JsonVariant value = obj[key];
  if (value.isNull()) {
    return true;
  }
  if (!value.is<bool>()) {
    snprintf(note, kNoteLen, "parse error: %s is not a boolean", path);
    return false;
  }
  *out = value.as<bool>();
  return true;
}

// The device-wide sections ("power", "beep", "screen"), parsed into the
// out params (seeded with the built-in defaults by the caller, committed
// only when the whole file parses). Missing fields (or the whole section)
// keep the current values; anything present but mistyped or out of range
// rejects the file.
bool parse_device_sections(const JsonObject& root, PowerSettings* power_out,
                           BeepSettings* beep_out, ScreenSettings* screen_out, char* note) {
  for (const char* section : {"power", "beep", "screen"}) {
    const JsonVariant value = root[section];
    if (value.isNull()) {
      continue;  // section not configured: built-in defaults apply
    }
    if (!value.is<JsonObject>()) {
      snprintf(note, kNoteLen, "parse error: \"%s\" is not an object", section);
      return false;
    }
  }

  const JsonObject power = root["power"].as<JsonObject>();
  if (!power.isNull()) {
    if (!parse_int_field(power, "screenoff", "power.screenoff", 0xFFFF,
                         &power_out->screenoff_s, note)) {
      return false;
    }
    if (!parse_int_field(power, "deepsleep", "power.deepsleep", 0xFFFF,
                         &power_out->deepsleep_s, note)) {
      return false;
    }
    if (!parse_int_field(power, "poweroff", "power.poweroff", 0xFFFF, &power_out->poweroff_s,
                         note)) {
      return false;
    }
  }

  const JsonObject beep = root["beep"].as<JsonObject>();
  if (!beep.isNull()) {
    if (!parse_bool_field(beep, "enabled", "beep.enabled", &beep_out->enabled, note)) {
      return false;
    }
    if (!parse_int_field(beep, "freq", "beep.freq", 0xFFFF, &beep_out->freq_hz, note)) {
      return false;
    }
    if (!parse_int_field(beep, "duration", "beep.duration", 0xFFFF, &beep_out->duration_ms,
                         note)) {
      return false;
    }
    uint16_t volume = beep_out->volume;
    if (!parse_int_field(beep, "volume", "beep.volume", 0xFF, &volume, note)) {
      return false;
    }
    beep_out->volume = static_cast<uint8_t>(volume);
  }

  const JsonObject screen = root["screen"].as<JsonObject>();
  if (!screen.isNull()) {
    uint16_t brightness = screen_out->brightness;
    if (!parse_int_field(screen, "brightness", "screen.brightness", 100, &brightness, note)) {
      return false;
    }
    screen_out->brightness = static_cast<uint8_t>(brightness);
  }
  return true;
}

// Parses a configuration document into g_profiles / g_power / g_beep /
// g_screen. On success sets g_profile_count (the first profile is the one
// in use) and commits the device-wide sections; on failure note carries
// the reason and nothing is committed (count stays 0, the device sections
// keep their built-in defaults - the verdict is all-or-nothing, like every
// other parse error).
// note may also carry a warning on success (e.g. "no actions configured").
bool parse_config(const char* json, char* note) {
  note[0] = '\0';

  JsonDocument doc;
  const DeserializationError error = deserializeJson(doc, json);
  if (error) {
    snprintf(note, kNoteLen, "parse error: json: %s", error.c_str());
    return false;
  }
  JsonObject root = doc.as<JsonObject>();
  if (root.isNull()) {
    snprintf(note, kNoteLen, "parse error: root is not an object");
    return false;
  }
  const JsonVariant schema = root["schema"];
  if (!schema.isNull() && (!schema.is<int>() || schema.as<int>() != 1)) {
    snprintf(note, kNoteLen, "parse error: unsupported schema (want 1)");
    return false;
  }
  PowerSettings power = g_power;
  BeepSettings beep = g_beep;
  ScreenSettings screen = g_screen;
  if (!parse_device_sections(root, &power, &beep, &screen, note)) {
    return false;
  }
  const JsonArray profiles = root["profiles"].as<JsonArray>();
  if (profiles.isNull()) {
    snprintf(note, kNoteLen, "parse error: missing \"profiles\" array");
    return false;
  }
  const size_t profile_count = profiles.size();
  if (profile_count == 0) {
    snprintf(note, kNoteLen, "parse error: \"profiles\" is empty");
    return false;
  }
  if (profile_count > kMaxProfiles) {
    snprintf(note, kNoteLen, "parse error: more than %u profiles", (unsigned)kMaxProfiles);
    return false;
  }

  size_t parsed = 0;
  size_t configured_steps = 0;  // across every profile and gesture
  for (const JsonVariant profile_value : profiles) {
    const JsonObject profile = profile_value.as<JsonObject>();
    if (profile.isNull()) {
      snprintf(note, kNoteLen, "parse error: profiles[%u] is not an object", (unsigned)parsed);
      return false;
    }
    Profile& out = g_profiles[parsed];
    memset(&out, 0, sizeof(out));

    const char* name = profile["name"].is<const char*>() ? profile["name"].as<const char*>() : nullptr;
    if (name == nullptr || name[0] == '\0') {
      snprintf(out.name, sizeof(out.name), "profile %u", (unsigned)(parsed + 1));
    } else {
      snprintf(out.name, sizeof(out.name), "%.23s", name);
    }

    // Buttons ("front"/"side"), each with its "short"/"long"/"double"
    // gesture sequences. A missing button or gesture is simply
    // unconfigured (that gesture sends nothing).
    struct ButtonFields {
      const char* field;
      ButtonActions* actions;
    };
    const ButtonFields buttons[] = {
        {"front", &out.front},
        {"side", &out.side},
    };
    struct GestureFields {
      const char* field;
      Gesture gesture;
    };
    const GestureFields gestures[] = {
        {"short", Gesture::kShort},
        {"long", Gesture::kLong},
        {"double", Gesture::kDouble},
    };
    for (const ButtonFields& button : buttons) {
      const JsonObject button_obj = profile[button.field].as<JsonObject>();
      if (button_obj.isNull()) {
        continue;  // button not configured: its gestures send nothing
      }
      for (const GestureFields& gesture : gestures) {
        const JsonArray step_list = button_obj[gesture.field].as<JsonArray>();
        if (step_list.isNull()) {
          continue;  // gesture not configured: it sends nothing
        }
        // Error paths name the full field: profiles[0].front.short[2]
        char field[20];
        snprintf(field, sizeof(field), "%s.%s", button.field, gesture.field);
        if (step_list.size() > kMaxSteps) {
          snprintf(note, kNoteLen, "parse error: profiles[%u].%s: more than %u steps",
                   (unsigned)parsed, field, (unsigned)kMaxSteps);
          return false;
        }
        uint8_t step_count = 0;
        for (const JsonVariant step_value : step_list) {
          const JsonObject step = step_value.as<JsonObject>();
          if (step.isNull()) {
            snprintf(note, kNoteLen, "parse error: profiles[%u].%s[%u] is not an object",
                     (unsigned)parsed, field, (unsigned)step_count);
            return false;
          }
          const char* key_name =
              step["key"].is<const char*>() ? step["key"].as<const char*>() : nullptr;
          KeyStep parsed_step = {};
          if (key_name == nullptr || key_name[0] == '\0') {
            snprintf(note, kNoteLen, "parse error: profiles[%u].%s[%u]: missing \"key\"",
                     (unsigned)parsed, field, (unsigned)step_count);
            return false;
          }
          if (key_name[1] == '\0' && static_cast<uint8_t>(key_name[0]) >= 0x20 &&
              static_cast<uint8_t>(key_name[0]) < 0x7F) {
            parsed_step.key = static_cast<uint8_t>(key_name[0]);  // printable: sent as typed
          } else if (!lookup_key_name(key_name, &parsed_step.key)) {
            snprintf(note, kNoteLen, "parse error: profiles[%u].%s[%u]: unknown key \"%s\"",
                     (unsigned)parsed, field, (unsigned)step_count, key_name);
            return false;
          }
          const JsonArray mods = step["mods"].as<JsonArray>();
          if (!mods.isNull()) {
            for (const JsonVariant mod_value : mods) {
              const char* mod_name =
                  mod_value.is<const char*>() ? mod_value.as<const char*>() : nullptr;
              Mod mod = kModCtrl;
              if (mod_name == nullptr || !lookup_mod_name(mod_name, &mod)) {
                snprintf(note, kNoteLen,
                         "parse error: profiles[%u].%s[%u]: unknown modifier \"%s\"",
                         (unsigned)parsed, field, (unsigned)step_count,
                         mod_name != nullptr ? mod_name : "");
                return false;
              }
              parsed_step.mods |= static_cast<uint8_t>(mod);
            }
          }
          button.actions->steps[static_cast<uint8_t>(gesture.gesture)][step_count] = parsed_step;
          ++step_count;
        }
        button.actions->count[static_cast<uint8_t>(gesture.gesture)] = step_count;
        configured_steps += step_count;
      }
    }

    // Display labels: explicit "labels" win, otherwise derived from steps.
    // The keys mirror the rows they label: the front button's "short" and
    // "long" gestures, and the side button's short press.
    const JsonObject labels = profile["labels"].as<JsonObject>();
    struct LabelFields {
      const char* field;
      char* out;
      const KeyStep* steps;
      uint8_t count;
    };
    const LabelFields label_actions[] = {
        {"short", out.label_short, out.front.steps[static_cast<uint8_t>(Gesture::kShort)],
         out.front.count[static_cast<uint8_t>(Gesture::kShort)]},
        {"long", out.label_long, out.front.steps[static_cast<uint8_t>(Gesture::kLong)],
         out.front.count[static_cast<uint8_t>(Gesture::kLong)]},
        {"side", out.label_side, out.side.steps[static_cast<uint8_t>(Gesture::kShort)],
         out.side.count[static_cast<uint8_t>(Gesture::kShort)]},
    };
    for (const LabelFields& action : label_actions) {
      const char* label =
          labels[action.field].is<const char*>() ? labels[action.field].as<const char*>() : nullptr;
      if (label != nullptr && label[0] != '\0') {
        snprintf(action.out, kMaxLabelLen + 1, "%.11s", label);
      } else {
        derive_label(action.out, kMaxLabelLen + 1, action.steps, action.count);
      }
    }

    ++parsed;
  }

  // A file that configures no action anywhere parsed fine but leaves every
  // key dead - the signature of a pre-schema-1 settings file (its flat
  // "tap"/"hold" fields are now unknown and ignored). Say so instead of
  // failing silently.
  if (configured_steps == 0) {
    snprintf(note, kNoteLen, "no actions configured");
  }

  g_power = power;
  g_beep = beep;
  g_screen = screen;
  g_profile_count = parsed;
  return true;
}

// Read the settings file into g_file_buf (NUL-terminated). false, with the
// reason in note, when the file cannot be used as-is.
bool read_config_file(char* note) {
  File file = LittleFS.open(kConfigPath, "r");
  if (!file) {
    snprintf(note, kNoteLen, "config file unreadable");
    return false;
  }
  const size_t size = file.size();
  if (size > kMaxConfigBytes) {
    file.close();
    snprintf(note, kNoteLen, "config file larger than %u bytes", (unsigned)kMaxConfigBytes);
    return false;
  }
  const size_t len = file.read(reinterpret_cast<uint8_t*>(g_file_buf), size);
  file.close();
  g_file_buf[len] = '\0';
  if (len != size) {
    snprintf(note, kNoteLen, "config file read incomplete");
    return false;
  }
  return true;
}

// Serial evidence for a failed mount: the first bytes of the data
// partition, read before the format-on-fail overwrites them. All 0xFF means
// no image was ever flashed there; a littlefs superblock that still fails to
// mount points at image or driver parameters instead.
void dump_data_partition_head() {
  const esp_partition_t* part =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  if (part == nullptr) {
    Serial.println("[cfg] no data partition in the partition table");
    return;
  }
  uint8_t head[16] = {};
  if (esp_partition_read(part, 0, head, sizeof(head)) != ESP_OK) {
    Serial.println("[cfg] data partition read failed");
    return;
  }
  Serial.printf("[cfg] %s @0x%08x head:", part->label, part->address);
  for (const uint8_t byte : head) {
    Serial.printf(" %02X", byte);
  }
  Serial.println();
}

// Debug aid for the no-settings paths: list the filesystem root with
// used/total byte counts, so the serial log shows exactly what the firmware
// can see (a settings.json line here means the file exists and the failure
// is in reading or parsing it).
void dump_fs_root() {
  File root = LittleFS.open("/");
  if (!root) {
    Serial.println("[cfg] cannot open the filesystem root");
    return;
  }
  Serial.printf("[cfg] fs root (%u/%u bytes used):\n", (unsigned)LittleFS.usedBytes(),
                (unsigned)LittleFS.totalBytes());
  for (File entry = root.openNextFile(); entry; entry = root.openNextFile()) {
    Serial.printf("[cfg]   %s (%u bytes)\n", entry.name(), (unsigned)entry.size());
    entry.close();
  }
  root.close();
}

// The synthetic profile installed when no usable settings file exists: a
// name for the screen row and hint labels, no sequences (every gesture
// disabled).
void install_no_settings_profile() {
  memset(&g_profiles[0], 0, sizeof(g_profiles[0]));
  snprintf(g_profiles[0].name, sizeof(g_profiles[0].name), "no settings");
  snprintf(g_profiles[0].label_short, kMaxLabelLen + 1, "-");
  snprintf(g_profiles[0].label_long, kMaxLabelLen + 1, "-");
  snprintf(g_profiles[0].label_side, kMaxLabelLen + 1, "-");
  g_profile_count = 1;
}

}  // namespace

void init() {
  char note[kNoteLen] = {};
  bool from_file = false;

  // Mount without formatting first, so a blank or unmountable data partition
  // is reported as such instead of silently becoming an empty filesystem
  // ("settings.json missing" then means a valid filesystem really is missing
  // the file). A failed mount is formatted afterwards to keep the mount
  // usable; beyond that nothing is ever written - the flashers own the
  // partition's contents.
  bool fs_mounted = LittleFS.begin(false);
  if (!fs_mounted) {
    dump_data_partition_head();
    fs_mounted = LittleFS.begin(true);
    snprintf(note, kNoteLen, "%s",
             fs_mounted ? "no filesystem on the data partition (formatted)"
                        : "littlefs mount failed");
  }
  if (fs_mounted && LittleFS.exists(kConfigPath)) {
    if (read_config_file(note)) {
      from_file = parse_config(g_file_buf, note);
    }
  } else if (fs_mounted) {
    snprintf(note, kNoteLen, "settings.json missing");
  }

  if (!from_file) {
    // No usable settings: the buttons stay silent until a settings image is
    // flashed. The firmware never writes the filesystem (the flashers own
    // its contents), so the offending file, if any, is left in place.
    // power()/beep()/screen() keep the built-in defaults they were
    // initialized with: a settings-less stick still blanks, sleeps and
    // beeps on its own.
    install_no_settings_profile();
    if (fs_mounted) {
      dump_fs_root();  // debug aid: show what the firmware can actually see
    }
  }

  // The remembered active profile, clamped to the file (a rewritten file
  // with fewer profiles lands on its last one; the stale NVS value itself
  // is only rewritten by the next switch). Not read on the no-settings
  // path - the synthetic profile is always index 0.
  if (from_file) {
    Preferences prefs;
    prefs.begin(kNvsNamespace, true);
    g_active_profile = prefs.getUChar(kNvsProfileKey, 0);
    prefs.end();
    if (g_active_profile >= g_profile_count) {
      g_active_profile = g_profile_count - 1;
    }
  }

  char line[192];
  if (from_file) {
    if (note[0] != '\0') {  // parsed, with a warning (e.g. "no actions configured")
      snprintf(line, sizeof(line), "[cfg] file (%s): %u profile(s), active \"%s\"", note,
               (unsigned)g_profile_count, g_profiles[g_active_profile].name);
    } else {
      snprintf(line, sizeof(line), "[cfg] file: %u profile(s), active \"%s\"",
               (unsigned)g_profile_count, g_profiles[g_active_profile].name);
    }
  } else {
    snprintf(line, sizeof(line), "[cfg] no settings (%s) - all keys disabled", note);
  }
  Serial.println(line);
}

const Profile& profile() {
  return g_profiles[g_active_profile];
}

size_t profile_count() {
  return g_profile_count;
}

size_t select_next_profile() {
  if (g_profile_count <= 1) {
    return g_active_profile;  // nothing to cycle: no write, no wear
  }
  g_active_profile = (g_active_profile + 1) % g_profile_count;
  Preferences prefs;
  prefs.begin(kNvsNamespace, false);
  prefs.putUChar(kNvsProfileKey, static_cast<uint8_t>(g_active_profile));
  prefs.end();
  return g_active_profile;
}

const PowerSettings& power() {
  return g_power;
}

const BeepSettings& beep() {
  return g_beep;
}

const ScreenSettings& screen() {
  return g_screen;
}

}  // namespace settings
