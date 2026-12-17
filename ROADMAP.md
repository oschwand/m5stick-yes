# Roadmap

Directions M5Stick-Yes is heading. Nothing here is scheduled; it is the
memory of where the project wants to go next.

## Keyboard profiles

- Done: several profiles stored on the device at once, as one JSON document
  on LittleFS (`/littlefs/settings.json`); the active profile is an
  NVS-remembered index (advanced by the side button's triple press), the
  same file also drives the idle power ladder, click beep and screen
  brightness, and the default settings ship as a LittleFS image flashed
  along with the firmware (CLI `uploadfs` and the web flasher both carry
  it).
- Done: an upload path that does not involve rebuilding — the web flasher's
  Configuration tab (edit `settings.json` in the browser; the page builds the
  LittleFS image client-side and writes the data partition over Web Serial
  with esptool-js, leaving the firmware and the BLE pairing untouched). A
  serial paste protocol or Web Bluetooth path would still work without a
  browser that supports Web Serial.
- Done: switching the active profile on the device — a triple press on the
  side button cycles the profiles; the choice is remembered in NVS as one
  number, surviving reboots, re-flashes and settings rewrites.
- Predefined profile library (agent and multiplexer combinations).
