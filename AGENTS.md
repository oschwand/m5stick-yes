# AGENTS.md

BLE HID clicker firmware with **two targets**: the **M5Stick-C Plus 1.1** (ESP32, 135×240 LCD, MPU6886 IMU) and the **M5Stack StickS3** (ESP32-S3, same 135×240 LCD, BMI270 IMU, M5PM1 power companion). Two keys, both firing on key **release** (never on press): the big front button (BtnA) sends `a` (accept) when tapped and `ESC` (deny) when held ≥ `kLongPressMs` (500 ms); the small side button (BtnB) sends the `Ctrl+B` `g` `b` `Enter` macro that makes Herdr jump to the agent asking for confirmation. Appears as Bluetooth keyboard "M5Stick-Yes"; the LCD shows the title over a git-describe firmware version (stamped at build time by `tools/stamp_version.py` into the generated, gitignored `src/firmware_version.h`), a color-coded battery gauge with the percentage, a Bluetooth glyph plus Connected/Waiting row, and the BLE MAC on one centered size-1 line. One `src/main.cpp` with `#if defined(BOARD_M5STICK_S3)` branches; the shared logic (BLE, buttons, macro, UI rows) is identical on both.

## Commands

```sh
pio run                                # build both targets (env m5stick-c + m5stack-sticks3)
pio run -e m5stick-c -t upload         # flash a C Plus    (/dev/ttyUSB0, CP210x)
pio run -e m5stack-sticks3 -t upload   # flash a StickS3   (/dev/ttyACM0, native USB-CDC)
./sync-firmware.sh                     # build both + refresh the web flasher images and manifests
```

**Never run `pio run -t upload` or any serial monitor yourself.** The owner flashes and monitors the device manually. Build only (`pio run`) to verify changes.

Serial note: `pio device monitor` requires an interactive TTY and fails when piped — another reason to leave monitoring to the owner.

Diagnostics over serial (`monitor_speed = 115200`): `setup()` prints `[boot] <board> | bat X.XX V | imu ok|fail` right after `M5.begin`, then `[boot] M5Stick-Yes-XXXX advertising` once the BLE stack is up, and `entering deep sleep` when the idle timer fires. A stick whose screen repeatedly flashes (UI appears then dies, ~1 s cycle) is a crash-reboot loop, not a hardware fault: read the Guru Meditation backtrace with `xtensa-esp32-elf-addr2line -f -C -e .pio/build/m5stick-c/firmware.elf <PC> <backtrace addrs>` (toolchain in `~/.platformio/packages/toolchain-xtensa-esp32/bin/`). The `ledc: freq_hz=0 ... ledc setup failed` error pair at boot comes from the M5StickCPlus `Speaker.cpp` init and is harmless.

## Web flasher (ESP Web Tools)

`web/` is a browser-based flasher: `index.html` with an `<esp-web-install-button>` (ESP Web Tools loaded from the unpkg CDN). **The page asks the user to pick the device model first** (C Plus 1.1 vs StickS3); the choice sets the button's `manifest` attribute (attribute + property, whichever the component build reads) to `manifest-m5stick-c-plus.json` or `manifest-sticks3.json`, remembers it in `localStorage`, and updates the serial-port hint. Picking the wrong model is safe: each manifest carries one `chipFamily` (`ESP32` vs `ESP32-S3`) and ESP Web Tools checks the actual chip of the connected device before writing.

