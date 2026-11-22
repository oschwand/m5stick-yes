#include <BleKeyboard.h>
#include <M5StickCPlus.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>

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

// ---------------------------------------------------------------------------
// Motion sleep (M5Stick-C Plus: MPU6886 INT is wired to GPIO35)
// ---------------------------------------------------------------------------
// After IDLE_SLEEP_MS of stillness the device deep-sleeps with the MPU6886 in
// hardware wake-on-motion (WOM) mode; its interrupt (active low, GPIO35)
// wakes the ESP32 instantly on movement. A slow timer poll remains as a
// watchdog for button presses that do not jiggle the device enough to trip
// WOM (e.g. pressing while it lies on a desk).
constexpr uint32_t kSleepWatchdogUs = 30000000;  // sleep poll interval (30 s)
constexpr int16_t kMotionThreshold = 300;     // awake ADC counts; +/-8g = 4096 counts/g
constexpr uint8_t kWomThresholdLsb = 20;      // WOM LSBs at +/-16g = 2048 counts/g (~10 mg)

namespace {

BleKeyboard ble_keyboard("M5Stick-Yes", "M5Stack", 100);

constexpr uint32_t kRepeatDelayMs = 400;     // hold before big-button auto-repeat starts
constexpr uint32_t kRepeatIntervalMs = 150;  // big-button repeat rate while held
constexpr uint32_t kBatteryUpdateMs = 60000;

uint32_t big_press_start = 0;
uint32_t big_last_send = 0;
uint32_t last_battery_update = 0;
bool was_connected = false;

bool imu_ok = false;
uint32_t last_activity_ms = 0;

// Awake-mode motion baseline (RAM only; scale is the Init() default +/-8g).
int16_t n_last_ax = 0;
int16_t n_last_ay = 0;
int16_t n_last_az = 0;

// Sleep-mode baseline kept across deep sleep cycles. Different scale: while
// asleep the MPU runs in WOM mode at +/-16g, so baselines from awake mode
// (or vice versa) must never be compared.
RTC_DATA_ATTR int16_t s_last_ax = 0;
RTC_DATA_ATTR int16_t s_last_ay = 0;
RTC_DATA_ATTR int16_t s_last_az = 0;
RTC_DATA_ATTR bool s_have_last = false;

#if HOST_LAYOUT == LAYOUT_AZERTY
constexpr uint8_t kBigButtonKey = 'q';  // HID 'q' code lands as 'a' on AZERTY hosts
#else
constexpr uint8_t kBigButtonKey = 'a';  // HID 'a' code lands as 'a' on QWERTY hosts
#endif

uint8_t battery_percent() {
  const float voltage = M5.Axp.GetBatVoltage();
  const float percent = (voltage - 3.3f) / (4.2f - 3.3f) * 100.0f;
  return static_cast<uint8_t>(constrain(percent, 0.0f, 100.0f));
}

void push_battery_level() {
  const uint8_t percent = battery_percent();
  ble_keyboard.setBatteryLevel(percent);
  char buf[8];
  snprintf(buf, sizeof(buf), "%u%%", percent);
  M5.Lcd.setTextSize(2);
  M5.Lcd.fillRect(0, 34, M5.Lcd.width(), 16, TFT_BLACK);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth(buf)) / 2, 34);
  M5.Lcd.print(buf);
}

void draw_ui() {
  M5.Lcd.fillScreen(TFT_BLACK);
  M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  M5.Lcd.setTextSize(3);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("M5 YES")) / 2, 6);
  M5.Lcd.println("M5 YES");
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("Big: a")) / 2, 196);
  M5.Lcd.println("Big: a");
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("Side: ESC")) / 2, 214);
  M5.Lcd.println("Side: ESC");
}

void update_connection_line(bool connected) {
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor((M5.Lcd.width() - M5.Lcd.textWidth("BLE: ...")) / 2, 112);  // vertical middle
  M5.Lcd.printf("BLE: %s", connected ? "OK " : "...");
}

