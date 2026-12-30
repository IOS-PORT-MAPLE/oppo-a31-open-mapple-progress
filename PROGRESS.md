# Progress Log — OPPO A31 (`CPH2015` / `MT6765`)

## Working & Verified Live

- **iOS 16.7.16 (`20H392`) Lock Screen** renders cleanly (`4:21`, `720×1600` letterboxed, `mp_fb_letterbox=1`, `mp_fb_noconsole=1`)
- **SMP:** 4/4 Cortex-A53 cores running (`cpus=4`, `MAPPLE_SMP_MAX_CPUS 8`)
- **Storage:** MSDC0 eMMC with `CMD18` multi-block reads (zero errors); `msdc_write_sector()` bounds-checked to `xnusys` (`210608128..244162559`) and gated on `mp_emmcrw=1`
- **USB link:** Mapple USB Link (`1209:0002`, 480 Mbps) live with `touch`, `nvt`, and read-only `emmc` commands
- **Migration / SpringBoard:** `com.apple.migration.plist` (`LastSystemVersion = "20H392"`) and fixed `SpringBoard.plist` feature flags

## Active Milestone: `i4` — Touchscreen (`novatek,nf_nt36525b`, HLT no-flash)

### Completed
1. Identified panel/touch IC from `live.dts` (`lcm_ic_name=nt36525b_hdp_dsi_vdo_hlt_al2350` → Novatek `NF_NT36525B` HLT).
2. Verified live `GPIO_MODE`: `SPI3` on GPIO 21..24 (`MI=21`, `CSB=22`, `MO=23`, `CLK=24`), `EINT 0` on GPIO 0, touch `reset-gpio` = GPIO 178 (`GPIO 45` = `lcd-reset-gpio`, **do not toggle** while display is on).
3. Extracted stock firmware from `vendor` ext4 partition (handling sparse zero holes) to local private storage (not committed): `118,992 B`, skipping `0x50`-byte `FwUp` header yields **6/6 exact MPEG-2 CRC32** sections (`ILM`, `table0`, `table1`, `DLM`, `OVL1`, `OVL0`).
4. Implemented `NT36525B.cpp` kernel driver (`MappleHIDTouch` subclass, 720×1600, 10 fingers, bit-bang SPI mode 0 MSB-first, EINT 0 + polling fallback, `nvt` USB commands).
5. Disassembled OPPO A31 stock `nvt_ts` driver from `boot-stock.img`:
   - `Download_Firmware_HW_CRC` (`0xa25ca4..0xa264d4`) writes `0x21c50 = 0xae` at `0xa25f04` before `BOOT_RDY = 1`, waits ~20 ms (`0xa25fdc`), sets page back to `0x21c00`, and **skips** `0x3f133`/`0x3f120`/`0x3f124` on success (`0xa26024` → `0xa262b8`).
   - `0xa2678c` writes `0x21c50 = 0x66` (`switch FreqHopEnDis`) and polls `0x21c50 == 0x00` (35 ms × 20) after `0xA3`.
   - `nvt_ts_work_func` (`0xa22008..0xa2212c`) reads `0x4f` (79) bytes without rewriting the page register and filters `0xFD`/`0xFE`/`0x77` reset frames.
6. **Verified live:** firmware boots to **`0xA3` (`RESET_STATE_NORMAL_RUN`)**:
   ```
   nvt hw_dl: st=0xa3 (READY) crc=0x4 r_ilm=a9f33c80 r_dlm=64d8ece9 fwi=05,fa
     hist: 5ms:a0/77/i0 15ms:a1/77/i0 30ms:a1/77/i0 50ms:a1/77/i0 80ms:a1/77/i0 130ms:a1/77/i0 230ms:a1/77/i0 430ms:a3/ff/i1
   ```
