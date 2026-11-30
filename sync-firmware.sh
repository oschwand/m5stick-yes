#!/usr/bin/env sh
# Build the firmware for both targets, stage the per-part flash images for
# ESP Web Tools and stamp the current version into the web manifests.
#
# The manifests list one part per flash region, each written at its own
# offset, so a browser flash never touches the gaps between the parts -
# most importantly the NVS partition (0x9000-0xE000), where the BLE bond
# keys live. A web re-flash of a paired stick therefore keeps the bond;
# only the erase toggle wipes NVS.
#
# Web Serial requires a secure context: serve web/ over https, or from
# localhost for testing (e.g. `python3 -m http.server -d web 8000`).
set -eu

cd "$(dirname "$0")"

# Capture the version before this script dirties the tree, so a clean
# checkout of a tagged commit stamps "vX.Y.Z" instead of "vX.Y.Z-dirty".
VERSION="$(git describe --tags --always --dirty 2>/dev/null || echo manual)"

BUILD_PLUS=.pio/build/m5stick-c
BUILD_S3=.pio/build/m5stack-sticks3
BOOT_APP0="$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
# Local dev uses the uv-tool interpreter PlatformIO runs its bundled tools
# with (see AGENTS.md); CI (pip-installed PlatformIO) falls back to the
# runner's python3 - both invocations only need the standard library.
if [ -x "$HOME/.local/share/uv/tools/platformio/bin/python3" ]; then
    PYTHON="$HOME/.local/share/uv/tools/platformio/bin/python3"
else
    PYTHON="python3"
fi

pio run

# ESP Web Tools writes each part as-is, with no header patching the way
# CLI esptool does on upload, so the staged bootloaders must already carry
# the boards' flash config in their image headers. The Arduino build bakes
# it in (C Plus: DIO / 40 MHz / 4 MB; StickS3: whatever CLI esptool writes,
# kept verbatim). Verify the C Plus header and fail loudly instead of
# shipping a silently misconfigured image.
"$PYTHON" - "$BUILD_PLUS/bootloader.bin" <<'EOF'
import sys

with open(sys.argv[1], "rb") as f:
    header = f.read(4)
mode, speed_size = header[2], header[3]
if mode != 0x02 or speed_size != 0x20:  # DIO | 4 MB << 4 | 40 MHz
    sys.exit(
        f"unexpected C Plus bootloader header: "
        f"mode=0x{mode:02x} speed/size=0x{speed_size:02x} "
        f"(want DIO, 40 MHz, 4 MB)"
    )
EOF

mkdir -p web/m5stick-c-plus web/sticks3
cp "$BUILD_PLUS/bootloader.bin" web/m5stick-c-plus/bootloader.bin
cp "$BUILD_PLUS/partitions.bin" web/m5stick-c-plus/partitions.bin
cp "$BOOT_APP0" web/m5stick-c-plus/boot_app0.bin
cp "$BUILD_PLUS/firmware.bin" web/m5stick-c-plus/firmware.bin

# StickS3: the bootloader lives at 0x0 and the flash parameters are kept
# from the built image (exactly what CLI esptool writes).
cp "$BUILD_S3/bootloader.bin" web/sticks3/bootloader.bin
cp "$BUILD_S3/partitions.bin" web/sticks3/partitions.bin
cp "$BOOT_APP0" web/sticks3/boot_app0.bin
cp "$BUILD_S3/firmware.bin" web/sticks3/firmware.bin

"$PYTHON" - "$VERSION" <<'EOF'
import json
import sys

parts = {
    "web/manifest-m5stick-c-plus.json": [
        ("m5stick-c-plus/bootloader.bin", 0x1000),
        ("m5stick-c-plus/partitions.bin", 0x8000),
        ("m5stick-c-plus/boot_app0.bin", 0xE000),
        ("m5stick-c-plus/firmware.bin", 0x10000),
    ],
    "web/manifest-sticks3.json": [
        ("sticks3/bootloader.bin", 0x0),
        ("sticks3/partitions.bin", 0x8000),
        ("sticks3/boot_app0.bin", 0xE000),
        ("sticks3/firmware.bin", 0x10000),
    ],
}
for path, parts_list in parts.items():
    with open(path) as f:
        manifest = json.load(f)
    manifest["version"] = sys.argv[1]
    manifest["builds"][0]["parts"] = [
        {"path": path_, "offset": offset} for path_, offset in parts_list
    ]
    with open(path, "w") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
EOF

echo "web parts and manifests updated (version $VERSION)"
