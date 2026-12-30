# MT6765 (Oppo A31 / CPH2015) Verified Base DTB Facts & Driver Gaps

All values below were extracted read-only from the stock `boot.img` header and
its appended base DTB (`extracted_0.dtb`). Runtime-populated fields (`/memory`
full size, dynamic reserved pools, `atag,videolfb`) must still be confirmed
from live `/sys/firmware/fdt` and `/proc/iomem`.

## Core Platform & Boot

| Component | Value | Notes |
| --- | --- | --- |
| Compatible | `mediatek,MT6765` | `androidboot.hardware=mt6765` |
| CPUs | `0x000..0x003` Cortex-A53 @ 2.301 GHz; `0x100..0x103` Cortex-A53 @ 1.800 GHz | `enable-method = "psci"` |
| `boot.img` | `header_version=1`, `pagesize=2048`, `kaddr=0x40080000`, `raddr=0x51b00000`, `saddr=0x40f78000`, `taddr=0x47880000` | Android 9.0.0 base header |
| `GICv3` | `GICD=0x0c000000/0x40000`, `GICR=0x0c100000/0x200000`, `GICC=0x0c400000/0x40000` | `arm,gic-v3` |
| `sys_timer` | `0x10017000/0x1000` | Confirm arch timer `CNTFRQ_EL0` on live phone (Crystal audio needs 24 MHz patch if != 24 MHz) |
| `UART0` / `UART1` | `0x11002000/0x1000`, `0x11003000/0x1000` | `console=ttyS0,921600n1` |
| `ram_console` | `0x47c80000..0x47c90000` (64 KiB) | Fixed in DTB |
| `pstore` / `ramoops` | `0x47c90000..0x47d70000` (896 KiB) | Target for `mtkloader` Step 1 log |
| `minirdump` | `0x47d70000..0x47d80000` (64 KiB) | Fixed in DTB |
| Dynamic pools | `sspm_share` (0x510000), `scp_share` (0x300000), `consys` (0x400000), `wifi` (0x300000) | Exact addresses come from live `/proc/iomem` |

## Peripherals

| Block | Base / Size | IRQ (SPI) | Notes |
| --- | --- | --- | --- |
| `topckgen` | `0x10000000/0x1000` | — | Clock mux |
| `infracfg_ao` | `0x10001000/0x1000` | 147 | `CLK_IFR_SPI3` clear bit 10 at `+0x0A8` |
| `gpio` | `0x10005000/0x1000` | — | `mediatek,gpio` |
| `scpsys` | `0x10001000`, `0x10006000`, `0x14002000` | — | Power domains |
| `pinctrl` / `EINT` | `0x1000b000/0x1000` | 171 (level high) | `mediatek,mt6765-pinctrl` |
| `apmixed` | `0x1000c000/0x1000` | — | PLLs |
| `pwrap` | `0x1000d000/0x1000` | 179 (level high) | PMIC: `mt6357` (verify key EINT) |
| `msdc0` (eMMC) | `0x11230000/0x10000` | — | `status=okay`, primary boot/user storage |
| `msdc1` (SD) | `0x11240000/0x10000` | — | `status=okay` |
| `spi3` (Touch) | `0x11013000/0x1000` | 129 | Novatek `NF_NT36525B` (no-flash; BOE/DJN/HLT) |
| `consys` | `0x18002000/0x1000` | 267, 269 | `mediatek,mt6765-consys` |
| `mfg_doma` (GPU) | `0x13000000/0x80000` | 259 | PowerVR GE8320 (unsupported; use `gpu=none`) |
| `mfg_cfg` | `0x13ffe000/0x1000` | — | `mediatek,mfgcfg` |
| `flashlights_mt6370` | I2C PMU (`mt6370_pmu_fled1/2`, `bled`) | — | Verify I2C bus/addr on live phone |

## Required New Drivers (vs `xnu_kernel_mediatek_mt6781`)

1. **eMMC (`MSDC0` at `0x11230000`) polled block driver** — required in all 3 places:
   - `mtkloader` (`mtk/loader/`): read HFS+ root headers & tail area from `mmcblk0` GPT partition `xnusys`
   - `shim/bootrec.c`: polled single-block read of boot-args record in last MiB
   - kernel (`bsd/dev/mtk_msdc.c` or equivalent exposing `ufsroot0`-compatible / `emmcroot0` disk)
2. **Novatek `NF_NT36525B` (no-flash) touch driver** — firmware sent via SPI3 (`0x11013000`) by `mtkloader`, polled/EINT event reports in XNU IOKit HID driver. Reference register map & protocol already verified on Oppo A31 in `../oppo-a31-woa/mtk_nvt_touch/mtk_nvt_touch.c`.
3. **MT6765 SoC overlay** — `board_config_mapple.h`, `tools/soc/mt6765.py`, CPU frequency/thermal (optional after boot), `mt6357` PMIC key/gauge support, `mt6370` backlight/torch (optional).
