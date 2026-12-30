# Handoff — Open Mapple iOS Port for Oppo A31 (`CPH2015` / `MT6765V/CB`)

Resume this port on **macOS with Xcode** (`Xcode 15.4` for Sydney / iOS 16.7, or
`Xcode 16.2` + `KDK 15.3` + `Xcode 15.4` for Crystal / iPadOS 18.7).

## What Is Included in This Transfer
1. **`oppo-a31-open-mapple.zip`** (git-safe, zero serials/GUIDs/firmware/phone dumps):
   - `xnu_device_oppo_a31/device.conf` — validated Open Mapple device config (`soc mt6765`, `gpu none`, `payload_max 0x1400000`, `root_size 16g`, `split_size 22`)
   - `xnu_device_oppo_a31/adt.py` — live-verified `RAM` (`0xc0000000`, 3.97 GiB), `FB` (`720×1600 @ 0x7b2b0000`, stride `2944`), all 10 merged memory holes (`MEM_HOLES_LOW_HIGH`), and 9 `/arm-io` nodes
   - `xnu_device_oppo_a31/mt6765_soc.py` — MT6765 SoC constants, GICv3, PPI `29/30`, 8× Cortex-A53, both 16-entry OPP tables
   - `xnu_device_oppo_a31/BRIEF.md` — full live bring-up brief & Open Mapple reuse matrix (pulled read-only from Droidian `Linux 4.9.117`)
   - `xnu_device_oppo_a31/boot-args.txt` & `README.md`
   - `xnu_kernel_mediatek_mt6765/mtkdbg_mt6765.h` — `SOC_MT6765` overrides for `mtkdbg.h` / `mtkloader.c`
   - `xnu_kernel_mediatek_mt6765/msdc_emmc.h` & `msdc_emmc.c` — freestanding polled read-only `MSDC0` (`0x11230000`) `CMD17` + GPT reader
   - `xnu_kernel_mediatek_mt6765/bootrec_msdc.c` — drop-in eMMC replacement for `shim/bootrec.c`
   - `xnu_kernel_mediatek_mt6765/mtknvt.h` — live-verified Novatek `NF_NT36525B` (`SPI3` `0x11013000`, `RST` GPIO 178, `EINT 0`, 9.6 MHz) header
   - `xnu_kernel_mediatek_mt6765/soc_notes.md` & `README.md`
   - `collect_a31_info.sh` — read-only ADB collector script
   - `mapple_device-setup-scripts/` & `mapple_loader/` — cloned upstream repos
2. **`oppo-a31-private-and-session.zip`** (**PRIVATE — do NOT push to git!**):
   - `oppo-a31-private-dump/` — SHA-256 verified live `live.dtb` (160,651 B), `gpt.bin` (17,408 B), `iomem.txt`, `partitions.txt`, `meminfo.txt`, `interrupts.txt`, `cmdline.txt`, `dmesg.txt`, `firmware_list.txt`, `hw_ids.txt`, `live_ids.txt`
   - `transcript.jsonl` & `transcript_full.jsonl` — full previous session transcript

## Key Live-Verified Hardware Facts
- **Variant:** 6 GiB RAM (`0x40000000..0x1c0000000`), 128 GiB eMMC (`userdata` = 108.0 GiB)
- **Top RAM Bank:** `0xc0000000..0x1bfffefff` (clean ~3.97 GiB bank avoiding `mblock-2-dramc-rk1 @ 0x1bffff000`)
- **Same Wi-Fi/BT chip as `spaced`:** `MT6631` (`soc1_0_*_hdr.bin`, `mt6631_fm_v1_*.bin`, `consys@18002000`, IRQs `267/269`)
- **Same torch/sub-PMIC bus & address as `spaced`:** `MT6370` (`5-0034` on `i2c5@11016000`, `SPI 130`)
- **Same PMIC EINT as `spaced`:** `EINT 144` (level high); keypad `kp@10010000` (`SPI 180` edge); vol-down `EINT 94` (edge)
- **Framebuffer:** `0x7b2b0000`, `720×1600`, stride `736 px (2944 B)`, `mblock-7-framebuffer` (`0x1010000` B), panel `nt36525b_hdp_dsi_vdo_hlt_al2350`
- **Ramoops / pstore:** `ram_console @ 0x47c80000` (64 KiB), `pstore @ 0x47c90000` (896 KiB)
- **Storage:** eMMC 5.1 `msdc@11230000` (`SPI 79`, 512 B sectors, NO UFS)
- **GPU:** PowerVR GE8320 (`rgx.fw`, unsupported -> `gpu	none` CPU CoreUI fallback)
- **Touch:** `novatek,nf_nt36525b` on `spi@11013000` (`SPI 129`, 9.6 MHz), `EINT 0` (GPIO 0), `reset-gpio 178`, `lcd-reset-gpio 45`

## Next Steps on macOS
1. Unzip both archives (`oppo-a31-private-dump/` must stay outside git!).
2. Start a new session and ask the agent to read:
   - `oppo-a31-open-mapple/HANDOFF.md`
   - `oppo-a31-open-mapple/xnu_device_oppo_a31/BRIEF.md`
   - `oppo-a31-open-mapple/xnu_device_oppo_a31/device.conf`
   - `oppo-a31-open-mapple/xnu_device_oppo_a31/adt.py`
   - `oppo-a31-open-mapple/xnu_kernel_mediatek_mt6765/`
3. Take a full BROM backup of `boot`, `lk`, `lk2`, `dtbo`, `vbmeta`, `preloader`, `nvram`, `nvdata`, `persist`, and `seccfg` **before** flashing anything.
4. Wire `mtkdbg_mt6765.h` + `msdc_emmc.c` + `bootrec_msdc.c` into `mapple_loader` and compile `mtkloader.bin` (`font8x16.h` generated via `swift` on macOS).
5. Build Open Mapple's `mt6765` XNU SoC overlay, `bsd/dev/mtk_msdc.c` (eMMC root block driver), and `NT36525B` touch driver, then follow the porting guide step-by-step (Step 1 `pstore` log → Step 2 kernel/cores → Step 3 `msdc0` read-only GPT → Step 4 `xnusys` root → Step 5 display → Step 6 keys + touch).
