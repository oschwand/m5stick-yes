# Roadmap

Directions M5Stick-Yes is heading. Nothing here is scheduled; it is the
memory of where the project wants to go next.

## Keyboard profiles

- Done: several profiles stored on the device at once, as one JSON document
  on LittleFS (`/littlefs/settings.json`); the file's `active` field picks
  the one in use, and the default settings ship as a LittleFS image flashed
  along with the firmware (CLI `uploadfs` and the web flasher both carry
  it).
- An upload path that does not involve rebuilding: serial paste protocol or
  web page (Web Bluetooth or a temporary WiFi AP).
- Switching the active profile on the device with a button gesture.
- Predefined profile library (agent and multiplexer combinations).
