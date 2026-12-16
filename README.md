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
- LCD shows the title, battery percent, BLE connection status, the active
  profile's name, and its key hints.
- Battery percent comes from the board's power-management stack (M5Unified's
  `getBatteryLevel` on the StickS3; a voltage-based estimate on the C Plus)
  and is reported to the host over BLE.
- After 15 s without motion or button presses, the device enters deep sleep.
  Moving the device wakes it. A wake is a full reboot; BLE re-advertises and
  bonded hosts reconnect within 1 to 3 s. A button press does not wake a
  sleeping device.

## Supported hardware

| Device | SoC | IMU | Power management | Flash |
|---|---|---|---|---|
| M5Stick-C Plus 1.1 | ESP32 | MPU6886 | AXP192 | 4 MB |
| M5Stack StickS3 | ESP32-S3-PICO-1-N8R8 | BMI270 | M5PM1 | 8 MB + 8 MB PSRAM |

## Key profiles

The key mapping is data, not firmware: a JSON file named `settings.json` at
the root of the stick's LittleFS data partition holds any number of named
profiles. Each
profile maps the three gestures to key sequences, and the file's `active`
field picks the one in use. The default settings are part of the flash
payload — a LittleFS image built from the repository's `data/settings.json`
— so installing the firmware installs the settings with it, and no default
exists inside the firmware. A stick without a valid settings file keeps
working as a Bluetooth keyboard but every key is disabled: the screen
shows "no settings" and the `[cfg]` line on the serial console names the
reason.

| Input | Fires | Default profile |
|---|---|---|
| Big button, tap (released under 500 ms) | on release | `q` (lands as `a` on an AZERTY host) |
| Big button, hold 500 ms or more, release | on release | `esc` |
| Side button, release | on release | `ctrl+b`, `g`, `b`, `enter` (Herdr: go to the agent asking for user confirmation) |

Every action fires when the button is released, never on press, so nothing
is sent while the button is still being held. An empty sequence in the
profile disables that gesture.

### File format

```json
{
  "schema": 1,
  "active": "crush-herdr",
  "profiles": [
    {
      "name": "crush-herdr",
      "labels": { "tap": "a", "hold": "ESC", "side": "macro" },
      "tap": [ { "key": "q" } ],
      "hold": [ { "key": "esc" } ],
      "side": [
        { "mods": [ "ctrl" ], "key": "b" },
        { "key": "g" },
        { "key": "b" },
        { "key": "enter" }
      ]
    }
  ]
}
```

- `schema`: optional; must be `1` if present.
- `active`: the profile to run, by name or 0-based index; defaults to the
  first profile. Up to 16 profiles, 16 steps per action and 4096 bytes per
  file.
- `tap`, `hold`, `side`: the three gestures. Each step has a `key` and
  optional `mods`. A missing or empty sequence disables the gesture.
- A `key` is either a single character (`"q"`; uppercase auto-shifts) or a
  name: `enter`, `esc`, `backspace`, `tab`, `space`, `capslock`, `delete`,
  `insert`, `printscreen`, `home`, `end`, `pgup`, `pgdn`, `up`, `down`,
  `left`, `right`, `f1` to `f24`.
- Mods: `ctrl`, `shift`, `alt`, `gui`, `altgr`, `rctrl`, `rshift`, `rgui`.
- `labels`: optional strings for the screen rows (up to 11 characters);
  they default to the transmitted key (`Ctrl+B`) or `macro` for sequences.
- Strict validation: an unknown key or modifier name, or a step without a
  `key`, rejects the whole file. The stick then runs with no settings (all
  keys disabled), the `[cfg]` line on the serial console names the exact
  problem, and the offending file is left in place for its author to fix.

### Host layout

The firmware does no layout translation. HID keyboards transmit QWERTY
physical key codes and the host applies its own layout on top, so a profile
names the physical key for the glyph it wants: `"q"` lands as `a` on an
AZERTY host and `a` on a QWERTY host. The choice belongs to whoever writes
the file. The shipped default (`data/settings.json`) targets AZERTY hosts;
for QWERTY hosts change its `"tap"` key to `"a"`. Control keys (`esc`,
`enter`, the modifiers) are layout independent.

### Changing the profiles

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
holds — flashing the firmware alone leaves the settings in place. The BLE
bonds survive either way: the NVS partition is never written. To pack and
flash a settings image from outside the repository, `mklittlefs` from the
PlatformIO tool directory packs any directory and `esptool.py write_flash`
writes it at the data-partition offset (C Plus 0x310000 / 896 KB, StickS3
0x670000 / 1.5 MB).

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
