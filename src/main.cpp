#include <BleKeyboard.h>
#include <esp_mac.h>

#if defined(BOARD_M5STICK_S3)
// M5Stack StickS3 (ESP32-S3): M5Unified + M5PM1 + SparkFun BMI270 driver.
#include <M5Unified.h>
#include <M5PM1.h>
#include <Wire.h>
#include "SparkFun_BMI270_Arduino_Library.h"
#include <BLESecurity.h>
#else
// M5Stick-C Plus 1.1 (ESP32): M5StickCPlus library.
#include <M5StickCPlus.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#endif

// ---------------------------------------------------------------------------
// Host keyboard layout
// ---------------------------------------------------------------------------
// HID keyboards transmit QWERTY-based physical key codes; the host OS applies
// its own layout on top. To type 'a' on an AZERTY host the firmware must send
// the 'q' key code. Set this to match the layout of the host OS.
#define LAYOUT_QWERTY 0
#define LAYOUT_AZERTY 1
#define HOST_LAYOUT LAYOUT_AZERTY

// Motionless time before the device enters deep sleep (ms)
#define IDLE_SLEEP_MS 15000

// Big-button click feedback through the C Plus speaker (the StickS3 has no
// sounder). Set CLICK_BEEP_ENABLED to 0 to silence the clicks.
#define CLICK_BEEP_ENABLED 1
#define CLICK_BEEP_FREQ 3200    // Hz
#define CLICK_BEEP_DURATION 60  // ms

#if defined(BOARD_M5STICK_S3)
// PMU shutdown is disabled while the StickS3 sleep reboot loop is investigated
constexpr bool kPmuSleepEnabled = false;
#endif

// ---------------------------------------------------------------------------
// Motion sleep
// ---------------------------------------------------------------------------
// M5Stick-C Plus: the MPU6886 INT line is wired to GPIO35; after IDLE_SLEEP_MS
// of stillness the device deep-sleeps with the MPU in hardware wake-on-motion
// mode and its active-low interrupt wakes the ESP32 via EXT0.
// StickS3: the BMI270 INT1 line feeds the M5PM1 PMU (pin PYG4) instead. The
// device asks the PMU to cut all power except the IMU rail (L1 power hold);
// motion then wakes the PMU, which re-runs the power-on sequence. Both paths
// reboot the ESP32 from scratch, so BLE hosts reconnect on their own.
#if defined(BOARD_M5STICK_S3)
constexpr float kMotionThresholdG = 0.075f;  // g units (M5.Imu reports g);
                                             // matches 300 counts at 4096/g
#else
constexpr int16_t kMotionThreshold = 300;    // awake ADC counts; +/-8g = 4096 counts/g
constexpr uint8_t kWomThresholdLsb = 20;     // WOM LSBs at +/-16g = 2048 counts/g (~10 mg)
#endif

namespace {

// Constructed in setup() with a per-device BLE name (unique per stick).
BleKeyboard* ble_keyboard = nullptr;

constexpr uint16_t kColorBlack = 0x0000;  // RGB565, same on both display stacks
constexpr uint16_t kColorWhite = 0xFFFF;

constexpr uint32_t kLongPressMs = 500;       // big-button hold that selects the macro
constexpr uint32_t kBatteryUpdateMs = 60000;

uint32_t big_press_start = 0;
uint32_t last_battery_update = 0;
bool was_connected = false;

bool imu_ok = false;
uint32_t last_activity_ms = 0;

#if defined(BOARD_M5STICK_S3)
M5PM1 pm1;
bool pm1_ok = false;
BMI270 imu;  // only used to arm the any-motion wake interrupt before sleep;
             // awake-mode motion polling goes through M5.Imu

// Awake-mode motion baseline (RAM only, g units).
float n_last_ax = 0.0f;
float n_last_ay = 0.0f;
float n_last_az = 0.0f;
#else
// Awake-mode motion baseline (RAM only; scale is the Init() default +/-8g).
int16_t n_last_ax = 0;
int16_t n_last_ay = 0;
int16_t n_last_az = 0;
#endif

#if HOST_LAYOUT == LAYOUT_AZERTY
constexpr uint8_t kBigButtonKey = 'q';  // HID 'q' code lands as 'a' on AZERTY hosts
#else
constexpr uint8_t kBigButtonKey = 'a';  // HID 'a' code lands as 'a' on QWERTY hosts
#endif

uint8_t battery_percent() {
#if defined(BOARD_M5STICK_S3)
  const float voltage = M5.Power.getBatteryVoltage() / 1000.0f;  // reported in mV
#else
  const float voltage = M5.Axp.GetBatVoltage();
#endif
  const float percent = (voltage - 3.3f) / (4.2f - 3.3f) * 100.0f;
  return static_cast<uint8_t>(constrain(percent, 0.0f, 100.0f));
}

void push_battery_level() {
  const uint8_t percent = battery_percent();
  if (ble_keyboard) {
    ble_keyboard->setBatteryLevel(percent);
  }
  char buf[8];
  snprintf(buf, sizeof(buf), "%u%%", percent);
  M5.Lcd.setTextSize(2);
  M5.Lcd.fillRect(0, 34, M5.Lcd.width(), 16, kColorBlack);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth(buf)) / 2, 34);
  M5.Lcd.print(buf);
}

