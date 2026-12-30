# Open Mapple Sydney — OPPO A31 (CPH2015 / MT6765) Port Progress

**Website:** https://ios-port-maple.github.io/oppo-a31-open-mapple-progress/ (source in [`docs/`](docs/))

Work-in-progress port of **Open Mapple Sydney (iOS 16.7.16 / 20H392, Darwin Kernel 22.6.0 / xnu-8796)** to the **OPPO A31 (`CPH2015`, MediaTek `MT6765V/CB` / Helio P35, 6 GiB RAM, 128 GiB eMMC, `oppo6765_19581`)**.

> **Note:** This repository contains only our patches, new driver/SoC/device files, and progress notes. Vendor firmware binaries (`FW_NF_NT36525B_HLT.bin`, `boot-stock.img`), disk images, and device-specific identifiers are strictly excluded.

## Current Status

- **Booting to real iOS 16.7.16 Lock Screen (`4:21`)** — crisp `720×1600` letterboxed framebuffer (`mp_fb_letterbox=1`, `mp_fb_noconsole=1`)
- **4/4 Cortex-A53 cores** up (`cpus=4`, `MAPPLE_SMP_MAX_CPUS 8`)
- **MSDC0 eMMC** working with `CMD18` multi-block reads (zero errors; `msdc_write_sector()` strictly bounds-checked to `xnusys` and gated on `mp_emmcrw=1`)
- **Mapple USB Link (`1209:0002`, 480 Mbps)** live for diagnostics & command testing
- **Touchscreen (`novatek,nf_nt36525b`, HLT no-flash):**
  - Identified live pinmux (`SPI3` on GPIO 21..24, `EINT 0` on GPIO 0, `reset-gpio` = GPIO 178; **never** toggle `lcd-reset-gpio` = GPIO 45)
  - Kernel driver implemented in `new-files/kernel-mediatek-common/iokit/Kernel/arm/hid/NT36525B.cpp` (bit-bang SPI mode 0, EINT 0 + polling fallback, USB `nvt` bring-up commands)
  - Stock `FW_NF_NT36525B_HLT.bin` (loaded dynamically over USB, not in git) passes **6/6 MPEG-2 CRC32** checks and boots to **`0xA3` (`RESET_STATE_NORMAL_RUN`)** with matching `r_ilm=a9f33c80`, `r_dlm=64d8ece9`, `fwi=05,fa`
  - **Current blocker:** XDATA reads switch to `0xFE` shortly after `0xA3` while SPI page reg `0x7F` keeps working; latest `NT36525B.cpp` diagnostics (`nvt hw_dl [ae] [crc]`, `nvt watch [MS]`, `nvt cmd HEX`, `nvt fwinfo`, 79-byte reads matching stock `0xa22050`) compiled cleanly (`kernel` SHA-256 `ce7ba3cf...`) and are ready to flash & test.

## Upstream Base Commits

| Repo | Base Commit | Patch |
| --- | --- | --- |
| `open-mapple/xnu_kernel_mediatek-common` | `7bcdd75eb539a5a6ccb8b7992ea0049062a005f7` | [`patches/kernel-mediatek-common.patch`](patches/kernel-mediatek-common.patch) |
| `open-mapple/mapple_build` | `33366bc83038e7c2edb37cd669444f9345259cbd` | [`patches/build-mapple.patch`](patches/build-mapple.patch) |
| `open-mapple/mapple_loader` | `6aafe4179883e87d487175086f3541d36d32e8d0` | [`patches/mapple-loader.patch`](patches/mapple-loader.patch) |

New untracked files added on top of those repos live under `new-files/`. The device tree/config lives in `device/xnu_device_oppo_a31/` and the MT6765 SoC support files live in `soc/xnu_kernel_mediatek_mt6765/`.

## Repository Layout

- `PROGRESS.md` — detailed milestone log and next steps
- `patches/` — git diffs against upstream repos (`mapple-loader.patch` generated with `--ignore-cr-at-eol`)
- `new-files/` — newly added files for `kernel/mediatek/common`, `build/mapple`, and `mapple/loader`
- `device/xnu_device_oppo_a31/` — device config, boot args, and ADT generator
- `soc/xnu_kernel_mediatek_mt6765/` — MT6765 SoC notes and source files
- `scripts/` — local activation, root-image build, and bring-up scripts
