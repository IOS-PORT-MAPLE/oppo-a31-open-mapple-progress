/*
 * Read-only polled MediaTek MSDC0 (eMMC 5.1) + GPT reader for MT6765 (Oppo A31).
 *
 * Replaces UFS (shim/ufs.c / bootrec.c) on eMMC-only MT6765 devices.
 * Runs with MMU off (device memory, strict alignment, -mgeneral-regs-only, -fno-builtin).
 * Assumes LK leaves msdc@11230000 powered, clocked, initialized, and the eMMC card in
 * TRAN state (just as bootrec.c assumes LK leaves UFSHCI ready).
 *
 * STRICTLY READ-ONLY: only CMD17 (READ_SINGLE_BLOCK) is issued; zero write commands exist.
 */
#ifndef MSDC_EMMC_H
#define MSDC_EMMC_H

#include <stdint.h>

#define MT6765_MSDC0_BASE   0x11230000UL
#define MSDC_SECTOR_SIZE    512u

/* Register offsets (MediaTek MSDC v3 / kernel-4.9 drivers/mmc/host/mediatek/mt6765/msdc_reg.h) */
#define MSDC_CFG            0x00u
#define MSDC_IOCON          0x04u
#define MSDC_PS             0x08u
#define MSDC_INT            0x0cu
#define MSDC_INTEN          0x10u
#define MSDC_FIFOCS         0x14u
#define MSDC_TXDATA         0x18u
#define MSDC_RXDATA         0x1cu
#define SDC_CFG             0x30u
#define SDC_CMD             0x34u
#define SDC_ARG             0x38u
#define SDC_STS             0x3cu
#define SDC_RESP0           0x40u
#define SDC_RESP1           0x44u
#define SDC_RESP2           0x48u
#define SDC_RESP3           0x4cu
#define SDC_BLK_NUM         0x50u

/* MSDC_CFG bits */
#define MSDC_CFG_MODE       (1u << 0)
#define MSDC_CFG_CKPDN      (1u << 1)
#define MSDC_CFG_RST        (1u << 2)
#define MSDC_CFG_PIO        (1u << 3)

/* MSDC_FIFOCS bits */
#define MSDC_FIFOCS_RXCNT   0x000000ffu
#define MSDC_FIFOCS_TXCNT   0x00ff0000u
#define MSDC_FIFOCS_TXSHIFT 16u
#define MSDC_FIFOCS_CLR     (1u << 31)
#define MSDC_FIFO_SZ        128u

/* MSDC_INT bits */
#define MSDC_INT_CMDRDY     (1u << 8)
#define MSDC_INT_CMDTMO     (1u << 9)
#define MSDC_INT_RSPCRCERR  (1u << 10)
#define MSDC_INT_XFER_COMPL (1u << 12)
#define MSDC_INT_DATTMO     (1u << 14)
#define MSDC_INT_DATCRCERR  (1u << 15)
#define MSDC_INT_CMD_ERR    (MSDC_INT_CMDTMO | MSDC_INT_RSPCRCERR)
#define MSDC_INT_DAT_ERR    (MSDC_INT_DATTMO | MSDC_INT_DATCRCERR)

/* SDC_STS bits */
#define SDC_STS_SDCBUSY     (1u << 0)
#define SDC_STS_CMDBUSY     (1u << 1)

/* SDC_CMD fields */
#define SDC_CMD_RSP_R1      (1u << 7)
#define SDC_CMD_DTYPE_SINGLE (1u << 11)
#define SDC_CMD_DTYPE_MULTI  (2u << 11)
#define SDC_CMD_WR          (1u << 13)
#define SDC_CMD_BLKLEN(n)   (((uint32_t)(n) & 0xfffu) << 16)
#define SDC_CMD_AUTO_CMD12  (1u << 28)

/* High-capacity eMMC (>2 GiB) uses sector addressing for CMD17/CMD18/CMD24. */
#define MMC_CMD_READ_SINGLE   17u
#define MMC_CMD_READ_MULTIPLE 18u
#define MMC_CMD_WRITE_SINGLE  24u

extern int msdc_last_rc;
extern uint32_t msdc_last_words;
extern uint32_t msdc_last_fifocs;
extern uint32_t msdc_last_ms;
extern uint32_t msdc_last_int;
extern uint32_t msdc_last_sts;

void msdc_set_base(uintptr_t mapped_base);
void msdc_set_write_bounds(uint64_t first_lba, uint64_t num_sectors);
void msdc_soft_reset(void);
int msdc_read_sector(uint32_t lba, uint8_t *out_512);
int msdc_read_multi(uint32_t lba, uint32_t count, uint8_t *out);
int msdc_write_sector(uint32_t lba, const uint8_t *in_512);
int msdc_read_sectors(uint32_t lba, uint32_t count, uint8_t *out);
int msdc_find_gpt_part(const char *name, uint64_t *first_lba, uint64_t *num_sectors);

#endif /* MSDC_EMMC_H */
