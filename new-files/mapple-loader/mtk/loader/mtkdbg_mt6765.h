/*
 * MT6765 (Oppo A31 / CPH2015) SoC overrides for mapple_loader/mtk/loader/mtkdbg.h
 * and mtkloader.c. All addresses verified live from Droidian /sys/firmware/fdt,
 * /proc/iomem, /chosen/atag,videolfb, and /sys/class/graphics/fb0.
 */
#ifndef MTKDBG_MT6765_H
#define MTKDBG_MT6765_H

#ifdef SOC_MT6765

/* XNU contiguous RAM window inside the 6 GiB DRAM (0x40000000..0x1c0000000).
 * Top bank is 0xc0000000..0x1bfffefff; dramc-rk1 occupies 0x1bffff000..0x1c0000000. */
#define XNU_PHYS_BASE           0xc0000000ULL
#define XNU_MEM_SIZE            0xfe000000ULL   /* 0x1be000000 - 0xc0000000 */
#define DRAM_END_GB             7

/* ramoops / pstore (live DTB: ram_console@0x47c80000, pstore@0x47c90000 size 0xe0000,
 * minirdump@0x47d70000). Adjust console offset if Android ramoops uses dump records first. */
#define RAM_CONSOLE_BASE        0x47c80000ULL
#define RAM_CONSOLE_SIZE        0x00010000u
#define RAMOOPS_BASE            0x47c90000ULL
#define RAMOOPS_SIZE            0x000e0000u
#define RAMOOPS_CONSOLE         0x47c90000ULL
#define RAMOOPS_CONSOLE_SIZE    0x00040000u

/* Watchdog (MediaTek TOPRGU) */
#define TOPRGU_BASE             0x10007000ULL
#define TOPRGU_MODE             (TOPRGU_BASE + 0x00)
#define TOPRGU_LENGTH           (TOPRGU_BASE + 0x04)
#define TOPRGU_RESTART          (TOPRGU_BASE + 0x08)
#define TOPRGU_SWRST            (TOPRGU_BASE + 0x14)
#define TOPRGU_MODE_KEY         0x22000000u
#define TOPRGU_RESTART_KEY      0x1971u
#define TOPRGU_SWRST_KEY        0x1209u

/* Live LK framebuffer (mblock-7-framebuffer: 0x7b2b0000..0x7c2c0000, triple-buffered 736x4800) */
#define LK_FB_BASE              0x7b2b0000ULL
#define LK_FB_SIZE              0x01010000ULL
#define LK_FB_PITCH             2944u           /* ALIGN_TO_32(720) * 4 */
#define LK_FB_PITCH_MAX         4096u
#define PANEL_W                 720u
#define PANEL_H                 1600u
#define OVL_FB_LAYER            0
#define OVL0_BASE               0x1400b000ULL   /* live.dts: disp_ovl0@1400b000 */

/* eMMC 5.1 MSDC0 (no UFSHCI on MT6765) */
#define MSDC0_BASE              0x11230000ULL
#define SPI3_BASE               0x11013000ULL
#define GPIO_BASE               0x10005000ULL
#define INFRACFG_AO_BASE        0x10001000ULL

/* All 8 cores are Cortex-A53: cluster 0 (0..3) up to 2.301 GHz, cluster 1 (4..7) up to 1.8 GHz */
#define MT6765_BIG_CLUSTER_FIRST { 0, 1, 2, 3, 4, 5, 6, 7 }

#endif /* SOC_MT6765 */
#endif /* MTKDBG_MT6765_H */
