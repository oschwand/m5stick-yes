#!/usr/bin/env sh
# Build the firmware for both targets, stage the per-part flash images for
# ESP Web Tools and stamp the current version into the web manifests.
#
# The manifests list one part per flash region, each written at its own
# offset, so a browser flash never touches the gaps between the parts -
# most importantly the NVS partition (0x9000-0xE000), where the BLE bond
# keys live. A web re-flash of a paired stick therefore keeps the bond;
# only the erase toggle wipes NVS. The data partition is a part like the
# others: nothing is embedded in the firmware, so every flash installs the
# default key-profile settings built from data/ - and a re-flash resets
# any custom profiles on the stick back to that default. Custom profiles
# are written without re-flashing by the flasher page's Configuration tab
# (see the web-settings self-check below).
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

# The pre-build hook generates this header after PlatformIO checks the source
# tree. Create it first so the following buildfs run does not auto-clean the
# firmware artifacts when it notices a new source file.
[ -f src/firmware_version.h ] || touch src/firmware_version.h
pio run
pio run -t buildfs  # LittleFS settings images from data/ (both targets)

# The settings images must cover the whole data partition: ESP Web Tools
# writes parts as-is, so a short image would leave stale blocks behind on
# a re-flash and corrupt the filesystem. They must also carry the settings
# file itself (an empty data/ directory would otherwise fail silently).
MKLITTLEFS="$HOME/.platformio/packages/tool-mklittlefs/mklittlefs"
[ "$(wc -c < "$BUILD_PLUS/littlefs.bin")" -eq $((0xE0000)) ] || {
    echo "unexpected C Plus littlefs image size"; exit 1; }
[ "$(wc -c < "$BUILD_S3/littlefs.bin")" -eq $((0x180000)) ] || {
    echo "unexpected StickS3 littlefs image size"; exit 1; }
"$MKLITTLEFS" -l -s $((0xE0000)) "$BUILD_PLUS/littlefs.bin" | grep -q settings.json || {
    echo "C Plus littlefs image has no settings.json"; exit 1; }
"$MKLITTLEFS" -l -s $((0x180000)) "$BUILD_S3/littlefs.bin" | grep -q settings.json || {
    echo "StickS3 littlefs image has no settings.json"; exit 1; }

# The flasher page's Configuration tab builds its LittleFS image in the
# browser with the vendored partitions-tool-esp module and writes it with
# esptool-js. This self-check runs the exact same vendored module under
# node and asserts the format the firmware mounts (disk version 2.1, the
# native format of the littlefs v2.9.0 inside esp_littlefs 1.14.1 - the
# bundled mklittlefs 1.203 images are the older 2.0 form, accepted
# backward-compatibly; the local mklittlefs cannot read 2.1 and must not
# be used for this check). When littlefs-python is importable, the images
# are additionally read back through the real littlefs C library - CI
# installs it, local runs without it skip just that cross-check.
cp data/settings.json web/settings.json
if command -v node >/dev/null 2>&1; then
    WEBCHECK="$(mktemp -d)"
    node tools/web-settings-check.mjs data/settings.json "$WEBCHECK"
    if "$PYTHON" -c "import littlefs" >/dev/null 2>&1; then
        "$PYTHON" - "$WEBCHECK" <<'EOF'
import sys
from pathlib import Path

from littlefs import LittleFS

expected = Path("data/settings.json").read_bytes()
for image_path in sorted(Path(sys.argv[1]).glob("littlefs-web-*.bin")):
    image = image_path.read_bytes()
    fs = LittleFS(block_size=4096, block_count=len(image) // 4096, mount=False)
    fs.context.buffer = bytearray(image)
    fs.mount()
    with fs.open("/settings.json", "rb") as fh:
        content = fh.read()
    if content != expected:
        sys.exit(f"littlefs-python disagrees with the web image {image_path.name}")
    print(f"web-settings-check: littlefs-python verifies {image_path.name}")
EOF
    else
        echo "web-settings-check: littlefs-python not installed, skipping the C-reference cross-check"
    fi
    rm -rf "$WEBCHECK"
else
    echo "node not found: skipping the web configuration self-check (CI runs it)"
fi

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
cp "$BUILD_PLUS/littlefs.bin" web/m5stick-c-plus/littlefs.bin

# StickS3: the bootloader lives at 0x0 and the flash parameters are kept
# from the built image (exactly what CLI esptool writes).
cp "$BUILD_S3/bootloader.bin" web/sticks3/bootloader.bin
cp "$BUILD_S3/partitions.bin" web/sticks3/partitions.bin
cp "$BOOT_APP0" web/sticks3/boot_app0.bin
cp "$BUILD_S3/firmware.bin" web/sticks3/firmware.bin
cp "$BUILD_S3/littlefs.bin" web/sticks3/littlefs.bin

# The manifests are generated here in full: nothing in web/ except
# index.html and the vendored partitions-tool-esp littlefs builder is
# tracked, so the script is the single source of the flasher layout. Each
# build carries one part per flash region (the settings image last), the
# version stamped from git describe, improv disabled (no WiFi) and an
# erase prompt for first installs.
"$PYTHON" - "$VERSION" <<'EOF'
import json
import sys

manifests = {
    "web/manifest-m5stick-c-plus.json": {
        "name": "M5Stick-Yes (M5Stick-C Plus)",
        "chipFamily": "ESP32",
        "parts": [
            ("m5stick-c-plus/bootloader.bin", 0x1000),
            ("m5stick-c-plus/partitions.bin", 0x8000),
            ("m5stick-c-plus/boot_app0.bin", 0xE000),
            ("m5stick-c-plus/firmware.bin", 0x10000),
            ("m5stick-c-plus/littlefs.bin", 0x310000),
        ],
    },
    "web/manifest-sticks3.json": {
        "name": "M5Stick-Yes (StickS3)",
        "chipFamily": "ESP32-S3",
        "parts": [
            ("sticks3/bootloader.bin", 0x0),
            ("sticks3/partitions.bin", 0x8000),
            ("sticks3/boot_app0.bin", 0xE000),
            ("sticks3/firmware.bin", 0x10000),
            ("sticks3/littlefs.bin", 0x670000),
        ],
    },
}
for path, spec in manifests.items():
    manifest = {
        "name": spec["name"],
        "version": sys.argv[1],
        "new_install_prompt_erase": True,
        "builds": [
            {
                "chipFamily": spec["chipFamily"],
                "improv": False,
                "parts": [
                    {"path": part, "offset": offset} for part, offset in spec["parts"]
                ],
            }
        ],
    }
    with open(path, "w") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
EOF

echo "web parts, settings and manifests updated (version $VERSION)"