void draw_ui() {
  M5.Lcd.fillScreen(kColorBlack);
  M5.Lcd.setTextColor(kColorWhite, kColorBlack);
  M5.Lcd.setTextSize(3);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("M5 YES")) / 2, 6);
  M5.Lcd.println("M5 YES");

  // BLE MAC on one centered size-1 line: 6 px/char fits the 17-char address
  // on the 135 px panel, where size-2 text (12 px/char) would not.
  uint8_t bt_mac[6];
  esp_read_mac(bt_mac, ESP_MAC_BT);
  char mac_str[18];
  snprintf(mac_str, sizeof(mac_str), "%02X:%02X:%02X:%02X:%02X:%02X", bt_mac[0], bt_mac[1],
           bt_mac[2], bt_mac[3], bt_mac[4], bt_mac[5]);
  M5.Lcd.setTextSize(1);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth(mac_str)) / 2, 150);
  M5.Lcd.println(mac_str);
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("Big: a")) / 2, 178);
  M5.Lcd.println("Big: a");
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("Hold: macro")) / 2, 196);
  M5.Lcd.println("Hold: macro");
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("Side: ESC")) / 2, 214);
  M5.Lcd.println("Side: ESC");
}

void update_connection_line(bool connected) {
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("BLE: ...")) / 2, 112);  // vertical middle
  M5.Lcd.printf("BLE: %s", connected ? "OK " : "...");
}

#if defined(BOARD_M5STICK_S3)
bool awake_moved(float ax, float ay, float az) {
  return fabsf(ax - n_last_ax) > kMotionThresholdG || fabsf(ay - n_last_ay) > kMotionThresholdG ||
         fabsf(az - n_last_az) > kMotionThresholdG;
}
#else
bool awake_moved(int16_t ax, int16_t ay, int16_t az) {
  return abs(ax - n_last_ax) > kMotionThreshold || abs(ay - n_last_ay) > kMotionThreshold ||
         abs(az - n_last_az) > kMotionThreshold;
}
#endif

// The Bluedroid build of the BLE Keyboard library sends each HID report as
// setValue()+notify() with no pacing (its setDelay() only applies to the
// NimBLE build), so a burst of reports can overwrite the characteristic
// value before the controller has transmitted the previous notification.
// A dropped release leaves a modifier stuck host-wide: the stick's own keys
// then arrive as invisible Ctrl-combos and the host's main keyboard types
// garbage. Pace every report by one gap.
constexpr uint8_t kReportGapMs = 10;

void tap_key(uint8_t key) {
  ble_keyboard->press(key);
  delay(kReportGapMs);
  ble_keyboard->release(key);
}

// Long-press macro (tmux-style prefix + binding). 'g' and 'b' sit on the same
// physical keys in QWERTY and AZERTY, so they need no layout translation;
// Ctrl and Enter are layout-independent usages.
void send_big_button_macro() {
  ble_keyboard->press(KEY_LEFT_CTRL);
  delay(kReportGapMs);
  tap_key('b');
  delay(kReportGapMs);
  ble_keyboard->release(KEY_LEFT_CTRL);
  delay(kReportGapMs);
  tap_key('g');
  delay(kReportGapMs);
  tap_key('b');
  delay(kReportGapMs);
  tap_key(KEY_RETURN);
}

#if defined(BOARD_M5STICK_S3)

