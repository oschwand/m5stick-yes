#!/usr/bin/env node
// Self-check for the web flasher's Configuration tab: build the LittleFS
// image exactly the way the browser does (same vendored module, same
// parameters) and assert the format the firmware mounts. Run by
// sync-firmware.sh whenever node is available (CI always has it).
//
//   node tools/web-settings-check.mjs <settings.json> <out-dir>
//
// Writes one image per device model into <out-dir> so the caller can also
// verify them with an independent reader (littlefs-python, i.e. the real
// littlefs C library). Exits non-zero on the first failure.
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const LITTLEFS = resolve(here, "../web/vendor/partitions-tool-esp/dist/littlefs/index.mjs");
const PAGE = resolve(here, "../web/index.html");

// Layout of the data ("spiffs" subtype) partition on each model. Must stay
// in sync with the MODELS object in web/index.html and the manifest parts
// written by sync-firmware.sh.
const MODELS = [
  { name: "m5stick-c-plus", chip: "ESP32", dataOffset: 0x310000, dataSize: 0xe0000 },
  { name: "sticks3", chip: "ESP32-S3", dataOffset: 0x670000, dataSize: 0x180000 },
];

const BLOCK_SIZE = 4096;
const PAGE_SIZE = 256;
// Disk format 2.1 (0x00020001): the native format of the littlefs v2.9.0
// the firmware's esp_littlefs 1.14.1 embeds. If this ever changes, the
// vendored library changed under us - re-verify against the firmware.
const DISK_VERSION = 0x00020001;

function fail(message) {
  console.error(`web-settings-check: ${message}`);
  process.exit(1);
}

function readLe32(bytes, offset) {
  return (bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16) | (bytes[offset + 3] << 24)) >>> 0;
}

const settingsPath = process.argv[2];
const outDir = process.argv[3];
if (!settingsPath || !outDir) {
  fail("usage: node tools/web-settings-check.mjs <settings.json> <out-dir>");
}

const { generate, parse } = await import(LITTLEFS);
const settings = new Uint8Array(readFileSync(settingsPath));
const page = readFileSync(PAGE, "utf8");
mkdirSync(outDir, { recursive: true });

for (const model of MODELS) {
  const pageBlock = new RegExp(
    `chip:\\s*"${model.chip}"[\\s\\S]{0,80}dataOffset:\\s*0x${model.dataOffset.toString(16)}[\\s\\S]{0,60}dataSize:\\s*0x${model.dataSize.toString(16)}`,
    "i",
  );
  if (!pageBlock.test(page)) {
    fail(`web/index.html MODELS does not declare ${model.chip} @0x${model.dataOffset.toString(16)} size 0x${model.dataSize.toString(16)} for ${model.name}`);
  }

  const image = generate({
    imageSize: model.dataSize,
    blockSize: BLOCK_SIZE,
    readSize: PAGE_SIZE,
    progSize: PAGE_SIZE,
    source: {
      kind: "dir",
      name: "root",
      children: [{ kind: "file", name: "settings.json", content: settings }],
    },
  });

  if (image.length !== model.dataSize) {
    fail(`${model.name}: image is ${image.length} bytes, want the full partition size ${model.dataSize}`);
  }
  const magic = String.fromCharCode(...image.subarray(8, 16));
  if (magic !== "littlefs") {
    fail(`${model.name}: superblock magic is "${magic}", want "littlefs"`);
  }
  if (readLe32(image, 20) !== DISK_VERSION) {
    fail(`${model.name}: disk version 0x${readLe32(image, 20).toString(16)}, want 0x${DISK_VERSION.toString(16)} (littlefs 2.1, the firmware's native format)`);
  }
  if (readLe32(image, 24) !== BLOCK_SIZE) {
    fail(`${model.name}: superblock block size ${readLe32(image, 24)}, want ${BLOCK_SIZE}`);
  }
  if (readLe32(image, 28) !== model.dataSize / BLOCK_SIZE) {
    fail(`${model.name}: superblock block count ${readLe32(image, 28)}, want ${model.dataSize / BLOCK_SIZE}`);
  }

  const parsed = parse(image);
  const file = parsed.files.find((f) => f.path === "/settings.json");
  if (!file) {
    fail(`${model.name}: generated image has no /settings.json`);
  }
  if (file.content.length !== settings.length || !file.content.every((b, i) => b === settings[i])) {
    fail(`${model.name}: /settings.json round-trip mismatch`);
  }

  const out = join(outDir, `littlefs-web-${model.name}.bin`);
  writeFileSync(out, image);
  console.log(`web-settings-check: ${model.name}: ${image.length} bytes, disk 2.1, /settings.json ${settings.length} bytes`);
}
