#!/bin/bash
# Generate raw first-bring-up loader and shim images; no boot partition packaging.
set -euo pipefail
cd "$(dirname "$0")"
CLANG=${CLANG:-clang}
LLD=${LLD:-ld.lld}
common=(--target=aarch64-none-elf -ffreestanding -nostdlib -fno-builtin
        -fno-stack-protector -mgeneral-regs-only -mstrict-align -Wall -Wextra -DSOC_MT6765=1)
mkdir -p out/oppo_a31/{loader,shim}
out="$PWD/out/oppo_a31"
cp shim/font.h mtk/loader/font8x16.h
cat > mtk/loader/touchfw.h <<'HEADER'
#ifndef TOUCHFW_H
#define TOUCHFW_H
#include <stdint.h>
#define TOUCH_FW_SIZE 0u
#define TOUCH_FW_FLAG 0u
static const uint8_t touch_fw[1];
#endif
HEADER
menu_default="${MENU_DEFAULT_XNU:-1}"
out_loader="${OUT_LOADER:-mtkloader.bin}"
loader_flags=(-Os -DXNU_SHIM=1 -DXNU_CORES=1 -DMENU_DEFAULT_XNU="$menu_default")
if [[ "${MSDC_PROBE:-0}" == 1 ]]; then
    loader_flags+=(-DMT6765_MSDC_PROBE=1)
fi
loader_objects=()
for f in mtk/loader/start.S mtk/loader/mtkloader.c shim/msdc_emmc.c shim/msdc_gpt.c; do
    obj="$out/loader/$(basename "${f%.*}").o"
    "$CLANG" "${common[@]}" "${loader_flags[@]}" -c "$f" -o "$obj"
    loader_objects+=("$obj")
done
"$LLD" -T mtk/loader/link.ld "${loader_objects[@]}" -o "$out/loader/mtkloader.elf"
"$LLD" -T mtk/loader/link.ld --oformat binary "${loader_objects[@]}" -o "$out/$out_loader"
shim_objects=()
for f in start.S mt6781.c console.c fdt.c holes.c identity.c loader.c bootrec_msdc.c msdc_emmc.c msdc_gpt.c; do
    obj="$out/shim/${f%.*}.o"
    "$CLANG" "${common[@]}" -O2 -fno-pic -DMT6781_SHIM -c "shim/$f" -o "$obj"
    shim_objects+=("$obj")
done
"$LLD" -T shim/shim.ld --build-id=none -N "${shim_objects[@]}" -o "$out/shim/shim.elf"
"$LLD" -T shim/shim.ld --build-id=none -N --oformat=binary "${shim_objects[@]}" -o "$out/Image"
python3 - "$out" "$out_loader" <<'PY'
from pathlib import Path
import struct
import sys

out = Path(sys.argv[1])
for name in (sys.argv[2], 'Image'):
    path = out / name
    data = path.read_bytes()
    assert data[56:60] == b'ARMd', f'{name}: invalid ARM64 image header'
    size = struct.unpack_from('<Q', data, 16)[0]
    if name == 'Image':
        assert size >= len(data)
        with path.open('r+b') as stream:
            stream.truncate(size)
    else:
        assert len(data) < 0x40000, 'loader exceeds chain offset'
    print(f'{name}: {path.stat().st_size} bytes')
PY
