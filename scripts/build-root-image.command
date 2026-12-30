#!/bin/bash
set -o pipefail
tree='/Users/sailendharsudhakaran/Documents/Codex/2026-12-28/new-chat/work/open-mapple-sydney'
out="$tree/out/target/product/oppo_a31"
ipsw="$tree/out/ipsw/iPhone10,3,iPhone10,6_16.7.16_20H392_Restore.ipsw"
cd "$tree" || exit 1
if [[ -e "$out/system.img" ]]; then
    echo "A system image already exists. Stopping before overwriting it."
    exit 1
fi
echo "Building the Oppo A31 iOS system image. macOS will request administrator authorization."
sudo "$tree/build/mapple/tools/mkiosroot-macos.sh" "$ipsw" "$out/system.img" 16g oppo_a31 "$out/root" 2>&1 | tee "$out/rootimage.log"
status=${PIPESTATUS[0]}
printf 'ROOT_IMAGE_BUILD_EXIT=%s\n' "$status" | tee -a "$out/rootimage.log"
exit "$status"