// Arm the BMI270 any-motion interrupt (active low on INT1 -> PM1 PYG4), then
// have the PMU cut power to everything except the IMU rail. Sequence follows
// M5's documented StickS3 IMU-wake recipe.
void enter_deep_sleep() {
  Serial.println("entering PMU sleep");
  if (!pm1_ok || imu.beginI2C(BMI2_I2C_PRIM_ADDR) != BMI2_OK) {
    Serial.println("wake config failed, staying awake");
    last_activity_ms = millis();
    return;
  }
  int8_t ret = imu.enableFeature(BMI2_ANY_MOTION);
  bmi2_int_pin_config intPinConfig;
  intPinConfig.pin_type = BMI2_INT1;
  intPinConfig.int_latch = BMI2_INT_NON_LATCH;
  intPinConfig.pin_cfg[0].lvl = BMI2_INT_ACTIVE_LOW;
  intPinConfig.pin_cfg[0].od = BMI2_INT_PUSH_PULL;
  intPinConfig.pin_cfg[0].output_en = BMI2_INT_OUTPUT_ENABLE;
  intPinConfig.pin_cfg[0].input_en = BMI2_INT_INPUT_DISABLE;
  ret |= imu.setInterruptPinConfig(intPinConfig);
  ret |= imu.mapInterruptToPin(BMI2_ANY_MOTION_INT, BMI2_INT1);
  if (ret != BMI2_OK) {
    Serial.println("wake config failed, staying awake");
    last_activity_ms = millis();
    return;
  }
  pm1.setLdoEnable(true);     // L1: IMU power
  pm1.ldoSetPowerHold(true);  // keep L1 alive through PMU sleep
  pm1.setLedEnLevel(true);
  pm1.shutdown();  // cuts the ESP32-S3; motion wakes the PMU
  while (true) {
    delay(1000);  // shutdown removes our power; never reached in practice
  }
}

#else

void arm_wake_sources() {
  // MPU6886 WOM interrupt: active low on GPIO35 (wired on the StickC Plus).
  rtc_gpio_pullup_en(GPIO_NUM_35);
  rtc_gpio_pulldown_dis(GPIO_NUM_35);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_35, 0);
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
}

void enter_deep_sleep() {
  M5.Imu.enableWakeOnMotion(MPU6886::AFS_16G, kWomThresholdLsb);
  M5.Axp.SetSleep();  // backlight/LCD/mic off; DCDC1 (IMU) stays on
  Serial.println("entering deep sleep");
  arm_wake_sources();
  esp_deep_sleep_start();
}

#endif

}  // namespace

void setup() {
#if defined(BOARD_M5STICK_S3)
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  M5.begin(cfg);
  M5.Lcd.setRotation(0);  // portrait 135x240, same layout as the C Plus

  // PMU: arm IMU-motion wake (BMI270 INT1, active low, feeds PM1 pin PYG4).
  const auto pin_num_sda = M5.getPin(m5::pin_name_t::in_i2c_sda);
  const auto pin_num_scl = M5.getPin(m5::pin_name_t::in_i2c_scl);
  Wire.end();
  Wire.begin(pin_num_sda, pin_num_scl, 100000U);
  pm1_ok = pm1.begin(&Wire, M5PM1_DEFAULT_ADDR, pin_num_sda, pin_num_scl,
                     M5PM1_I2C_FREQ_100K) == M5PM1_OK;
  if (pm1_ok) {
    pm1.gpioSetWakeEnable(M5PM1_GPIO_NUM_4, true);
    pm1.gpioSetWakeEdge(M5PM1_GPIO_NUM_4, M5PM1_GPIO_WAKE_FALLING);
  }
  imu_ok = M5.Imu.isEnabled();
  Serial.printf("[boot] StickS3 | bat %.2f V | imu %s\n",
                M5.Power.getBatteryVoltage() / 1000.0f, imu_ok ? "ok" : "fail");
#else
  rtc_gpio_deinit(GPIO_NUM_35);  // release RTC routing after a deep-sleep wake

  // Boot with the LCD skipped: M5.begin's AXP init re-enables the backlight
  // before the panel is initialized, which flashes garbage on wake. Turn the
  // backlight back off, draw the whole UI, then reveal it.
  Wire1.begin(21, 22);
  M5.Axp.SetLDO2(false);
  M5.begin(false, true, true);
  M5.Axp.SetLDO2(false);  // Axp.begin() just OR-ed the backlight on again
#if CLICK_BEEP_ENABLED
  M5.Beep.setBeep(CLICK_BEEP_FREQ, CLICK_BEEP_DURATION);  // big-button click feedback
#endif
  M5.Lcd.begin();         // panel init + fillScreen(black)
  imu_ok = M5.Imu.Init() == 0;
  if (imu_ok) {
    M5.Imu.getAccelAdc(&n_last_ax, &n_last_ay, &n_last_az);
  }
  Serial.printf("[boot] C Plus | bat %.2f V | imu %s\n",
                M5.Axp.GetBatVoltage(), imu_ok ? "ok" : "fail");
#endif
  // All sticks run the same firmware and therefore advertise the same BLE
  // name, GATT profile, HID report map and PnP VID/PID; only the factory MAC
  // differs. Hosts key bonds on the address, but their pairing scans, device
  // lists and auto-reconnect helpers conflate identically named HID devices
  // (several of them connected at once: typically only one ends up usable,
  // and a second same-named device may not even show up in a pairing scan;
  // see the ZMK / Home Assistant reports on duplicate keyboard names). Give
  // each stick a name unique to its BLE MAC so a fleet never collides.
  uint8_t bt_mac[6];
  esp_read_mac(bt_mac, ESP_MAC_BT);
  char device_name[24];
  snprintf(device_name, sizeof(device_name), "M5Stick-Yes-%02X%02X", bt_mac[4], bt_mac[5]);
  ble_keyboard = new BleKeyboard(device_name, "M5Stack", 100);
  ble_keyboard->begin();
#if defined(BOARD_M5STICK_S3)
  // The t-vK library requests Secure-Connections+MITM bonding (BleKeyboard.cpp
  // line 130). Windows 11 negotiates that badly against the ESP32-S3 stack and
  // flaps the connection in a fast connect/disconnect loop (library issues
  // #330 and #304); the same code pairs fine on the C Plus's ESP32. Fall back
  // to plain bonding (Just Works + encryption), which is what consumer BLE
  // keyboards use and stays stable on every host in those threads. BLESecurity
  // sets a global GAP parameter, so this call after begin() overrides the
  // library's value. Hosts must forget the device and re-pair once.
  BLESecurity ble_security;
  ble_security.setAuthenticationMode(ESP_LE_AUTH_BOND);
#endif
  draw_ui();
  push_battery_level();
  update_connection_line(false);
#if !defined(BOARD_M5STICK_S3)
  M5.Axp.SetLDO2(true);  // reveal the fully drawn UI
#endif
  Serial.printf("[boot] %s advertising\n", device_name);
  last_activity_ms = millis();
}

