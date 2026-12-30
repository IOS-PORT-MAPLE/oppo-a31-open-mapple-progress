# Open Mapple Port — Oppo A31 (`CPH2015` / `OP4C7D` / `MT6765V/CB`)

Updated with **live-verified hardware facts** pulled read-only from your running
Droidian (`Linux 4.9.117 aarch64`) phone on `2026-12-28`.

> **Compliance:** Zero proprietary blobs, IPSWs, firmware files, live DTBs, GPT
> dumps, serial numbers, or partition GUIDs are stored in this repository.
> Raw private dumps are kept separately at `C:\Users\Unrealmac\oppo-a31-private-dump\`.

## Key Wins Discovered Live on Your Phone
- **6 GiB RAM / 128 GiB eMMC** (`0x40000000..0x1c0000000`) — clean top bank `0xc0000000..0x1bfffefff` (~4.00 GiB minus 4 KiB `dramc-rk1`)!
- **`MT6631` CONNSYS Wi-Fi / Bluetooth** — **exact same chip family as `spaced`** (`MT6631WLAN.cpp`)!
- **`MT6370` sub-PMIC** on `i2c5@11016000` (`0x34`, `SPI 130`) — **same bus and address as `spaced`'s torch chip!**
- **`PMIC` EINT `144` (level high)** — **exact same as `spaced`!**
- **108 GiB `userdata`** (`mmcblk0p40`) — plenty of room to carve a 22 GiB or 27 GiB `xnusys` partition!

## Files in This Port
- [device.conf](device.conf) — validated Open Mapple device config (`soc mt6765`, `gpu none`, `payload_max 0x1400000`, `root_size 16g`, `split_size 22`)
- [adt.py](adt.py) — live-verified ADT device definitions + all 10 merged memory hole intervals
- [mt6765_soc.py](mt6765_soc.py) — MT6765 SoC module (GICv3, PPI 29/30, 8× A53 cores, both 16-entry OPP tables, peripheral bases)
- [BRIEF.md](BRIEF.md) — full live bring-up brief & reuse report (serials/GUIDs stripped)
- [../xnu_kernel_mediatek_mt6765/mtkdbg_mt6765.h](../xnu_kernel_mediatek_mt6765/mtkdbg_mt6765.h) — `SOC_MT6765` constants for `mtkdbg.h` / `mtkloader.c`
- [../xnu_kernel_mediatek_mt6765/msdc_emmc.h](../xnu_kernel_mediatek_mt6765/msdc_emmc.h) & [msdc_emmc.c](../xnu_kernel_mediatek_mt6765/msdc_emmc.c) — polled read-only `MSDC0` (eMMC 5.1) + GPT reader
- [../xnu_kernel_mediatek_mt6765/bootrec_msdc.c](../xnu_kernel_mediatek_mt6765/bootrec_msdc.c) — drop-in eMMC replacement for `shim/bootrec.c`
- [../xnu_kernel_mediatek_mt6765/mtknvt.h](../xnu_kernel_mediatek_mt6765/mtknvt.h) — live-verified Novatek `NF_NT36525B` (SPI3, RST 178, EINT 0) header

## Remaining Hard Blockers (Before Flashing Anything)
1. **macOS + Xcode build host** — required by Open Mapple to compile XNU (`mka kernel`), `font8x16.h`, and the iOS root image (`mkiosroot-macos.sh`).
2. **XNU kernel eMMC block driver (`bsd/dev/mtk_msdc.c`)** — `msdc_emmc.c` handles bare-metal `mtkloader`/`shim` reads; XNU itself also needs a polled MSDC0 driver (and read/write support gated on `mp_ufsrw=1`).
3. **PowerVR GE8320** — no Metal/Mesa driver in Open Mapple (`gpu	none` software UI fallback).
4. **Novatek `NF_NT36525B` FW uploader & XNU HID driver** — `mtknvt.h` has all live pins/registers ready.
5. **Full BROM backup** (`boot`, `lk`, `lk2`, `dtbo`, `vbmeta`, `preloader`, `nvram`, `nvdata`, `persist`, `seccfg`) before ever flashing `boot`.
