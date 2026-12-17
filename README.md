# M5Stick-Yes

BLE HID clicker firmware for the M5Stick-C Plus 1.1 and the M5Stack StickS3.
The device appears as a Bluetooth keyboard. Two buttons send keystrokes to the
paired host.

Install from the browser: <https://oschwand.github.io/m5stick-yes/>, or
build from source (see Building).

## Motivation

AI coding agents run tools on the host: shell commands, file edits, web
requests. Most agents ask for approval before a tool call runs. The prompt
appears on the host and is answered with a key press.

This device is a physical approval button for those prompts.

- The big button accepts the prompt.
- The side button denies or cancels it.
- The long press jumps to the agent asking for user confirmation in Herdr,
  the herd terminal multiplexer and agent manager.

One press answers a prompt without reaching for the keyboard. The device is
generic: any application whose prompts are decided by one or two keys can be
driven the same way. The exact keys are listed under Key profiles.

## Behavior

- Bluetooth keyboard, name `M5Stick-Yes-XXXX`. `XXXX` is derived from the BLE
  MAC, so each stick has a unique name. Several sticks can be paired to the
  same host at the same time.
- LCD shows the title, firmware version, battery percent, BLE connection
  status and MAC, then the active profile's name in large text with its key
  hints below.
- Battery percent comes from M5Unified's `getBatteryLevel` estimate on both
  boards (over the AXP192 on the C Plus, over the M5PM1 on the StickS3) and
  is reported to the host over BLE.
- Idle power-down is staged, with the timings in `settings.json` (shipped
  default: screen blank after 5 s of stillness - wake is instant, on motion,
  a key press or a connection change; deep sleep after 15 s - moving the
  device wakes it, a wake is a full reboot, BLE re-advertises and bonded
  hosts reconnect within 1 to 3 s, and a button press does not wake a
  sleeping device; full power-off after 60 s - nothing automatic wakes it,
  only the power button or plugging USB).

## Supported hardware

| Device | SoC | IMU | Power management | Flash |
|---|---|---|---|---|
| M5Stick-C Plus 1.1 | ESP32 | MPU6886 | AXP192 | 4 MB |
| M5Stack StickS3 | ESP32-S3-PICO-1-N8R8 | BMI270 | M5PM1 | 8 MB + 8 MB PSRAM |

## Key profiles

The key mapping is data, not firmware: a JSON file named `settings.json` at
the root of the stick's LittleFS data partition holds any number of named
profiles, each mapping the two buttons' three gestures (short press, long
press, double press) to key sequences; the active profile is the one in
use — remembered in NVS and advanced by a triple press on the side button
(see below), otherwise the file's first one.
The file also carries the device-wide settings: the idle power ladder, the
click beep and the screen brightness. The default settings are part of the
flash payload — a LittleFS image built from the repository's
`data/settings.json` — so installing the firmware installs the settings
with it, and the web flasher's Configuration tab rewrites the file on an
installed stick without re-flashing. No profile is embedded in the firmware
(a stick without a valid
settings file keeps working as a Bluetooth keyboard but every key is
disabled: the screen shows "no settings" and the `[cfg]` line on the
serial console names the reason), while the power/beep/screen sections
fall back to built-in values so a settings-less stick still blanks, sleeps
and beeps on its own.

| Input | Fires | Default profile |
|---|---|---|
| Big button, short press (released under 500 ms) | on release | `enter` (claude-herdr) or `q`, which lands as `a` on an AZERTY host (crush-herdr) |
| Big button, long press (held 500 ms or more) | on release | `esc` |
| Big button, double press | on the second release | disabled (empty) |
| Side button, short press | on release | `ctrl+b`, `g`, `b`, `enter` (Herdr: go to the agent asking for user confirmation) |
| Side button, long press | on release | disabled (empty) |
| Side button, double press | on the second release | disabled (empty) |
| Side button, triple press | on the third release | next profile (device action, see below) |