Run `./sync-firmware.sh` (repo root; `web/` holds only the flasher's build artifacts) after any firmware change: it builds both envs, stages the four per-part images per model under `web/m5stick-c-plus/` and `web/sticks3/`, writes one manifest part per flash region, and stamps `git describe` into both manifests' `version`. The manifests differ:

- **C Plus** (`ESP32`): bootloader@0x1000 + partitions@0x8000 + boot_app0@0xe000 + firmware@0x10000. The Arduino build already bakes DIO/40 MHz/4 MB into the bootloader's image header, and ESP Web Tools writes parts as-is (it cannot patch headers the way CLI esptool does on upload), so the script verifies that header and fails loudly if it ever drifts.
- **StickS3** (`ESP32-S3`): same layout except **bootloader at 0x0**; flash params are kept from the built image (exactly what CLI esptool writes).

Both partition tables contain `otadata`, hence the `boot_app0.bin` filler at 0xe000 (taken from the Arduino core's `tools/partitions/`).

Serving needs a secure context for Web Serial: `python3 -m http.server -d web` from localhost for testing, or any HTTPS static host (GitHub Pages qualifies). The manifests set `improv: false` (this firmware has no WiFi/Improv) and `new_install_prompt_erase: true` (erasing is recommended for initial installs). The `web/<model>/` images are build artifact copies — they go stale until the sync script runs.

**Per-part manifests exist so a web flash preserves NVS.** Each part is written at its own offset, so the gaps between the parts are never touched — most importantly `nvs` (`0x9000–0xE000`) on both partition tables, where the BLE bond keys live. A web re-flash of a paired stick therefore keeps the bond; only the erase toggle wipes NVS. (The earlier single merged image written at offset 0 padded that whole region with `0xFF` and silently destroyed the bonds on every browser flash, which made hosts reconnect-loop on stale keys; that layout was dropped.)

## Release flow: tags build the flasher on GitHub Pages

`.github/workflows/release-pages.yml` runs on `v*` tag pushes: it installs PlatformIO via pip, builds both targets, stages the per-part web artifacts (manifest `version` stamped with the tag, e.g. a clean `v1.0.1`), and deploys `web/` to GitHub Pages through the official Pages actions. The repo's Pages source must be set to **GitHub Actions** once (Settings → Pages → Source). CI has no uv tool, so `sync-firmware.sh` falls back to the runner's `python3` when the uv-tool interpreter is absent. The committed `web/` artifacts remain the local/dev flow; the Pages site is the published flasher, so re-run `./sync-firmware.sh` locally and commit after firmware changes to keep both in sync. The page shows the deployed version: the `__FIRMWARE_VERSION__` token in `web/index.html` is replaced with the tag name by the release workflow (serving the page locally shows the raw token).

One more one-time setting, learned from the first failed tag deployment: the deploy job runs in the `github-pages` environment, whose deployment policy only had the `main` branch rule, so a tag-triggered run was rejected (the workflow itself is fine). In **Settings → Environments → github-pages**, add a **tag deployment policy matching `v*`** and keep the existing `main` rule, then re-run the failed deployment — no repository files change.

## Environment gotchas

- `pio` is installed as a **uv tool** (`~/.local/share/uv/tools/platformio/bin/python3`). PlatformIO runs bundled tools like esptool with that interpreter, so their Python deps (e.g. `intelhex`) must be installed into the uv tool env. `~/.platformio/penv` exists but is **not** the interpreter in use; installing packages there has no effect.
- Do not unpin `platform`. Unpinned `espressif32` resolves to the 55.x line (Arduino core 3.x), which removes the `m5stick-c` variant and breaks both libraries. The pin `espressif32@^6.12.0` (Arduino core 2.x) is load-bearing.
- There is no `m5stick-cplus` board definition in espressif32 6.x: `board = m5stick-c` is correct for the Plus too (same ESP32-PICO, 4 MB flash).
- The screen uses the driver bundled inside the M5StickCPlus library (no external TFT_eSPI dependency) and defaults to portrait 135×240; the firmware intentionally calls no `setRotation`.
- The registry build of `t-vk/ESP32 BLE Keyboard` 0.3.2 defines `KEY_ESC` (the GitHub master docs say `KEY_ESC_`, which does not compile here). It compiles for ESP32-S3 too.
- **StickS3 libs must come from GitHub, not the registry**: board support (`board_M5StickS3`, PM1, BMI270 axis remap) lives in the new M5Unified **0.3.x line** (M5's docs require ≥ 0.2.12), which is not what the registry name resolves to. `platformio.ini` pins the GitHub URLs. M5GFX must be an explicit `lib_dep` — LDF does not discover it through M5Unified's include chain.
- StickS3 env uses `board = esp32-s3-devkitc-1` (M5's own recommended setup; there is no sticks3 board def in espressif32 6.x), `default_8MB.csv` partitions and `qio_opi` memory type (flash QIO, 8 MB octal PSRAM).
- **StickS3 BLE pairing mode**: the t-vK library requests Secure-Connections+MITM bonding (`ESP_LE_AUTH_REQ_SC_MITM_BOND`, BleKeyboard.cpp line 130). Windows 11 negotiates that badly against the ESP32-S3 and flaps the connection in a fast connect/disconnect loop (library issues #330/#304) — the same request pairs fine on the C Plus's classic ESP32. `setup()` therefore overrides the GAP auth mode to `ESP_LE_AUTH_BOND` (Just Works bonding + encryption) **after** `ble_keyboard.begin()`; `BLESecurity::setAuthenticationMode` sets a global parameter, so the late call wins. Changing the mode requires forgetting + re-pairing the device on the host. If BLE keeps dropping on the S3 despite this, check the hardware-radio reports (some early StickS3 units have a weak radio: community topic 8409).

## Keyboard layout gotcha

HID keyboards transmit QWERTY-based physical key codes; the host OS applies its own layout on top. Sending HID `'a'` to an AZERTY host types `q`. `HOST_LAYOUT` (a `#define` at the top of `src/main.cpp`) selects `LAYOUT_AZERTY` or `LAYOUT_QWERTY` and translates the big-button character accordingly (`kBigButtonKey` is `'q'` under AZERTY so it lands as `a`). Any future key additions need the same position-vs-glyph translation (the macro's `g`/`b` sit on identical physical keys in both layouts, so they needed none). Control usages like `KEY_ESC`, `KEY_RETURN` and the Ctrl modifier are layout-independent.

## BLE gotcha: HID report pacing

The t-vK library's Bluedroid path sends each report as `setValue`+`notify` with no inter-report delay (its `setDelay` only runs in the NimBLE build), so a tight burst — the macro's ten press/release reports, or even `write()`'s back-to-back down+up — can overwrite the characteristic before the controller has transmitted the previous notification. A dropped release leaves a modifier stuck **host-wide**: the stick's own keys then arrive as invisible Ctrl-combos ("nothing happens") and the host's main keyboard types garbage. All key output therefore goes through `tap_key()` with `kReportGapMs` (10 ms) between reports, the macro paces every step, and `releaseAll()` is sent on each connection to clear host-side key state.

## Fleet gotcha: unique BLE names per stick

All sticks ship with identical firmware and therefore an identical BLE identity: same name, GATT profile, HID report map and PnP VID/PID — only the factory MAC differs. The link layer is per-address and fine, but **hosts conflate identically named HID devices**: with several clickers paired to one host, typically only one stays usable and a same-named device may not even appear in a pairing scan (documented across ZMK, Home Assistant and Android reports on duplicate keyboard names). `setup()` therefore builds the BLE name from the BT MAC (`M5Stick-Yes-XXXX`, last two MAC bytes) and constructs the `BleKeyboard` object there (global pointer, not object). Changing a device's name requires forgetting + re-pairing it on the host.

## Power management (screen blank + deep sleep)

Idle power-down is **staged**: after `SCREEN_OFF_MS` (10 s) of stillness the screen blanks while the device stays awake and BLE-connected (wake is instant — motion, a key press or a connection change calls `wake_screen()`), and after `IDLE_SLEEP_MS` (60 s) of stillness it falls into deep sleep. The C Plus blank is backlight-only (`M5.Axp.SetLDO2(false)`: LDO2 is the backlight, LDO3 the panel, so the panel content survives and the restore repaints just the dynamic rows); the StickS3 uses `M5.Lcd.sleep()` (PWM backlight to 0 + ST7789 SLPIN) and `wake_screen()` repaints the whole UI there after the mandatory 120 ms post-SLPOUT wait. LCD row updates are skipped while blanked (`push_battery_level()` still pushes the level over BLE).

**M5Stick-C Plus:**

- Unlike the plain M5Stick-C (whose SH200Q INT is **not** wired), the Plus wires the MPU6886 INT line to **GPIO35**. After `IDLE_SLEEP_MS` of stillness the device deep-sleeps with the MPU6886 in hardware wake-on-motion mode (`M5.Imu.enableWakeOnMotion(MPU6886::AFS_16G, kWomThresholdLsb)`); the active-low INT on GPIO35 wakes the ESP32 instantly via EXT0. `AXP192::SetSleep()` cuts the LCD/backlight/mic but keeps DCDC1, so the IMU keeps running. The only wake source is the IMU interrupt — there is no timer poll.
- **Scale gotcha**: awake mode the MPU runs at ±8g (`Init()` default, 4096 counts/g) but WOM mode reconfigures it to ±16g (2048 counts/g). Never compare an awake-mode baseline with a WOM-mode sample.
- BtnA/BtnB (GPIO37/39, active low) have no wake source of their own: EXT0 is single-pin (used by the IMU INT) and core 2.x EXT1 (`ALL_LOW`/`ANY_HIGH`) cannot express "either of two active-low buttons". A button press only wakes the device if it jiggles it enough to trip WOM; a press on a perfectly still device is lost.
- Deep sleep resets the chip: every wake is a full reboot; BLE re-advertises and hosts reconnect on their own (1–3 s). `rtc_gpio_deinit(GPIO_NUM_35)` at the top of `setup()` releases the RTC routing after a wake.

**StickS3** (very different hardware underneath, same user behavior):

- **PMU sleep is enabled**: the StickS3 reaches stage 2 like the C Plus. The reboot loop that once kept a `kPmuSleepEnabled` kill-switch at `false` was never the PM1/BMI270 wake path — it was the generic wake-boot crash (the BLE keyboard used before construction, the same bug that crashed the C Plus on every wake), fixed since; the flag was removed. `enter_deep_sleep()` checks the `pm1.shutdown()` return too, so a rejected request retries at the next idle expiry instead of stranding the firmware in the dark.
- No AXP192, no MPU6886, and the BMI270 INT1 is **not wired to the ESP32** — it feeds the **M5PM1** PMU pin PYG4. So sleep is not ESP deep sleep: the firmware arms the BMI270 any-motion interrupt (SparkFun driver, active low on INT1) plus the PMU wake edge (`gpioSetWakeEnable/GPIO_NUM_4/WAKE_FALLING`), then calls the documented M5 recipe `setLdoEnable(true)` + `ldoSetPowerHold(true)` + `setLedEnLevel(true)` + `pm1.shutdown()`. The PMU cuts everything except the IMU rail (L1 power hold); motion wakes the PMU, which re-runs the power-on sequence and cold-boots the ESP32-S3.
- If the PMU or BMI270 wake config fails, `enter_deep_sleep()` refuses to sleep (retry on next idle expiry) rather than powering off without a wake source — the power button is the only manual recovery.
- Awake motion polling uses `M5.Imu` (M5Unified reads the BMI270 in **g floats**; threshold `kMotionThresholdG` = 0.075 g ≈ the C Plus' 300 raw counts at 4096 counts/g). The SparkFun `BMI270` object exists only to arm the wake interrupt right before sleep; it re-inits the sensor at that point, which is harmless since power is cut immediately after.
- Same wake limitation as the C Plus: buttons cannot wake a powered-off StickS3; only motion (or the power button) can. Every wake is a full reboot; BLE re-advertises.
- Battery voltage comes from `M5.Power.getBatteryVoltage()` in **mV** (M5Unified Power_Class over the PM1), not `M5.Axp.GetBatVoltage()` in volts; the 3.3–4.2 V mapping is shared.

## Configuration decisions

- C Plus: `board_build.partitions = huge_app.csv`: Bluedroid BLE + M5StickC lib produce ~1.2 MB firmware; huge_app gives a 3 MB app partition (no OTA/FS, not needed here). StickS3: `default_8MB.csv` (M5's recommended 8 MB layout, ~1.2 MB firmware in a 3.19 MB app slot).
- Everything lives in `src/main.cpp` (single file): BLE keyboard object, button handling with `M5.update()` (tap-vs-hold decided by hold duration at release, 500 ms threshold), the long-press `ESC` and side-button macro (Ctrl+B, `g`, `b`, Enter via `press`/`release`/`write`), battery percent approximated from battery voltage (3.3–4.2 V mapped to 0–100 %; AXP192 volts on the C Plus, PM1 millivolts on the StickS3), and LCD status lines drawn with fixed `setCursor` rows. Display colors use local RGB565 constants (`kColorBlack/White`) because the two display stacks name their constants differently.
- The C Plus boots dark in two steps: cut the backlight first (LDO2), then power the panel (raw AXP192 writes to 0x28/0x12 — the M5StickCPlus class has no LDO3 setter), run `M5.Lcd.begin()` (init + black fill) and only then `M5.begin()`. `Axp.begin()` ORs the backlight on for the register writes that follow, but the panel is initialized black by then, so that window no longer flashes garbage on a deep-sleep wake; the UI is revealed only when fully drawn. The StickS3 needs no workaround: M5Unified already brings its panel up at brightness 0, and its PMU sleep cuts LCD power entirely. The StickS3 *does* call `setRotation(0)` (M5GFX) to get the same portrait 135×240 orientation the C Plus library defaults to.
- The big button's tap chirps the speaker on both boards for click feedback: the C Plus uses the M5StickCPlus `Beep` class (GPIO2, LEDC tone; `M5.update()` already services the mute timer, so the beep is non-blocking), the StickS3 uses M5Unified's `M5.Speaker.tone()` over its ES8311 codec and PA (M5Unified powers that stage only while a tone plays). The on/off switch, frequency and duration are `CLICK_BEEP_*` defines at the top of `src/main.cpp`, overriding the library's 4 kHz/100 ms default on the C Plus, which is loud and long for a click; the StickS3's I2S stage adds `CLICK_BEEP_VOLUME`, since the C Plus buzzer has no volume control.

## Layout

All firmware logic lives in `src/main.cpp` (single file). Around it: `tools/stamp_version.py` (PlatformIO pre-build hook, wired through `[env] extra_scripts` in `platformio.ini`, generating the gitignored `src/firmware_version.h`), `sync-firmware.sh` at the repo root (the web flasher sync; `web/` itself holds only the flasher page — `index.html` and the two manifests — plus the per-part images under `web/m5stick-c-plus/` and `web/sticks3/`), `.github/workflows/release-pages.yml` (tag-triggered Pages deploy) and `ROADMAP.md` (future directions). `include/`, `lib/`, `test/` are empty PlatformIO scaffold (README placeholders only, no tests). Library versions are pinned in `platformio.ini`: C Plus env pins registry names (`M5StickCPlus@^0.1.1`, `ESP32 BLE Keyboard@^0.3.2`); StickS3 env pins GitHub URLs (`M5Unified`, `M5GFX`, `M5PM1`, `SparkFun BMI270`, plus the same BLE Keyboard pin).
