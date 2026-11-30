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
driven the same way. The exact keys are listed under Keyboard layout.

## Behavior

- Bluetooth keyboard, name `M5Stick-Yes-XXXX`. `XXXX` is derived from the BLE
  MAC, so each stick has a unique name. Several sticks can be paired to the
  same host at the same time.
- LCD shows the title, battery percent, BLE connection status, and the key
  hints.
- Battery percent is derived from the battery voltage (3.3 V to 4.2 V mapped
  to 0 % to 100 %) and reported to the host over BLE.
- After 15 s without motion or button presses, the device enters deep sleep.
  Moving the device wakes it. A wake is a full reboot; BLE re-advertises and
  bonded hosts reconnect within 1 to 3 s. A button press does not wake a
  sleeping device.

## Supported hardware

| Device | SoC | IMU | Power management | Flash |
|---|---|---|---|---|
| M5Stick-C Plus 1.1 | ESP32 | MPU6886 | AXP192 | 4 MB |
| M5Stack StickS3 | ESP32-S3-PICO-1-N8R8 | BMI270 | M5PM1 | 8 MB + 8 MB PSRAM |

## Keyboard layout

All key details, in one place. The mapping is currently fixed and built for
Crush running under Herdr; more configuration options are planned.

| Input | Keys sent | Action |
|---|---|---|
| Big button, tap (released under 500 ms) | `a` on a QWERTY host | Accept the agent's prompt |
| Big button, hold 500 ms or more, release | `Ctrl+B`, `g`, `b`, `Enter` | Herdr: go to the agent asking for user confirmation |
| Side button, release | `Escape` | Deny or cancel the prompt |

Every action fires when the button is released, never on press, so nothing
is sent while the button is still being held.

HID keyboards transmit QWERTY physical key codes; the host applies its own
layout on top. The firmware translates the big-button key accordingly:

- QWERTY hosts: the big button sends `a`.
- AZERTY hosts: the big button sends the physical key that lands as `a`.

`Escape`, `Enter` and the Ctrl modifier are layout independent. The shipped
build targets AZERTY hosts; rebuild with the QWERTY setting for QWERTY hosts.

## Building

Requires PlatformIO. `pio run` builds both environments.

```sh
pio run                                # build both targets
pio run -e m5stick-c -t upload         # flash a C Plus (CP210x, /dev/ttyUSB0)
pio run -e m5stack-sticks3 -t upload   # flash a StickS3 (USB-CDC, /dev/ttyACM0)
```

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
