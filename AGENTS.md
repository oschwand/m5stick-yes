# AGENTS.md

BLE HID clicker firmware for the **M5Stick-C Plus 1.1** (135×240 LCD, MPU6886 IMU). Two keys: the big front button (BtnA) sends `a` with hold-to-repeat, the small side button (BtnB) sends `ESC`. Appears as Bluetooth keyboard "M5Stick-Yes"; LCD shows connection and battery status.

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
- There is no `m5stick-cplus` board definition in espressif32 6.x: `board = m5stick-c` is correct for the Plus too (same ESP32-PICO, 4 MB flash).
- The screen uses the driver bundled inside the M5StickCPlus library (no external TFT_eSPI dependency) and defaults to portrait 135×240; the firmware intentionally calls no `setRotation`.
- The registry build of `t-vk/ESP32 BLE Keyboard` 0.3.2 defines `KEY_ESC` (the GitHub master docs say `KEY_ESC_`, which does not compile here).

## Keyboard layout gotcha

HID keyboards transmit QWERTY-based physical key codes; the host OS applies its own layout on top. Sending HID `'a'` to an AZERTY host types `q`. `HOST_LAYOUT` (a `#define` at the top of `src/main.cpp`) selects `LAYOUT_AZERTY` or `LAYOUT_QWERTY` and translates the big-button character accordingly (`kBigButtonKey` is `'q'` under AZERTY so it lands as `a`). Any future key additions need the same position-vs-glyph translation. Control usages like `KEY_ESC` are layout-independent.

## Power management (deep sleep + wake)

- Unlike the plain M5Stick-C (whose SH200Q INT is **not** wired), the Plus wires the MPU6886 INT line to **GPIO35**. After 5 s of stillness (`kIdleSleepMs`) the device deep-sleeps with the MPU6886 in hardware wake-on-motion mode (`M5.Imu.enableWakeOnMotion(MPU6886::AFS_16G, kWomThresholdLsb)`); the active-low INT on GPIO35 wakes the ESP32 instantly via EXT0. `AXP192::SetSleep()` cuts the LCD/backlight/mic but keeps DCDC1, so the IMU keeps running.
- A 30 s timer (`kSleepWatchdogUs`) remains as a watchdog: on timer wake, `setup()` takes a fast path (`Wire1.begin` + IMU only, no LCD/BLE) and re-sleeps unless a button is held or the accelerometer moved. This exists because a button press that does not jiggle the device (e.g. it lies on a desk) would never trip WOM.
- **Scale gotcha**: awake mode the MPU runs at ±8g (`Init()` default, 4096 counts/g) but WOM mode reconfigures it to ±16g (2048 counts/g). Never compare an awake-mode baseline with a WOM-mode sample — that is why baselines are split: RAM vars (`n_last_*`) for awake polling, `RTC_DATA_ATTR` vars (`s_last_*`) for the sleep fast path.
- BtnA/BtnB (GPIO37/39, active low) have no EXT wake of their own: EXT0 is single-pin (used by the IMU INT) and core 2.x EXT1 (`ALL_LOW`/`ANY_HIGH`) cannot express "either of two active-low buttons". Buttons wake via WOM jiggle or the 30 s watchdog.
- Deep sleep resets the chip: every wake is a full reboot; BLE re-advertises and hosts reconnect on their own (1–3 s). `rtc_gpio_deinit(GPIO_NUM_35)` at the top of `setup()` releases the RTC routing after a wake.

## Configuration decisions

- `board_build.partitions = huge_app.csv`: Bluedroid BLE + M5StickC lib produce ~1.2 MB firmware; huge_app gives a 3 MB app partition (no OTA/FS, not needed here).
- Everything lives in `src/main.cpp` (single file): BLE keyboard object, button handling with `M5.update()`, repeat timing (400 ms delay, 150 ms interval), battery percent approximated from AXP192 voltage (3.3–4.2 V mapped to 0–100 %), and LCD status lines drawn with fixed `setCursor` rows.

## Layout

`include/`, `lib/`, `test/` are empty PlatformIO scaffold (README placeholders only, no tests). Library versions are pinned in `platformio.ini` (`M5StickCPlus@^0.1.1`, `ESP32 BLE Keyboard@^0.3.2`).
