# AGENTS.md

BLE HID clicker firmware for the M5Stick-C. Two keys: the big front button (BtnA) sends `a` with hold-to-repeat, the small side button (BtnB) sends `ESC`. Appears as Bluetooth keyboard "M5Stick-Yes"; LCD shows connection and battery status.

## Commands

```sh
pio run                 # build firmware
pio run -t upload       # flash to attached device (/dev/ttyUSB0)
```

**Never run `pio run -t upload` or any serial monitor yourself.** The owner flashes and monitors the device manually. Build only (`pio run`) to verify changes.

Serial note: `pio device monitor` requires an interactive TTY and fails when piped — another reason to leave monitoring to the owner.

## Environment gotchas

- `pio` is installed as a **uv tool** (`~/.local/share/uv/tools/platformio/bin/python3`). PlatformIO runs bundled tools like esptool with that interpreter, so their Python deps (e.g. `intelhex`) must be installed into the uv tool env. `~/.platformio/penv` exists but is **not** the interpreter in use; installing packages there has no effect.
- Do not unpin `platform`. Unpinned `espressif32` resolves to the 55.x line (Arduino core 3.x), which removes the `m5stick-c` variant and breaks both libraries. The pin `espressif32@^6.12.0` (Arduino core 2.x) is load-bearing.
- The registry build of `t-vk/ESP32 BLE Keyboard` 0.3.2 defines `KEY_ESC` (the GitHub master docs say `KEY_ESC_`, which does not compile here).

## Keyboard layout gotcha

HID keyboards transmit QWERTY-based physical key codes; the host OS applies its own layout on top. Sending HID `'a'` to an AZERTY host types `q`. `HOST_LAYOUT` (a `#define` at the top of `src/main.cpp`) selects `LAYOUT_AZERTY` or `LAYOUT_QWERTY` and translates the big-button character accordingly (`kBigButtonKey` is `'q'` under AZERTY so it lands as `a`). Any future key additions need the same position-vs-glyph translation. Control usages like `KEY_ESC` are layout-independent.

## Power management (deep sleep + wake)

- The SH200Q IMU interrupt pin is **not wired to the ESP32** on the M5Stick-C (confirmed by M5Stack staff on their forum). Instant wake-on-motion is hardware-impossible; it is emulated: after 5 s of stillness (`kIdleSleepMs`) the device deep-sleeps and a timer wakes it every 2 s (`kMotionPollUs`) to compare the accelerometer against the last sample (kept in `RTC_DATA_ATTR` vars). The IMU stays powered in deep sleep because `AXP192::SetSleep()` keeps the DCDC1 rail on. Wake latency is therefore up to 2 s — trade latency vs average current via `kMotionPollUs`.
- On timer wake, `setup()` takes a fast path (`Wire1.begin(21,22)` + `M5.Imu.Init()` only, no `M5.begin()`/LCD/BLE) and goes back to sleep unless moved or a button is held.
- BtnA (GPIO37) wakes instantly via EXT0. BtnB cannot: Arduino core 2.x EXT1 only offers `ALL_LOW`/`ANY_HIGH`, which cannot express "either of two active-low buttons", so BtnB is only caught by the 2 s timer poll. Do not try to combine EXT0 and EXT1 — IDF forbids using both at once.
- Deep sleep resets the chip: every wake is a full reboot; BLE re-advertises and hosts reconnect on their own (1–3 s).

## Configuration decisions

- `board_build.partitions = huge_app.csv`: Bluedroid BLE + M5StickC lib produce ~1.2 MB firmware; huge_app gives a 3 MB app partition (no OTA/FS, not needed here).
- Everything lives in `src/main.cpp` (single file): BLE keyboard object, button handling with `M5.update()`, repeat timing (400 ms delay, 150 ms interval), battery percent approximated from AXP192 voltage (3.3–4.2 V mapped to 0–100 %), and LCD status lines drawn with fixed `setCursor` rows.

## Layout

`include/`, `lib/`, `test/` are empty PlatformIO scaffold (README placeholders only, no tests). Library versions are pinned in `platformio.ini` (`M5StickC@^0.2.5`, `ESP32 BLE Keyboard@^0.3.2`).