bool awake_moved(int16_t ax, int16_t ay, int16_t az) {
  return abs(ax - n_last_ax) > kMotionThreshold || abs(ay - n_last_ay) > kMotionThreshold ||
         abs(az - n_last_az) > kMotionThreshold;
}

void arm_wake_sources() {
  // MPU6886 WOM interrupt: active low on GPIO35 (wired on the StickC Plus).
  rtc_gpio_pullup_en(GPIO_NUM_35);
  rtc_gpio_pulldown_dis(GPIO_NUM_35);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_35, 0);
  // Watchdog poll for buttons that do not trip WOM.
  esp_sleep_enable_timer_wakeup(kSleepWatchdogUs);
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
}

void enter_deep_sleep() {
  M5.Imu.enableWakeOnMotion(MPU6886::AFS_16G, kWomThresholdLsb);
  s_have_last = false;  // awake-mode baselines are invalid in WOM scale
  M5.Axp.SetSleep();    // backlight/LCD/mic off; DCDC1 (IMU) stays on
  Serial.println("entering deep sleep");
  arm_wake_sources();
  esp_deep_sleep_start();
}

}  // namespace

void setup() {
  rtc_gpio_deinit(GPIO_NUM_35);  // release RTC routing after a deep-sleep wake

  // Fast path: watchdog timer wake from deep sleep. If no button is held and
  // the accelerometer (still in WOM mode) has not moved, go back to sleep
  // without booting BLE/LCD.
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
    Wire1.begin(21, 22);  // internal peripheral bus (IMU, AXP, RTC)
    if (M5.Imu.Init() == 0) {
      int16_t ax, ay, az;
      M5.Imu.getAccelAdc(&ax, &ay, &az);
      pinMode(39, INPUT_PULLUP);  // 37 keeps its RTC pullup from the ESP boot
      const bool button_held = digitalRead(37) == LOW || digitalRead(39) == LOW;
      const bool moved = s_have_last &&
                         (abs(ax - s_last_ax) > kMotionThreshold ||
                          abs(ay - s_last_ay) > kMotionThreshold ||
                          abs(az - s_last_az) > kMotionThreshold);
      if (!button_held && !moved) {
        s_last_ax = ax;
        s_last_ay = ay;
        s_last_az = az;
        s_have_last = true;
        arm_wake_sources();
        esp_deep_sleep_start();  // does not return
      }
    }
    // Motion or button (or no IMU): fall through to full boot
  }

  M5.begin();
  imu_ok = M5.Imu.Init() == 0;
  if (imu_ok) {
    M5.Imu.getAccelAdc(&n_last_ax, &n_last_ay, &n_last_az);
  }
  draw_ui();
  push_battery_level();
  update_connection_line(false);
  ble_keyboard.begin();
  last_activity_ms = millis();
}

void loop() {
  M5.update();

  if (M5.BtnA.wasPressed() || M5.BtnB.wasPressed()) {
    last_activity_ms = millis();
  }

  // Motion tracking: any acceleration jump resets the idle timer, and deep
  // sleep after kIdleSleepMs of stillness.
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

  const bool connected = ble_keyboard.isConnected();
  if (connected != was_connected) {
    was_connected = connected;
    update_connection_line(connected);
    if (connected) {
      push_battery_level();
    }
  }

  if (millis() - last_battery_update >= kBatteryUpdateMs) {
    last_battery_update = millis();
    push_battery_level();
  }

  // Big front button (BtnA): big-button key, with auto-repeat while held
  if (M5.BtnA.wasPressed()) {
    big_press_start = millis();
    big_last_send = millis();
    if (connected) {
      ble_keyboard.write(kBigButtonKey);
    }
  } else if (M5.BtnA.isPressed() && connected) {
    const uint32_t now = millis();
    if (now - big_press_start >= kRepeatDelayMs &&
        now - big_last_send >= kRepeatIntervalMs) {
      ble_keyboard.write(kBigButtonKey);
      big_last_send = now;
    }
  }

  // Small side button (BtnB): Escape, single shot
  if (M5.BtnB.wasPressed() && connected) {
    ble_keyboard.write(KEY_ESC);
  }

  delay(10);
}
