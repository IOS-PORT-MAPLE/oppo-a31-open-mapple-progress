# Oppo A31 (CPH2015 / OP4C7D / MT6765V/CB) device tree values for build/mapple/tools/mkadt.py
# Paired with mt6765_soc.py (future build/mapple/tools/soc/mt6765.py).
#
# All hardware addresses, IRQs, EINTs, GPIOs, and framebuffer values below were
# verified directly on the live running Droidian phone (6 GiB RAM, 128 GiB eMMC).
# Zero serials, live DTB, GPT, or vendor firmware blobs are stored in this repository.

# Live /memory is 0x40000000..0x1c0000000 (6 GiB).
# Top bank from /proc/iomem is 0xc0000000..0x1bfffefff (mblock-2-dramc-rk1 sits at 0x1bffff000, 4 KiB).
# Give XNU 0xc0000000 up to the 32 MiB boundary below dramc-rk1: 0xfe000000 B (~3.97 GiB).
RAM = (0xc0000000, 0x1be000000 - 0xc0000000)

# Verified live from /sys/class/graphics/fb0 and /chosen/atag,videolfb:
# mblock-7-framebuffer = 0x7b2b0000..0x7c2c0000 (0x1010000 B, triple-buffered 736x4800),
# visible 720x1600, stride 736 px (2944 B), 32 bpp BGRA, panel nt36525b_hdp_dsi_vdo_hlt_al2350.
FB = dict(base=0x7b2b0000, width=720, height=1600, stride=736 * 4)
FB['size'] = (FB['stride'] * FB['height'] + 0x3fff) & ~0x3fff

# Synthetic chip ID ('OA31' + 1)
ECID = 0x4f41333100000001
PRODUCT_NAME = 'OPPO A31'
DISPLAY_GAMUT = 'sRGB'

# Placeholder serial overwritten by the shim at boot from androidboot.serialno.
ABOUT = dict(serial='MAPPLE0000000000', model='CPH2015', region='', regulatory='CPH2015')

# Exact live reserved holes (from live /reserved-memory + /proc/iomem) for shim/holes.c:
#   0x047c80000..0x047c90000  ram_console       (0x00010000)
#   0x047c90000..0x047d70000  pstore/ramoops    (0x000e0000)
#   0x047d70000..0x047d80000  minirdump         (0x00010000)
#   0x047d80000..0x047dd0000  mblock-4-atf      (0x00050000)
#   0x072000000..0x072170000  mblock-13-md_smem (0x00170000)
#   0x077ff0000..0x078000000  mblock-9-spm      (0x00010000)
#   0x078000000..0x079600000  mblock-14-ccci    (0x01600000)
#   0x07b2b0000..0x07c2c0000  mblock-7-fb       (0x01010000)
#   0x07c2c0000..0x07ff00000  mblock-6-tee      (0x03c40000)
#   0x07ff00000..0x07ffc0000  mblock-5-sspm     (0x000c0000)
#   0x07ffc0000..0x080000000  mblock-3-logstore (0x00040000)
#   0x08f000000..0x08f300000  iomem runtime gap (0x00300000)
#   0x09f8f0000..0x09ff80000  SCP+iomem gap     (0x00690000)
#   0x0ae000000..0x0be000000  mblock-12-ccci    (0x10000000)
#   0x0be000000..0x0be300000  AXI-BUS (CONNSYS) (0x00300000)
#   0x0bf000000..0x0bf400000  iomem runtime gap (0x00400000)
#   0x0bff60000..0x0bfff0000  ccci_tag+atf_dmp  (0x00090000)
#   0x0bffff000..0x0c0000000  mblock-1-dramc0   (0x00001000)
#   0x1bffff000..0x1c0000000  mblock-2-dramc1   (0x00001000)
MEM_HOLES_LOW_HIGH = (
    (0x047c80000, 0x047dd0000),
    (0x072000000, 0x072170000),
    (0x077ff0000, 0x079600000),
    (0x07b2b0000, 0x080000000),
    (0x08f000000, 0x08f300000),
    (0x09f8f0000, 0x09ff80000),
    (0x0ae000000, 0x0be300000),
    (0x0bf000000, 0x0bf400000),
    (0x0bff60000, 0x0c0000000),
    (0x1bffff000, 0x1c0000000),
)


