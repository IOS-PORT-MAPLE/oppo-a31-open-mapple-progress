#!/usr/bin/env bash
# Read-only collector for Oppo A31 (CPH2015 / MT6765) Open Mapple bring-up.
# Run on a PC with ADB attached to the rooted phone.
# KEEP THE OUTPUT DIRECTORY OUTSIDE ALL GIT REPOSITORIES and mask serials/GUIDs before sharing!
set -euo pipefail

OUT="${1:-./a31_private_dump}"
mkdir -p "$OUT"

echo "[1/6] Reading live FDT (/sys/firmware/fdt)..."
adb shell "su -c 'cat /sys/firmware/fdt'" > "$OUT/live.dtb"

echo "[2/6] Reading eMMC GPT (first 34 sectors of mmcblk0)..."
adb shell "su -c 'dd if=/dev/block/mmcblk0 bs=512 count=34 2>/dev/null'" > "$OUT/gpt.bin"

echo "[3/6] Reading partition list and sizes..."
adb shell "su -c 'ls -l /dev/block/by-name; cat /proc/partitions'" > "$OUT/partitions.txt"

echo "[4/6] Reading /proc/iomem, /proc/cmdline, /proc/meminfo, props..."
adb shell "su -c 'cat /proc/iomem'" > "$OUT/iomem.txt"
adb shell "su -c 'cat /proc/cmdline'" > "$OUT/cmdline.txt"
adb shell "su -c 'cat /proc/meminfo'" > "$OUT/meminfo.txt"
adb shell "getprop | grep -E 'ro\.product\.(model|device|name)|ro\.boot\.|ro\.build\.version'" > "$OUT/props.txt"

echo "[5/6] Reading dmesg (for LK framebuffer, reserved pools, touch/PMIC/CONNSYS IDs)..."
adb shell "su -c 'dmesg'" > "$OUT/dmesg.txt"

echo "[6/6] Done. Files saved to $OUT (PRIVATE - do NOT commit to git)."