void loop() {
  M5.update();

  if (M5.BtnA.wasPressed() || M5.BtnB.wasPressed()) {
    last_activity_ms = millis();
  }

  // Motion tracking: any acceleration jump resets the idle timer, and deep
  // sleep after IDLE_SLEEP_MS of stillness.
#if defined(BOARD_M5STICK_S3)
  if (imu_ok && M5.Imu.update()) {
    const auto imu_data = M5.Imu.getImuData();
    if (awake_moved(imu_data.accel.x, imu_data.accel.y, imu_data.accel.z)) {
      last_activity_ms = millis();
    }
    n_last_ax = imu_data.accel.x;
    n_last_ay = imu_data.accel.y;
    n_last_az = imu_data.accel.z;
    if (kPmuSleepEnabled && millis() - last_activity_ms >= IDLE_SLEEP_MS) {
      enter_deep_sleep();
    }
  }
#else
  if (imu_ok) {
    int16_t ax, ay, az;
    M5.Imu.getAccelAdc(&ax, &ay, &az);
    if (awake_moved(ax, ay, az)) {
      last_activity_ms = millis();
    }
    n_last_ax = ax;
    n_last_ay = ay;
    n_last_az = az;
    if (millis() - last_activity_ms >= IDLE_SLEEP_MS) {
      enter_deep_sleep();
    }
  }
#endif

  const bool connected = ble_keyboard->isConnected();
  if (connected != was_connected) {
    was_connected = connected;
    update_connection_line(connected);
    if (connected) {
      delay(100);  // let the host finish HID/CCCD setup before the clear
      ble_keyboard->releaseAll();  // drop any key state the host still holds
      push_battery_level();
    }
  }

  if (millis() - last_battery_update >= kBatteryUpdateMs) {
    last_battery_update = millis();
    push_battery_level();
  }

  // Big front button (BtnA): tap sends the big-button key, hold sends the
  // macro. Both fire on release so a press is never sent early.
  if (M5.BtnA.wasPressed()) {
    big_press_start = millis();
  } else if (M5.BtnA.wasReleased() && connected) {
    if (millis() - big_press_start >= kLongPressMs) {
      send_big_button_macro();
    } else {
#if CLICK_BEEP_ENABLED && !defined(BOARD_M5STICK_S3)
      M5.Beep.beep();  // click feedback (M5.update() mutes it after CLICK_BEEP_DURATION)
#endif
      tap_key(kBigButtonKey);
    }
  }

  // Small side button (BtnB): Escape, single shot on release
  if (M5.BtnB.wasReleased() && connected) {
    tap_key(KEY_ESC);
  }

  delay(10);
}
