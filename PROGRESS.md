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
7. Updated `NT36525B.cpp` (compiled cleanly, not yet flashed):
   - Raised `NVT_POINT_LEN` to `0x4f` (79 bytes) and added `0xFD`/`0xFE`/`0x77` filtering + `wdt` counter in `readReport()`.
   - Added `readBytesNoPage()` and `hostCmd()` (`0x21c50` write + poll).
   - Updated `nvt hw_dl [ae] [crc]` to wait 20 ms, stay on page `0x21c00`, skip `0x3f1xx` reads on success, and **not** auto-enable `EINT 0`.
   - Added `nvt watch [MS]`, `nvt cmd HEX`, and `nvt fwinfo`.
   - Latest build: `kernel` SHA-256 `ce7ba3cfa608d9ec4bab0bb49f42a791cc47743f2e032ff4af0b934a5a390f39`, `boot-xnu.img` SHA-256 `21c0e7f24494eac39cfb402be0d2e15bba034454252e9791a80d1f2f24295ea0`.

### Open Issue
- Right after hitting `0xA3 / fwi=05,fa / i1`, XDATA reads (`0x21c00`, `0x21c60`, `0x1f64e`, `0x3f000`) switch to `0xFE` while SPI page register `0x7F` continues to respond accurately.

### Next Steps
1. Verify 0 LSE instructions on the new kernel, repack `boot-xnu-diag.img`, and flash via fastboot.
2. Stream firmware over USB, run `nvt hw_dl` + `nvt watch 1500` (IRQ off, staying on `0x21c00`), and test `nvt cmd 66` / `nvt hw_dl ae` if needed.
3. Confirm whether synthetic `nvt swipe` moves/dismisses the Lock Screen.
4. Once `0xA3` stays stable and real touch events arrive, enable `EINT 0` (or polling), auto-load firmware after root mount (keeping vendor firmware out of git), and clean up debug logs.
5. Follow-up polish: stop `nanotimekitcompaniond` respawn loop, add Lock/Home wallpapers, test `cpus=8`, update `boot-xnu.img` + `SHA256SUMS`.