def devices(a, ph, phandle, gic_ph, ecid, flags):
    """/arm-io devices for MT6765V/CB Oppo A31 (all bases/IRQs verified live)."""
    node, cstr, u32, spi, io, wifi_mac = a.node, a.cstr, a.u32, a.spi, a.io, a.wifi_mac
    IRQ_EDGE_RISING, IRQ_EDGE_FALLING, IRQ_LEVEL_HIGH = (
        a.IRQ_EDGE_RISING,
        a.IRQ_EDGE_FALLING,
        a.IRQ_LEVEL_HIGH,
    )
    HID_CSMR_POWER, HID_CSMR_VOLUME_UP, HID_CSMR_VOLUME_DOWN = (
        a.HID_CSMR_POWER,
        a.HID_CSMR_VOLUME_UP,
        a.HID_CSMR_VOLUME_DOWN,
    )
    audio, torch = flags.get('audio', False), flags.get('torch', False)
    eint_ph = next(phandle)
    return [
        # kp@10010000: SPI 180 (0xb4), edge; hw-pwrkey 0x8, hw-rstkey 0x11; vol-down EINT 94.
        node('keypad', [
            ph(),
            ('compatible', cstr('mediatek,mt6765-keypad')),
            ('reg', io(0x10010000, 0x1000)),
            ('interrupt-parent', u32(gic_ph)),
            ('interrupts', spi(180, IRQ_EDGE_FALLING)),
            ('keymap', u32(1, HID_CSMR_VOLUME_DOWN)),
        ]),
        # pinctrl@1000b000: SPI 171 (0xab), level high.
        node('eint', [
            ('AAPL,phandle', u32(eint_ph)),
            ('compatible', cstr('mediatek,mt6765-eint')),
            ('reg', io(0x1000b000, 0x1000)),
            ('interrupt-controller', b''),
            ('#interrupt-cells', u32(2)),
            ('interrupt-parent', u32(gic_ph)),
            ('interrupts', spi(171, IRQ_LEVEL_HIGH)),
        ]),
        # pwrap@1000d000: SPI 179 (0xb3), level high; MT6357 PMIC on EINT 144 (level high).
        node('pwrap', [
            ph(),
            ('compatible', cstr('mediatek,mt6765-pwrap')),
            ('reg', io(0x1000d000, 0x1000)),
        ], [node('pmic', [
            ph(),
            ('compatible', cstr('mediatek,mt6357-pmic')),
            ('interrupt-parent', u32(eint_ph)),
            ('interrupts', u32(144, IRQ_LEVEL_HIGH)),
        ], [node('keys', [
            ph(),
            ('compatible', cstr('mediatek,mt6357-keys')),
            ('keymap', u32(0, HID_CSMR_POWER, 1, HID_CSMR_VOLUME_UP)),
        ])])]),
        node('gpio', [
            ph(),
            ('compatible', cstr('mediatek,mt6765-gpio')),
            ('reg', io(0x10005000, 0x1000)),
        ]),
        # Novatek NF_NT36525B (no-flash) on SPI3 (0x11013000, SPI 129, 9.6 MHz),
        # EINT 0 (GPIO 0, falling edge), reset GPIO 178, lcd-reset GPIO 45.
        node('touch', [
            ph(),
            ('compatible', cstr('novatek,nf_nt36525b')),
            ('reg', io(0x11013000, 0x1000)),
            ('spi-max-frequency', u32(9600000)),
            ('reset-gpio', u32(178)),
            ('lcd-reset-gpio', u32(45)),
            ('interrupt-parent', u32(eint_ph)),
            ('interrupts', u32(0, IRQ_EDGE_FALLING)),
            ('max-x', u32(FB['width'] - 1)),
            ('max-y', u32(FB['height'] - 1)),
            ('panel-size', u32(FB['width'], FB['height'])),
        ]),
        # eMMC 5.1 MSDC0 (0x11230000, SPI 79, level low) - replaces UFS on MT6765.
        node('emmc', [
            ph(),
            ('compatible', cstr('mediatek,mt6765-msdc0')),
            ('reg', io(0x11230000, 0x10000)),
            ('interrupt-parent', u32(gic_ph)),
            ('interrupts', spi(79, 8)),
            ('bus-width', u32(8)),
        ]),
        # CONNSYS MT6631 (same chip family as spaced's MT6631WLAN.cpp).
        node('wlan', [
            ph(),
            ('device_type', cstr('wlan')),
            ('compatible', cstr('mediatek,mt6765-wlan')),
            ('local-mac-address', wifi_mac(ecid)),
            ('wifi-vendor', cstr('Murata')),
        ]),
    ] + ([
        # i2c3@1100f000: SPI 87, dma @ 0x11000300, speaker_amp@34.
        node('i2c3', [
            ph(),
            ('compatible', cstr('mediatek,mt6765-i2c')),
            ('reg', io(0x1100f000, 0x1000) + io(0x11000300, 0x100)),
            ('interrupt-parent', u32(gic_ph)),
            ('interrupts', spi(87, IRQ_LEVEL_HIGH)),
            ('bus-id', u32(3)),
            ('clock-frequency', u32(400000)),
            ('clock-div', u32(5)),
        ]),
    ] if audio else []) + ([
        # i2c5@11016000: SPI 130, dma @ 0x11000580, subpmic_pmu@34 (MT6370).
        node('i2c5', [
            ph(),
            ('compatible', cstr('mediatek,mt6765-i2c')),
            ('reg', io(0x11016000, 0x1000) + io(0x11000580, 0x80)),
            ('interrupt-parent', u32(gic_ph)),
            ('interrupts', spi(130, IRQ_LEVEL_HIGH)),
            ('bus-id', u32(5)),
            ('clock-frequency', u32(400000)),
            ('clock-div', u32(5)),
        ]),
    ] if torch else [])
