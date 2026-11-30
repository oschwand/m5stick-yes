# M5Stick-Yes

BLE HID clicker firmware for the M5Stick-C Plus 1.1 and the M5Stack StickS3.
The device appears as a Bluetooth keyboard. Two buttons send keystrokes to the
paired host. The web flasher in `web/` installs the firmware from a browser.

## Motivation

AI coding agents run tools on the host: shell commands, file edits, web
requests. Most agents ask for approval before a tool call runs. The prompt
appears on the host and is answered with a key press.

This device is a physical approval button for those prompts.

- The big button sends the accept key (`kBigButtonKey` in `src/main.cpp`,
  `a` on a QWERTY host).
- The side button sends `Escape`, which denies or cancels the prompt.
- The long press sends a macro for a second action on the host.

One press answers a prompt without reaching for the keyboard. The device is
generic: any application whose prompts are decided by one or two keys can be
driven the same way.

## Behavior

- Bluetooth keyboard, name `M5Stick-Yes-XXXX`. `XXXX` is derived from the BLE
  MAC, so each stick has a unique name. Several sticks can be paired to the
  same host at the same time.
- Big front button (BtnA), tap: sends the big-button key. Hold 500 ms or more,
  then release: sends a `Ctrl+B`, `g`, `b`, `Enter` macro (tmux copy-mode
  commands). Both fire on release.
- Small side button (BtnB): sends `Escape`.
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

HID keyboards transmit QWERTY physical key codes; the host applies its own
layout. `HOST_LAYOUT` at the top of `src/main.cpp` selects the layout:

- `LAYOUT_QWERTY`: the big button sends the `a` key code.
- `LAYOUT_AZERTY`: the big button sends the `q` key code, which lands as `a`
  on AZERTY hosts.

`Escape`, `Enter` and the Ctrl modifier are layout independent. Re-flash after
changing the define.

## Building

Requires PlatformIO. `pio run` builds both environments.

```sh
pio run                                # build both targets
pio run -e m5stick-c -t upload         # flash a C Plus (CP210x, /dev/ttyUSB0)
pio run -e m5stack-sticks3 -t upload   # flash a StickS3 (USB-CDC, /dev/ttyACM0)
./sync-firmware.sh                     # rebuild + refresh the web flasher images
```

Library versions are pinned in `platformio.ini`.

## Web flasher

`web/` contains a page built on ESP Web Tools. It asks for the device model,
then writes a merged flash image over Web Serial. The connected chip is
checked against the selected model before anything is written.

- Works in Chrome, Edge, Opera, and Firefox 129 or later, on desktop.
- The page must be served over HTTPS or from localhost.

```sh
python3 -m http.server -d web 8000
```

Then open <http://localhost:8000/>. GitHub Pages or any HTTPS static host
also works.

## Pairing

Pair the stick from the host's Bluetooth settings. It appears as
`M5Stick-Yes-XXXX`. After re-flashing firmware that changed the BLE name or
pairing mode, remove the old entry on the host and pair again.

## Repository layout

- `src/main.cpp`: the whole firmware, one file per concern, with
  `BOARD_M5STICK_S3` branches for the model differences.
- `platformio.ini`: build environments and pinned libraries.
- `web/`: flasher page, manifests, merged firmware images, sync script.
- `AGENTS.md`: development notes and environment gotchas.

## License

MIT. See [LICENSE](LICENSE).
