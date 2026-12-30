# Oppo A31 (`CPH2015` / `MT6765V/CB`) — Live Bring-Up Brief

Collected read-only from the live running Droidian (`Linux 4.9.117 aarch64`) phone on
`2026-12-28`. All serial numbers and partition GUIDs are **omitted**.
Raw private dumps live strictly outside git at `C:\Users\Unrealmac\oppo-a31-private-dump\`.

## Identity & Memory
- **Model (live DT):** `MT6765V/CB` (`mediatek,MT6765`)
- **Board:** `board_id=243`, `fingerprint=silead`, `lcd_bias_id=51`, `lcm_ic_name=nt36525b_hdp_dsi_vdo_hlt_al2350`
- **RAM:** **6 GiB** (`0x40000000..0x1c0000000`; `MemTotal: 5878880 kB`)
- **Top contiguous free range:** `0xc0000000..0x1bfffefff` (~4.00 GiB minus 4 KiB `mblock-2-dramc-rk1` at `0x1bffff000`)
- **Fixed holes (all verified from live `/reserved-memory` + `/proc/iomem`):**
  - `0x47c80000..0x47c90000` `ram_console` (64 KiB)
  - `0x47c90000..0x47d70000` `pstore/ramoops` (896 KiB)
  - `0x47d70000..0x47d80000` `minirdump` (64 KiB)
  - `0x47d80000..0x47dd0000` `mblock-4-atf-reserved` (320 KiB)
  - `0x72000000..0x72170000` `mblock-13-md_smem_ncache`
  - `0x77ff0000..0x78000000` `mblock-9-SPM-reserved`
  - `0x78000000..0x79600000` `mblock-14-ccci`
  - `0x7b2b0000..0x7c2c0000` `mblock-7-framebuffer` (16.06 MiB)
  - `0x7c2c0000..0x7ff00000` `mblock-6-tee-reserved`
  - `0x7ff00000..0x7ffc0000` `mblock-5-SSPM-reserved`
  - `0x7ffc0000..0x80000000` `mblock-3-log_store`
  - `0x8f000000..0x8f300000` runtime hole (`/proc/iomem`)
  - `0x9f8f0000..0x9fe00000` runtime hole (`/proc/iomem`)
  - `0x9fe00000..0x9ff80000` `mblock-10-SCP-reserved`
  - `0xae000000..0xbe000000` `mblock-12-ccci` (256 MiB)
  - `0xbe000000..0xbe300000` `AXI-BUS` (CONNSYS runtime pool)
  - `0xbf000000..0xbf400000` runtime hole (`/proc/iomem`)
  - `0xbff60000..0xbff70000` `mblock-11-ccci_tag_mem`
  - `0xbff70000..0xbfff0000` `mblock-8-atf-ramdump-memory`
  - `0xbffff000..0xc0000000` `mblock-1-dramc-rk0` (4 KiB)
  - `0x1bffff000..0x1c0000000` `mblock-2-dramc-rk1` (4 KiB)

## Storage & GPT (`mmcblk0`, eMMC 5.1, 512 B sectors)
- **Controller:** `msdc@11230000` (`SPI 79`, level, `bus-width=8`, `HS400`, `bootable`)
- **Total size:** `122,142,720` KiB (~128 GB nominal; `last_lba = 244,285,406`)
- **Key partitions:**
  - `p28 lk`: 5.00 MiB (`lba 1224704..1234943`)
  - `p29 lk2`: 5.00 MiB (`lba 1234944..1245183`)
  - `p30 boot`: 32.00 MiB (`lba 1245184..1310719`)
  - `p31 logo`: 16.00 MiB
  - `p32 dtbo`: 16.00 MiB
  - `p36 vendor`: 1120.00 MiB
  - `p37 system`: 6144.00 MiB
  - `p38 vbmeta`: 8.00 MiB
  - `p40 userdata`: **110,572.98 MiB (~108.0 GiB)** — plenty of space for a 22 GiB or 27 GiB `xnusys` carve!

## Verified Peripherals & Open Mapple Reuse Report
| Area | Live Phone Finding | Matches Open Mapple? |
| --- | --- | --- |
| Display / FB | `0x7b2b0000`, `720×1600`, stride `736 px / 2944 B`, `736×4800` triple-buf | **Reuse** (`mtkdbg.h` constants updated in `mtkdbg_mt6765.h`) |
| `ramoops` | `ram_console @ 0x47c80000`, `pstore @ 0x47c90000` (896 KiB) | **Reuse** (`mtkdbg_mt6765.h`) |
| `GICv3` / Timer | `GICD=0x0c000000`, `GICR=0x0c100000`, PPI `29/30` | **Reuse** (`mediatek-common`) |
| `EINT` / `PWRAP` | `pinctrl@1000b000` SPI `171`, `pwrap@1000d000` SPI `179`, PMIC `EINT 144` | **Reuse** (verify MT6357 regs) |
| Keys | `kp@10010000` SPI `180` (edge), vol-down `EINT 94` (edge), MT6357 PMIC `EINT 144` (level) | **Config change** in `adt.py` |
| **Wi-Fi / BT** | **`MT6631`** (`soc1_0_*_hdr.bin`, `mt6631_fm_v1_*.bin`, `/dev/stpwmt`, `/dev/wmtWifi`) | **HUGE WIN: same chip family as `spaced`'s `MT6631WLAN.cpp`!** |
| Torch / SubPMIC | `MT6370` (`subpmic_pmu@34` on `i2c5@11016000`, SPI `130`, plus `bq25601@6B`, `usb_type_c@4E`) | **Likely reusable** (same bus/addr as `spaced`) |
| Speaker Amp | `speaker_amp@34` on `i2c3@1100f000` (SPI `87`, `sm5109@3E`, `rt9465@4B`) | **New/verify** chip ID |
| **Touch** | `novatek,nf_nt36525b` on `spi@11013000` (SPI `129`, 9.6 MHz), `EINT 0` (GPIO 0), `reset=178`, `lcd-reset=45`, no-flash | **New driver** (`mtknvt.h` drafted) |
| **Storage** | eMMC 5.1 `msdc@11230000` (SPI `79`, HS400, 512 B blocks) | **New driver** (`msdc_emmc.c` drafted) |
| **GPU** | PowerVR GE8320 (`rgx.fw`, `mfg_doma@13000000`) | **Unsupported** (`gpu	none` CPU CoreUI) |
| CPUs / Thermal | 4× A53 (2.301 GHz) + 4× A53 (1.800 GHz), 23 thermal zones | **New SoC layer** (`mt6765_soc.py`) |

## Still Needed Before First Flash
1. **macOS + Xcode host** to compile XNU kernel, `mtkloader.bin` (`font8x16.h`), and iOS root image.
2. **Full BROM backup** (`boot`, `lk`, `lk2`, `dtbo`, `vbmeta`, `preloader`, `nvram`, `nvdata`, `persist`, `seccfg`, GPT).
3. Wire `msdc_emmc.c` into `mapple_loader` (`mtkloader.c` / `shim/bootrec.c`) and write XNU `bsd/dev/mtk_msdc.c`.
4. Read exact `CNTFRQ_EL0` (usually 13 MHz on MT6765; Crystal audio requires clock patch if != 24 MHz).
5. Confirm `speaker_amp@34` exact chip model and `pstore` console zone offset (`mrdump_cb=0x10e800,0x1400`).