7. Updated `NT36525B.cpp`, verified **0 LSE instructions**, repacked `boot-xnu-diag.img` (`17,147,904 B`, SHA-256 `d3d9439cef9aabbfa2b7bb0a8c846a7a00212a0bd0c707ff420c2a77e4c41c35`), and flashed live:
   - `kernel` SHA-256 `ce7ba3cfa608d9ec4bab0bb49f42a791cc47743f2e032ff4af0b934a5a390f39`
   - Confirmed exact chip ID trim at `0x1f64e`: `0b 00 00 25 65 03` (`NT36525B`).
   - Confirmed stock whole-file FW checksum at `raw[0x1cffc]`: `0xff8f375e` (exact match).
   - Verified **0 / 14,652** SRAM readback diffs across `table0` (3,778 B), `table1` (3,426 B), `OVL1` (5,120 B), `OVL0` (2,048 B), and `DLM` (280 B), plus exact `ILM` HW CRC `0xa9f33c80`.
   - Caught exact millisecond-level transition with `hc=0x00`, IRQ off, no page switch:
     - `0 ms`: `st=a0` (`a006ff0e`), `fwi=05fa`, `evt=7777777777777777`
     - `25..242 ms`: `st=a1` (`08 -> 0b -> 0c -> 0d`), `evt=777777777777ff77`
     - `251 ms`: `st=a2` (`0e`) → `264..284 ms`: `st=a3` (`a30eff0e`), `INT` goes HIGH, `evt=ff7777777777ff77`
     - `521..544 ms`: flips to `0xFD -> 0xFE` across all XDATA reads (caught mid-transition `st=a3 hc=fdfd fwi=fefe` at `521 ms`), and `INT` toggles at ~33 Hz (`10..20 ms` half-period alias).
   - Confirmed firmware genuinely executes host commands during `0xA3`:
     - `0x21c50 = 0x22` → replies `0x21c51 = 0xA1` (passes stock `nvt_check_fw_status` `0xa21470`)
     - `0x21c50 = 0x66`, `0x13` (sets `evt=00ffffff`), `0xAE`, `0x11` → all cleared `hc` to `0x00`
   - Ruled out all host-side triggers for `0xFD -> 0xFE` at ~530 ms:
     - **1000 ms total SPI silence** after `BOOT_RDY=1` still ends in `0xFE` (purely internal to `NT36525B`).
     - `GPIO 178 = 1` (`RST=1`) identical (`520 ms: fe`). Also note `GPIO 178` does not clear `0xFE`.
     - `BLD_CRC_EN` bit 7 = `0` (`0x3f30e = 0x41`) still ends in `0xFE` at `1000 ms`.
     - `0x3f0fe = 0xaa` before `0x69` still hits `0xFE` at `531 ms`.
     - All post-`0xA3` host commands (`0x22`, `0x66`, `0x13`, `0xAE`, `0x11`) still hit `0xFE` at `521..544 ms`.
   - With `hc=0xAE` at `t=0` (matching stock `0xa25f04` `nvt_fw_crc_enable`): stays at `0x9F` (`crc=0x4`, `r_ilm=a9f33c80`, `r_dlm` changes every run, `fwi=00,00`, `evt=7777...`) and **never** hits `0xFE`.

### Open Issue
- `hc=0x00` reliably boots to `0xA3` and handles commands, then transitions `0xFD -> 0xFE` purely internally at `520..544 ms`.
- `hc=0xAE` at `t=0` (stock `0xa25f04`) stays at `0x9F` without hitting `0xFE` and mutates `0x3f104`/`0x3f124` every run instead of advancing to `>= 0xA0`.

### Next Steps
1. Investigate why `hc=0xAE` at `t=0` stops at `0x9F` and randomizes `0x3f104`/`0x3f124` instead of advancing to `>= 0xA0`.
2. Check whether `OVL0`/`OVL1` load timing, `SPI3` pin states/pulls, or a TDDI/display condition (`nt36525b_hdp_dsi_vdo_hlt_al2350`) triggers the ~530 ms `0xFD -> 0xFE` reset.
3. Confirm visually whether synthetic `nvt swipe` moved/dismissed the Lock Screen, and whether the display flickers around `520 ms` during `nvt hw_dl`.
4. Once `0xA3` stays stable and real touch events arrive, enable `EINT 0` (or polling), auto-load firmware after root mount (keeping vendor firmware out of git), and clean up debug logs.
5. Follow-up polish: stop `nanotimekitcompaniond` respawn loop, add Lock/Home wallpapers, test `cpus=8`, update `boot-xnu.img` + `SHA256SUMS`.