Every action fires when the button is released, never on press, so nothing
is sent while the button is still being held. A run of quick presses is
detected as one gesture: a press starting within 350 ms of the previous
release extends the run, which fires on its last release however long that
press is held (a first press held 500 ms or more fires the long gesture
immediately instead and ends the run). An empty or missing sequence in the
profile disables the gesture. The multi-press window only opens while a
longer gesture could still follow, so single presses stay instant unless
the button has more to detect.

**Switching profiles on the device:** a triple press on the side button
advances to the next profile, wrapping around to the first; the file's
order is the cycle order. Every switch confirms itself: the screen
inverts for a moment and a two-tone chirp plays (the big button's click
is a single tone, so the two are distinguishable by ear; with the beep
muted the flash alone carries it). The binding is firmware, not part of
the settings file: it is active whenever the file holds more than one profile
(so a single-profile stick keeps instant single presses), it works
whether or not Bluetooth is connected, and it cannot be missing from a
profile you switch into. The chosen profile is remembered in the stick's
NVS as one number — it survives reboots, firmware re-flashes and the web
flasher's settings writes (neither web tab touches NVS), and if a
rewritten settings file has fewer profiles the number clamps to its last
one. The screen repaints the profile name and key hints on every switch,
and the `[cfg]` line on the serial console reports it. Note the trade-off:
with two or more profiles the side button's single press is delayed by
the 350 ms window, exactly like any configured double action.

### File format

```json
{
  "schema": 1,
  "power": {
    "screenoff": 5,
    "deepsleep": 15,
    "poweroff": 60
  },
  "beep": {
    "enabled": true,
    "freq": 3200,
    "duration": 60,
    "volume": 128
  },
  "screen": {
    "brightness": 16
  },
  "profiles": [
    {
      "name": "crush-herdr",
      "labels": { "short": "Accept", "long": "Deny", "side": "Next" },
      "front": {
        "short": [ { "key": "q" } ],
        "long": [ { "key": "esc" } ],
        "double": []
      },
      "side": {
        "short": [
          { "mods": [ "ctrl" ], "key": "b" },
          { "key": "g" },
          { "key": "b" },
          { "key": "enter" }
        ],
        "long": [],
        "double": []
      }
    }
  ]
}
```

- `schema`: optional; must be `1` if present.
- `power`: the idle ladder, in seconds of stillness. `screenoff` blanks
  the screen (the device stays awake and connected), `deepsleep` enters
  motion-wakeable deep sleep, `poweroff` powers the stick off fully (only
  the power button or plugging USB revive it). `0` disables a stage;
  missing fields keep the built-in defaults (10 s / 60 s / off).
- `beep`: the click feedback - `enabled` (boolean), `freq` in
  Hz, `duration` in ms, `volume` 0-255. Defaults: on, 3200 Hz, 60 ms, 128.
- `screen`: `brightness`, 0-100. Default 16 on the C Plus (12 on the
  StickS3 when the field is absent).
- `profiles`: the active profile is the one the buttons run — the stick
  remembers the chosen index in NVS (a triple press on the side button
  advances it; a fresh flash starts at the first). Up to 16 profiles, 16
  steps per action and 4096 bytes per file. A profile's `name` appears on
  the screen's size-2 headline, which fits 11 characters (longer names
  truncate there).
- `front` and `side`: the big and the side button, each with `short`,
  `long` and `double` gesture sequences. Each step has a `key` and
  optional `mods`. A missing or empty sequence disables the gesture.
- A `key` is either a single character (`"q"`; uppercase auto-shifts) or a
  name: `enter`, `esc`, `backspace`, `tab`, `space`, `capslock`, `delete`,
  `insert`, `printscreen`, `home`, `end`, `pgup`, `pgdn`, `up`, `down`,
  `left`, `right`, `f1` to `f24`.
- Mods: `ctrl`, `shift`, `alt`, `gui`, `altgr`, `rctrl`, `rshift`, `rgui`.
- `labels`: optional strings for the screen rows (up to 11 characters).
  The keys mirror the gestures they label - `short`, `long` and `side`,
  for the big-button short, big-button long and side-button short rows.
  They default to the transmitted key (`Ctrl+B`) or `macro` for sequences.
