#include <BleKeyboard.h>
#include <M5StickC.h>
#include <driver/gpio.h>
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

// ---------------------------------------------------------------------------
// Motion sleep
// ---------------------------------------------------------------------------
// The SH200Q interrupt pin is NOT wired to the ESP32 on the M5Stick-C, so
// wake-on-motion must be emulated: deep sleep with periodic timer wakes that
// compare the accelerometer against the last sample (the IMU stays powered in
// deep sleep on the DCDC1 rail). Wake latency is up to kMotionPollUs.
constexpr uint32_t kIdleSleepMs = 5000;      // motionless time before deep sleep
constexpr uint64_t kMotionPollUs = 2000000;  // motion-check interval while asleep
constexpr int16_t kMotionThreshold = 600;    // ADC counts; +/-4g range = 8192 counts/g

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

// Survive deep sleep: baseline sample for the motion comparison.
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
  M5.Lcd.setCursor(0, 56);
  M5.Lcd.printf("BAT: %3u%%", percent);
}

void draw_ui() {
  M5.Lcd.fillScreen(TFT_BLACK);
  M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  M5.Lcd.setTextSize(2);
  M5.Lcd.setCursor(0, 0);
  M5.Lcd.println("M5 YES");
  M5.Lcd.println("Big:a  Side:ESC");
}

void update_connection_line(bool connected) {
  M5.Lcd.setCursor(0, 40);
  M5.Lcd.printf("BLE: %s", connected ? "OK " : "...");
}

bool moved(int16_t ax, int16_t ay, int16_t az) {
  return !s_have_last || abs(ax - s_last_ax) > kMotionThreshold ||
         abs(ay - s_last_ay) > kMotionThreshold || abs(az - s_last_az) > kMotionThreshold;
}

void remember_sample(int16_t ax, int16_t ay, int16_t az) {
  s_last_ax = ax;
  s_last_ay = ay;
  s_last_az = az;
  s_have_last = true;
}

void arm_wake_sources() {
  // BtnA (GPIO37, active low) wakes instantly via EXT0. EXT1 cannot express
  // "either of two active-low buttons" on this core (ALL_LOW/ANY_HIGH only),
  // so BtnB and motion are caught by the periodic timer wake.
  gpio_pullup_en(GPIO_NUM_37);
  gpio_pulldown_dis(GPIO_NUM_37);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_37, 0);
  esp_sleep_enable_timer_wakeup(kMotionPollUs);
  // Keep RTC peripherals on so the button pullup stays alive in deep sleep.
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
}

void enter_deep_sleep() {
  int16_t ax, ay, az;
  M5.Imu.getAccelAdc(&ax, &ay, &az);
  remember_sample(ax, ay, az);
  arm_wake_sources();
  M5.Axp.SetSleep();  // backlight/LCD/mic off; DCDC1 (IMU) stays on
  Serial.println("entering deep sleep");
  esp_deep_sleep_start();
}

}  // namespace

void setup() {
  // Fast path: periodic timer wake from deep sleep. If the stick has not
  // moved, go straight back to sleep without booting BLE/LCD.
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
    Wire1.begin(21, 22);  // internal peripheral bus (IMU, AXP, RTC)
    if (M5.Imu.Init() == 0) {
      int16_t ax, ay, az;
      M5.Imu.getAccelAdc(&ax, &ay, &az);
      const bool button_held = [] {
        pinMode(39, INPUT_PULLUP);  // 37 already has its RTC pullup from EXT0
        return digitalRead(37) == LOW || digitalRead(39) == LOW;
      }();
      if (!button_held && !moved(ax, ay, az)) {
        remember_sample(ax, ay, az);
        arm_wake_sources();
        esp_deep_sleep_start();  // does not return
      }
    }
    s_have_last = false;  // moved/button (or no IMU): fall through to full boot
  }

  M5.begin();
  M5.Lcd.setRotation(3);
  imu_ok = M5.Imu.Init() == 0;
  draw_ui();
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
    if (moved(ax, ay, az)) {
      last_activity_ms = millis();
    }
    remember_sample(ax, ay, az);
    if (millis() - last_activity_ms >= kIdleSleepMs) {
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
    if (connected) {
      push_battery_level();
    }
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
