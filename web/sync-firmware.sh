#!/usr/bin/env sh
# Build the firmware for both targets, merge the flash images for ESP Web
# Tools and stamp the current version into the web manifests.
#
# Web Serial requires a secure context: serve web/ over https, or from
# localhost for testing (e.g. `python -m http.server -d web 8000`).
set -eu

cd "$(dirname "$0")/.."

# Capture the version before this script dirties the tree, so a clean
# checkout of a tagged commit stamps "vX.Y.Z" instead of "vX.Y.Z-dirty".
VERSION="$(git describe --tags --always --dirty 2>/dev/null || echo manual)"

BUILD_PLUS=.pio/build/m5stick-c
BUILD_S3=.pio/build/m5stack-sticks3
BOOT_APP0="$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
ESPTOOL="$HOME/.platformio/packages/tool-esptoolpy/esptool.py"
PYTHON="$HOME/.local/share/uv/tools/platformio/bin/python3"

pio run

# ESP32 (M5Stick-C Plus): image headers patched to the board's flash config.
"$PYTHON" "$ESPTOOL" --chip esp32 merge_bin \
    -o web/firmware-m5stick-c-plus.bin \
    --flash_mode dio \
    --flash_freq 40m \
    --flash_size 4MB \
    0x1000 "$BUILD_PLUS/bootloader.bin" \
    0x8000 "$BUILD_PLUS/partitions.bin" \
    0xe000 "$BOOT_APP0" \
    0x10000 "$BUILD_PLUS/firmware.bin"

# ESP32-S3 (StickS3): bootloader lives at 0x0 and the flash parameters are
# kept from the built image (exactly what CLI esptool writes).
"$PYTHON" "$ESPTOOL" --chip esp32s3 merge_bin \
    -o web/firmware-sticks3.bin \
    0x0 "$BUILD_S3/bootloader.bin" \
    0x8000 "$BUILD_S3/partitions.bin" \
    0xe000 "$BOOT_APP0" \
    0x10000 "$BUILD_S3/firmware.bin"

"$PYTHON" - "$VERSION" <<'EOF'
import json
import sys

for path in ("web/manifest-m5stick-c-plus.json", "web/manifest-sticks3.json"):
    with open(path) as f:
        manifest = json.load(f)
    manifest["version"] = sys.argv[1]
    with open(path, "w") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
EOF

echo "web binaries and manifests updated (version $VERSION)"