- Strict validation: an unknown key or modifier name, a step without a
  `key`, or a mistyped or out-of-range device setting rejects the whole
  file. The stick then runs with no settings (all keys disabled, device
  settings at their built-in defaults), the `[cfg]` line on the serial
  console names the exact problem, and the offending file is left in place
  for its author to fix. A file that parses but configures no action
  anywhere (a pre-schema-1 file's flat `tap`/`hold` fields are now ignored)
  is reported as `no actions configured` on the same line.

### Host layout

The firmware does no layout translation. HID keyboards transmit QWERTY
physical key codes and the host applies its own layout on top, so a profile
names the physical key for the glyph it wants: `"q"` lands as `a` on an
AZERTY host and `a` on a QWERTY host. The choice belongs to whoever writes
the file. The shipped crush-herdr profile targets AZERTY hosts;
for QWERTY hosts change its `front.short` key to `"a"`. Control keys (`esc`,
`enter`, the modifiers) are layout independent.

### Changing the profiles

The easiest path is the flasher page's **Configuration** tab: load a
`settings.json` (or start from the shipped default, which the page seeds
into its editor), edit it in the browser, and write it back. The page
builds the LittleFS image client-side and flashes exactly the data
partition over Web Serial — the firmware, the Bluetooth pairing and the
stick's remembered profile are untouched, and the stick's actual chip is
checked before anything is written. The editor pre-validates the file
(JSON syntax, schema, profile count, the 4096-byte limit); the firmware
re-validates it on boot and reports its verdict on the `[cfg]` serial
line. Switching between the profiles already on the stick needs no write
at all: a triple press on the side button cycles them.

The shipped default is the repository's `data/settings.json`: the web
flasher carries its LittleFS image alongside the firmware, and the CLI
equivalent is `uploadfs`. Custom profiles are the same file with different
content — edit `data/settings.json`, write it to the stick, then restore
the repo default:

```sh
pio run -e m5stick-c -t uploadfs        # write the settings to a C Plus
pio run -e m5stack-sticks3 -t uploadfs  # write the settings to a StickS3
git checkout data/settings.json         # keep the repo copy at the default
```

Both `uploadfs` and a browser re-flash from the [web
flasher](https://oschwand.github.io/m5stick-yes/) rewrite the whole data
partition, so either one resets the stick to whatever `data/settings.json`
holds — flashing the firmware alone leaves the settings in place, and the
flasher's Configuration tab writes the settings without touching the
firmware. The BLE bonds survive either way: the NVS partition is never
written. To pack and flash a settings image from outside the repository,
`mklittlefs` from the PlatformIO tool directory packs any directory and
`esptool.py write_flash` writes it at the data-partition offset (C Plus
0x310000 / 896 KB, StickS3 0x670000 / 1.5 MB).

## Building

Requires PlatformIO. `pio run` builds both environments.

```sh
pio run                                # build both targets
pio run -e m5stick-c -t upload         # flash a C Plus (CP210x, /dev/ttyUSB0)
pio run -e m5stack-sticks3 -t upload   # flash a StickS3 (USB-CDC, /dev/ttyACM0)
pio run -e m5stick-c -t uploadfs       # write the settings image (same for StickS3)
```

Flash the firmware and the settings as **separate commands**. When `uploadfs`
appears among the targets of a single `pio run`, the espressif32 build swaps
the whole upload step into filesystem mode, so a combined
`pio run -t upload -t uploadfs` writes the settings image twice and never
updates the firmware.

## Pairing

Pair the stick from the host's Bluetooth settings. It appears as
`M5Stick-Yes-XXXX`. After re-flashing firmware that changed the BLE name or
pairing mode, remove the old entry on the host and pair again.

## AI disclaimer

The firmware and documentation in this repository were entirely produced
with the assistance of AI coding agents, with manual engineering and
planning.

## License

MIT. See [LICENSE](LICENSE).
