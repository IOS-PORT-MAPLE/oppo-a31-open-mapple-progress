/*
 * Novatek NF_NT36525B (no-flash, HLT panel) hardware constants & register map
 * for Oppo A31 (CPH2015 / MT6765V/CB).
 *
 * Verified live against /sys/firmware/fdt (novatek@0 on spi@11013000) and
 * /proc/interrupts, plus the working register layout from oppo-a31-woa/mtk_nvt_touch.
 * Replaces Open Mapple's ILI7807S (SPI4) header on this device.
 *
 * Vendor firmware (nvt_hlt.bin / FW_NF_NT36525B_HLT.bin) is NEVER stored in git.
 */
#ifndef MTKNVT_H
#define MTKNVT_H

#include <stdint.h>

/* Physical MMIO bases (verified live) */
#define NVT_SPI3_BASE           0x11013000UL
#define NVT_GPIO_BASE           0x10005000UL
#define NVT_INFRA_AO_BASE       0x10001000UL
#define NVT_SPI_MAX_HZ          9600000u

/* Pins & interrupts (verified live from /sys/firmware/fdt + /proc/interrupts) */
#define NVT_SPI_GIC_SPI         129u
#define NVT_EINT_NUM            0u      /* GPIO 0, edge falling */
#define NVT_RESET_GPIO          178u
#define NVT_LCD_RESET_GPIO      45u
#define NVT_PANEL_W             720u
#define NVT_PANEL_H             1600u
#define NVT_MAX_CONTACTS        10u

/* MT6765 SPI3 registers (drivers/spi/spi-mt65xx.c, enhance_timing=true) */
#define MTK_SPI_CFG0_REG        0x00u
#define MTK_SPI_CFG1_REG        0x04u
#define MTK_SPI_TX_DATA_REG     0x10u
#define MTK_SPI_RX_DATA_REG     0x14u
#define MTK_SPI_CMD_REG         0x18u
#define MTK_SPI_STATUS0_REG     0x1cu
#define MTK_SPI_PAD_SEL_REG     0x24u
#define MTK_SPI_CFG2_REG        0x28u

/* MT6765 INFRACFG_AO SPI3 clock gate clear (bit 10) */
#define INFRA_IFR4_CG_CLR       0x0a8u
#define INFRA_CLK_IFR_SPI3_BIT  (1u << 10)

/* Novatek NT36525B no-flash memory map (NT36672A_memory_map) */
#define NVT_EVENT_BUF_ADDR      0x21c00u
#define NVT_SWRST_N8_ADDR       0x3f0feu
#define NVT_ILM_GCRC_ADDR       0x3f100u
#define NVT_DLM_GCRC_ADDR       0x3f104u
#define NVT_BOOT_RDY_ADDR       0x3f10du
#define NVT_ILM_LEN_ADDR        0x3f118u
#define NVT_ILM_DES_ADDR        0x3f128u
#define NVT_DLM_DES_ADDR        0x3f12cu
#define NVT_DLM_LEN_ADDR        0x3f130u
#define NVT_BLD_CRC_FLAG_ADDR   0x3f133u
#define NVT_BLD_CRC_EN_ADDR     0x3f30eu

/* Host-download packet magic written into payload/tail item (distinct from ILIFW) */
#define NVT_FW_MAGIC            0x5746564eu /* "NVFW" */

#endif /* MTKNVT_H */
