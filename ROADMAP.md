# Roadmap

Directions M5Stick-Yes is heading. Nothing here is scheduled; it is the
memory of where the project wants to go next.

## Keyboard profiles

- Done: several profiles stored on the device at once, as one JSON document
  on LittleFS (`/littlefs/settings.json`); the first profile is the one in
  use (there is no `active` field), the same file also drives the idle
  power ladder, click beep and screen brightness, and the default settings
  ship as a LittleFS image flashed along with the firmware (CLI `uploadfs`
  and the web flasher both carry it).
- Done: an upload path that does not involve rebuilding — the web flasher's
  Configuration tab (edit `settings.json` in the browser; the page builds the
  LittleFS image client-side and writes the data partition over Web Serial
  with esptool-js, leaving the firmware and the BLE pairing untouched). A
  serial paste protocol or Web Bluetooth path would still work without a
  browser that supports Web Serial.
- Switching the active profile on the device with a button gesture (the
  first profile in the file is the one in use; only rewriting the file
  changes it today).
- Predefined profile library (agent and multiplexer combinations).
