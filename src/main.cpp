#include <BleKeyboard.h>
#include <M5StickC.h>

// ---------------------------------------------------------------------------
// Host keyboard layout
// ---------------------------------------------------------------------------
// HID keyboards transmit QWERTY-based physical key codes; the host OS applies
// its own layout on top. To type 'a' on an AZERTY host the firmware must send
// the 'q' key code. Set this to match the layout of the host OS.
#define LAYOUT_QWERTY 0
#define LAYOUT_AZERTY 1
#define HOST_LAYOUT LAYOUT_AZERTY

namespace {

BleKeyboard ble_keyboard("M5Stick-Yes", "M5Stack", 100);

constexpr uint32_t kRepeatDelayMs = 400;     // hold before big-button auto-repeat starts
constexpr uint32_t kRepeatIntervalMs = 150;  // 'y' repeat rate while held
constexpr uint32_t kBatteryUpdateMs = 60000;

uint32_t y_press_start = 0;
uint32_t y_last_send = 0;
uint32_t last_battery_update = 0;
bool was_connected = false;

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
  M5.Lcd.println("Big:  a");
  M5.Lcd.println("Side: ESC");
}

void update_connection_line(bool connected) {
  M5.Lcd.setCursor(0, 40);
  M5.Lcd.printf("BLE: %s", connected ? "OK " : "...");
}

}  // namespace

void setup() {
  M5.begin();
  M5.Lcd.setRotation(3);
  draw_ui();
  update_connection_line(false);
  ble_keyboard.begin();
}

void loop() {
  M5.update();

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

  // Big front button (BtnA): 'y', with auto-repeat while held
  if (M5.BtnA.wasPressed()) {
    y_press_start = millis();
    y_last_send = millis();
    if (connected) {
      ble_keyboard.write(kBigButtonKey);
    }
  } else if (M5.BtnA.isPressed() && connected) {
    const uint32_t now = millis();
    if (now - y_press_start >= kRepeatDelayMs && now - y_last_send >= kRepeatIntervalMs) {
      ble_keyboard.write(kBigButtonKey);
      y_last_send = now;
    }
  }

  // Small side button (BtnB): Escape, single shot
  if (M5.BtnB.wasPressed() && connected) {
    ble_keyboard.write(KEY_ESC);
  }

  delay(10);
}
