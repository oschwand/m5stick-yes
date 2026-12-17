# vendored: partitions-tool-esp (littlefs image builder)

Version 0.2.0 of the npm package `partitions-tool-esp`
(https://github.com/laride/partitions-tool-esp, Apache-2.0 — see LICENSE).

Only the LittleFS writer is vendored: `dist/littlefs/index.mjs` (exports
`generate`) plus the four dist chunks it imports relatively. The aggregate
`dist/index.mjs` entry is deliberately NOT vendored: it pulls in the NVS and
partition-table chunks, which import `@noble/...` bare specifiers that a
browser cannot resolve without an import map.

The on-disk format this library emits (littlefs disk version 2.1) is the
native format of the littlefs v2.9.0 that the firmware's esp_littlefs 1.14.1
(arduino-esp32 2.0.17) embeds — the same code path the web flasher's
Configuration tab uses is exercised by the `sync-firmware.sh` self-check.

To upgrade: `npm pack partitions-tool-esp@<new-version>`, unpack, copy the
files listed above (chunk names are content-hashed and change between
versions), update the import in `web/index.html` and the paths in
`tools/web-settings-check.mjs`, then run `./sync-firmware.sh` — its
self-check (LittleFS.parse round-trip plus the littlefs-python C-reference
verification) is the compatibility gate: the browser-built image must be
readable by a real littlefs at disk version 2.1 before release.
