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
// wakes the ESP32 instantly on movement.
constexpr int16_t kMotionThreshold = 300;     // awake ADC counts; +/-8g = 4096 counts/g
constexpr uint8_t kWomThresholdLsb = 20;      // WOM LSBs at +/-16g = 2048 counts/g (~10 mg)

namespace {

BleKeyboard ble_keyboard("M5Stick-Yes", "M5Stack", 100);

constexpr uint32_t kLongPressMs = 500;       // big-button hold that selects the macro
constexpr uint32_t kBatteryUpdateMs = 60000;

uint32_t big_press_start = 0;
uint32_t last_battery_update = 0;
bool was_connected = false;

bool imu_ok = false;
uint32_t last_activity_ms = 0;

// Awake-mode motion baseline (RAM only; scale is the Init() default +/-8g).
int16_t n_last_ax = 0;
int16_t n_last_ay = 0;
int16_t n_last_az = 0;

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

bool awake_moved(int16_t ax, int16_t ay, int16_t az) {
  return abs(ax - n_last_ax) > kMotionThreshold || abs(ay - n_last_ay) > kMotionThreshold ||
         abs(az - n_last_az) > kMotionThreshold;
}

// Long-press macro (tmux-style prefix + binding). 'g' and 'b' sit on the same
// physical keys in QWERTY and AZERTY, so they need no layout translation;
// Ctrl and Enter are layout-independent usages.
void send_big_button_macro() {
  ble_keyboard.press(KEY_LEFT_CTRL);
  ble_keyboard.write('b');
  ble_keyboard.release(KEY_LEFT_CTRL);
  ble_keyboard.write('g');
  ble_keyboard.write('b');
  ble_keyboard.write(KEY_RETURN);
}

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

}  // namespace

void setup() {
  rtc_gpio_deinit(GPIO_NUM_35);  // release RTC routing after a deep-sleep wake

  // Boot with the LCD skipped: M5.begin's AXP init re-enables the backlight
  // before the panel is initialized, which flashes garbage on wake. Turn the
  // backlight back off, draw the whole UI, then reveal it.
  Wire1.begin(21, 22);
  M5.Axp.SetLDO2(false);
  M5.begin(false, true, true);
  M5.Axp.SetLDO2(false);  // Axp.begin() just OR-ed the backlight on again
  M5.Lcd.begin();         // panel init + fillScreen(black)
  imu_ok = M5.Imu.Init() == 0;
  if (imu_ok) {
    M5.Imu.getAccelAdc(&n_last_ax, &n_last_ay, &n_last_az);
  }
  draw_ui();
  push_battery_level();
  update_connection_line(false);
  M5.Axp.SetLDO2(true);  // reveal the fully drawn UI
  ble_keyboard.begin();
  last_activity_ms = millis();
}

void loop() {
  M5.update();

  if (M5.BtnA.wasPressed() || M5.BtnB.wasPressed()) {
    last_activity_ms = millis();
  }

  // Motion tracking: any acceleration jump resets the idle timer, and deep
  // sleep after IDLE_SLEEP_MS of stillness.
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

  // Big front button (BtnA): tap sends the big-button key, hold sends the
  // macro. Both fire on release so a press is never sent early.
  if (M5.BtnA.wasPressed()) {
    big_press_start = millis();
  } else if (M5.BtnA.wasReleased() && connected) {
    if (millis() - big_press_start >= kLongPressMs) {
      send_big_button_macro();
    } else {
      ble_keyboard.write(kBigButtonKey);
    }
  }

  // Small side button (BtnB): Escape, single shot on release
  if (M5.BtnB.wasReleased() && connected) {
    ble_keyboard.write(KEY_ESC);
  }

  delay(10);
}
