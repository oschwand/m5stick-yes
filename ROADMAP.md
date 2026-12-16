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
- An upload path that does not involve rebuilding: serial paste protocol or
  web page (Web Bluetooth or a temporary WiFi AP).
- Switching the active profile on the device with a button gesture (the
  first profile in the file is the one in use; only rewriting the file
  changes it today).
- Predefined profile library (agent and multiplexer combinations).
