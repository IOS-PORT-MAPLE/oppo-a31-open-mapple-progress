/*
 * Read-only polled MediaTek MSDC0 (eMMC 5.1) + GPT reader for MT6765 (Oppo A31).
 * Build flags (same as mapple_loader):
 *   -ffreestanding -nostdlib -fno-builtin -mgeneral-regs-only -mstrict-align
 */
#include "msdc_emmc.h"

static inline uint32_t msdc_rd(uint32_t off)
{
    return *(volatile uint32_t *)(MT6765_MSDC0_BASE + off);
}

static inline void msdc_wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(MT6765_MSDC0_BASE + off) = val;
}

static inline uint64_t arch_ticks(void)
{
    uint64_t v;
    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(v));
    return v;
}

static inline uint64_t arch_freq(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return v ? v : 13000000ULL;
}

static int wait_sdc_idle(uint64_t deadline)
{
    while (msdc_rd(SDC_STS) & (SDC_STS_SDCBUSY | SDC_STS_CMDBUSY)) {
        if (arch_ticks() > deadline)
            return -1;
    }
    return 0;
}

static void msdc_clear_fifo(void)
{
    uint64_t deadline = arch_ticks() + arch_freq() / 10;
    msdc_wr(MSDC_FIFOCS, msdc_rd(MSDC_FIFOCS) | MSDC_FIFOCS_CLR);
    while ((msdc_rd(MSDC_FIFOCS) & MSDC_FIFOCS_CLR) && arch_ticks() <= deadline) {
    }
}

/*
 * Read one 512-byte sector via CMD17 in PIO mode.
 * Returns 0 on success, negative on timeout/CRC/state error.
 * Saves and restores MSDC_CFG_PIO so LK/later drivers see the prior mode bit.
 */
int msdc_read_sector(uint32_t lba, uint8_t *out_512)
{
    uint64_t deadline = arch_ticks() + arch_freq(); /* 1 s */
    uint32_t orig_cfg = msdc_rd(MSDC_CFG);
    uint32_t cmd_reg;
    uint32_t ints;
    uint32_t words_read = 0;
    int rc = 0;

    if (!out_512)
        return -1;
    if (wait_sdc_idle(deadline))
        return -2;

    msdc_wr(MSDC_CFG, orig_cfg | MSDC_CFG_PIO);
    msdc_clear_fifo();
    msdc_wr(MSDC_INT, msdc_rd(MSDC_INT)); /* W1C stale status */
    msdc_wr(SDC_BLK_NUM, 1);

    cmd_reg = MMC_CMD_READ_SINGLE |
              SDC_CMD_RSP_R1 |
              SDC_CMD_DTYPE_SINGLE |
              SDC_CMD_BLKLEN(MSDC_SECTOR_SIZE);

    msdc_wr(SDC_ARG, lba);
    __asm__ volatile("dsb sy" ::: "memory");
    msdc_wr(SDC_CMD, cmd_reg);

    /* Wait for CMD17 response */
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_CMD_ERR) {
            rc = -3;
            goto out;
        }
        if (ints & MSDC_INT_CMDRDY)
            break;
        if (arch_ticks() > deadline) {
            rc = -4;
            goto out;
        }
    }

    /* Check R1 status for card errors (bits 31:19 excluding non-error flags) */
    if (msdc_rd(SDC_RESP0) & 0xfdf98000u) {
        rc = -5;
        goto out;
    }

    /* Drain 128 x 32-bit words (512 bytes) from RX FIFO */
    while (words_read < (MSDC_SECTOR_SIZE / 4u)) {
        uint32_t rxcnt = msdc_rd(MSDC_FIFOCS) & MSDC_FIFOCS_RXCNT;
        while (rxcnt >= 4u && words_read < (MSDC_SECTOR_SIZE / 4u)) {
            uint32_t w = msdc_rd(MSDC_RXDATA);
            uint32_t off = words_read * 4u;
            /* Strict-alignment byte store (safe with MMU off) */
            out_512[off + 0] = (uint8_t)(w & 0xffu);
            out_512[off + 1] = (uint8_t)((w >> 8) & 0xffu);
            out_512[off + 2] = (uint8_t)((w >> 16) & 0xffu);
            out_512[off + 3] = (uint8_t)((w >> 24) & 0xffu);
            words_read++;
            rxcnt -= 4u;
        }
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_DAT_ERR) {
            rc = -6;
            goto out;
        }
        if (arch_ticks() > deadline) {
            rc = -7;
            goto out;
        }
    }

    /* Wait for transfer complete */
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_DAT_ERR) {
            rc = -8;
            goto out;
        }
        if (ints & MSDC_INT_XFER_COMPL)
            break;
        if (arch_ticks() > deadline) {
            rc = -9;
            goto out;
        }
    }

out:
    msdc_wr(MSDC_INT, msdc_rd(MSDC_INT));
    msdc_wr(MSDC_CFG, orig_cfg);
    return rc;
}

int msdc_read_sectors(uint32_t lba, uint32_t count, uint8_t *out)
{
    if (!out || (count && count - 1 > UINT32_MAX - lba))
        return -1;
    for (uint32_t i = 0; i < count; i++) {
        int rc = msdc_read_sector(lba + i, out + ((uint64_t)i * MSDC_SECTOR_SIZE));
        if (rc)
            return rc;
    }
    return 0;
}

