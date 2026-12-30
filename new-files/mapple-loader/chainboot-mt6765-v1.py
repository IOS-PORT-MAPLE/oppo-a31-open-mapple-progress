#!/usr/bin/env python3
"""Pack mtkloader + Android/Droidian Image (+ optional XNUP) into an MT6765 boot.img v1 (Image.gz-dtb)."""
import gzip
import hashlib
import struct
import sys
import zlib
from pathlib import Path

CHAIN_OFFSET = 0x40000
BOOT_PARTITION = 32 << 20  # 33,554,432 bytes (mmcblk0p30)


def pad(b: bytes, n: int) -> bytes:
    return b + b"\0" * (-len(b) % n)


def main():
    if len(sys.argv) < 4:
        raise SystemExit(f"usage: {sys.argv[0]} <stock-boot.img> <mtkloader.bin> <out.img> [xnup.bin]")
    src, prog_path, out_path = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    payload = Path(sys.argv[4]).read_bytes() if len(sys.argv) > 4 else b""

    d = src.read_bytes()
    assert d[:8] == b"ANDROID!", "not an Android boot image"
    ksize, kaddr, rsize, raddr, ssize, saddr, taddr, page, hver = struct.unpack_from("<9I", d, 8)
    assert hver == 1, f"expected header v1, got v{hver}"
    rdo_size = struct.unpack_from("<I", d, 1632)[0]

    def pages(n: int) -> int:
        return (n + page - 1) // page * page

    off = page
    kernel = d[off:off + ksize]; off += pages(ksize)
    ramdisk = d[off:off + rsize]; off += pages(rsize)
    second = d[off:off + ssize]; off += pages(ssize)
    rdo = d[off:off + rdo_size]

    assert kernel[:2] == b"\x1f\x8b", "expected gzipped Image.gz-dtb in v1 boot.img"
    zo = zlib.decompressobj(16 + zlib.MAX_WBITS)
    image = zo.decompress(kernel)
    dtb_tail = zo.unused_data
    assert dtb_tail[:4] == b"\xd0\x0d\xfe\xed", f"expected appended DTB magic, got {dtb_tail[:4].hex()}"
    assert image[0x38:0x3c] == b"ARM\x64", "decompressed kernel is not an ARM64 Image"
    linux_image_size = struct.unpack_from("<Q", image, 0x10)[0]

    prog = bytearray(prog_path.read_bytes())
    assert prog[0x38:0x3c] == b"ARM\x64", "loader has no ARM64 Image header"
    assert len(prog) <= CHAIN_OFFSET, f"loader too large ({len(prog)} > {CHAIN_OFFSET})"

    payload_off = CHAIN_OFFSET + len(pad(image, 16)) if payload else 0
    total = max(CHAIN_OFFSET + linux_image_size, payload_off + len(payload))
    # Preserve res2 (Android Image length) and res3 (XNUP offset), cover full span in image_size.
    struct.pack_into("<Q", prog, 0x10, (total + 0xfffff) & ~0xfffff)
    struct.pack_into("<Q", prog, 0x28, len(image))
    struct.pack_into("<Q", prog, 0x30, payload_off)

    # Sanity check against MT6765 RAM reservations (ram_console @ 0x47c80000).
    end_pa = kaddr + total
    assert end_pa < 0x47c80000, f"uncompressed span {hex(kaddr)}..{hex(end_pa)} overlaps ram_console!"

    blob = bytes(prog) + b"\0" * (CHAIN_OFFSET - len(prog)) + image
    if payload:
        blob = pad(blob, 16) + payload

    new_gz = gzip.compress(blob, compresslevel=9, mtime=0)
    new_kernel = new_gz + dtb_tail

    hdr = bytearray(d[:page])
    struct.pack_into("<I", hdr, 8, len(new_kernel))
    sha = hashlib.sha1()
    for part in (new_kernel, ramdisk, second, rdo):
        sha.update(part)
        sha.update(struct.pack("<I", len(part)))
    hdr[576:608] = pad(sha.digest(), 32)

    img = bytes(hdr) + pad(new_kernel, page) + pad(ramdisk, page) + pad(second, page) + pad(rdo, page)
    if len(img) > BOOT_PARTITION:
        raise SystemExit(
            f"ERROR: {out_path} is {len(img)} bytes ({len(img)/(1024*1024):.2f} MiB), "
            f"over 32 MiB boot partition by {len(img) - BOOT_PARTITION} bytes!"
        )
    out_path.write_bytes(img)
    print(
        f"{out_path.name}: {len(img)} B ({len(img)/(1024*1024):.2f} MiB, "
        f"headroom={(BOOT_PARTITION - len(img))/(1024*1024):.2f} MiB) | "
        f"loader={len(prog)} B, Image={len(image)} B, xnup={len(payload)} B, "
        f"gz={len(new_gz)} B, dtb={len(dtb_tail)} B, end_pa={hex(end_pa)}"
    )


if __name__ == "__main__":
    main()
