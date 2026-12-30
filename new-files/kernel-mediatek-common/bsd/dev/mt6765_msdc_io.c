#if defined(ARM64_BOARD_CONFIG_MT6765)
/*
 * Read-only polled MediaTek MSDC0 (eMMC 5.1) + GPT reader for MT6765 (Oppo A31).
 * Build flags (same as mapple_loader):
 *   -ffreestanding -nostdlib -fno-builtin -mgeneral-regs-only -mstrict-align
 */
#include "mt6765_msdc.h"

static uintptr_t msdc_base;
static uint64_t msdc_wr_first;
static uint64_t msdc_wr_count;
int msdc_last_rc;
uint32_t msdc_last_words;
uint32_t msdc_last_fifocs;
uint32_t msdc_last_ms;
uint32_t msdc_last_int;
uint32_t msdc_last_sts;

static inline uint32_t msdc_rd(uint32_t off)
{
    return *(volatile uint32_t *)(msdc_base + off);
}

static inline void msdc_wr(uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(msdc_base + off) = val;
}

static inline uint64_t arch_ticks(void)
{
    uint64_t v;
    __asm__ volatile("isb" ::: "memory");
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}

static inline uint64_t arch_freq(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    if (v < 1000000ULL || v > 100000000ULL)
        return 13000000ULL;
    return v;
}

static int wait_sdc_idle(uint64_t t0, uint64_t timeout)
{
    uint32_t spins = 0;
    while (msdc_rd(SDC_STS) & (SDC_STS_SDCBUSY | SDC_STS_CMDBUSY)) {
        if (++spins >= 5000000u)
            return -1;
        if ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= timeout)
            return -1;
    }
    return 0;
}

static void msdc_clear_fifo(void)
{
    uint64_t t0 = arch_ticks();
    uint64_t timeout = arch_freq() / 10;
    uint32_t spins = 0;
    msdc_wr(MSDC_FIFOCS, msdc_rd(MSDC_FIFOCS) | MSDC_FIFOCS_CLR);
    while ((msdc_rd(MSDC_FIFOCS) & MSDC_FIFOCS_CLR)) {
        if (++spins >= 1000000u)
            break;
        if ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= timeout)
            break;
    }
}

void msdc_soft_reset(void)
{
    uint64_t t0 = arch_ticks();
    uint64_t timeout = arch_freq() / 20; /* 50 ms */
    uint32_t spins = 0;
    msdc_wr(MSDC_CFG, (msdc_rd(MSDC_CFG) & ~MSDC_CFG_CKPDN) | MSDC_CFG_RST);
    while (msdc_rd(MSDC_CFG) & MSDC_CFG_RST) {
        if (++spins >= 1000000u)
            break;
        if ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= timeout)
            break;
    }
    msdc_clear_fifo();
    msdc_wr(MSDC_INT, msdc_rd(MSDC_INT));
}

void msdc_set_base(uintptr_t mapped_base)
{
    msdc_base = mapped_base;
    *(volatile uint32_t *)(msdc_base + MSDC_INTEN) = 0;
}

void msdc_set_write_bounds(uint64_t first_lba, uint64_t num_sectors)
{
    msdc_wr_first = first_lba;
    msdc_wr_count = num_sectors;
}

/*
 * Read one 512-byte sector via CMD17 in PIO mode.
 * Returns 0 on success, negative on timeout/CRC/state error.
 * Saves and restores MSDC_CFG_PIO so LK/later drivers see the prior mode bit.
 */
int msdc_read_sector(uint32_t lba, uint8_t *out_512)
{
    uint64_t freq = arch_freq();
    uint64_t t0 = arch_ticks();
    uint32_t orig_cfg = msdc_rd(MSDC_CFG);
    uint32_t cmd_reg;
    uint32_t ints = 0;
    uint32_t words_read = 0;
    uint32_t spins = 0;
    int rc = 0;

    if (!out_512)
        return -1;
    if (wait_sdc_idle(t0, freq)) {
        msdc_last_rc = -2;
        msdc_last_ms = (uint32_t)((arch_ticks() - t0) * 1000ULL / freq);
        msdc_last_int = msdc_rd(MSDC_INT);
        msdc_last_sts = msdc_rd(SDC_STS);
        return -2;
    }

    msdc_wr(MSDC_CFG, (orig_cfg & ~MSDC_CFG_CKPDN) | MSDC_CFG_PIO);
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
    spins = 0;
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_CMD_ERR) {
            rc = -3;
            goto out;
        }
        if (ints & MSDC_INT_CMDRDY)
            break;
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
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
    spins = 0;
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
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
            rc = -7;
            goto out;
        }
    }

    /* Wait for transfer complete */
    spins = 0;
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_DAT_ERR) {
            rc = -8;
            goto out;
        }
        if (ints & MSDC_INT_XFER_COMPL)
            break;
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
            rc = -9;
            goto out;
        }
    }

    (void)wait_sdc_idle(arch_ticks(), freq / 10);

out:
    msdc_last_rc = rc;
    msdc_last_words = words_read;
    msdc_last_fifocs = msdc_rd(MSDC_FIFOCS);
    msdc_last_ms = (uint32_t)((arch_ticks() - t0) * 1000ULL / freq);
    msdc_last_int = msdc_rd(MSDC_INT);
    msdc_last_sts = msdc_rd(SDC_STS);
    msdc_wr(MSDC_INT, msdc_rd(MSDC_INT));
    msdc_wr(MSDC_CFG, orig_cfg);
    return rc;
}

int msdc_write_sector(uint32_t lba, const uint8_t *in_512)
{
    /* Strictly refuse any write outside the allowed partition bounds. */
    if (!in_512 || !msdc_wr_count ||
        (uint64_t)lba < msdc_wr_first ||
        (uint64_t)lba - msdc_wr_first >= msdc_wr_count) {
        return -10;
    }

    uint64_t freq = arch_freq();
    uint64_t t0 = arch_ticks();
    uint32_t orig_cfg = msdc_rd(MSDC_CFG);
    uint32_t cmd_reg;
    uint32_t ints = 0;
    uint32_t words_written = 0;
    uint32_t spins = 0;
    int rc = 0;

    if (wait_sdc_idle(t0, freq)) {
        msdc_last_rc = -12;
        msdc_last_ms = (uint32_t)((arch_ticks() - t0) * 1000ULL / freq);
        msdc_last_int = msdc_rd(MSDC_INT);
        msdc_last_sts = msdc_rd(SDC_STS);
        return -12;
    }

    msdc_wr(MSDC_CFG, (orig_cfg & ~MSDC_CFG_CKPDN) | MSDC_CFG_PIO);
    msdc_clear_fifo();
    msdc_wr(MSDC_INT, msdc_rd(MSDC_INT));
    msdc_wr(SDC_BLK_NUM, 1);

    cmd_reg = MMC_CMD_WRITE_SINGLE |
              SDC_CMD_RSP_R1 |
              SDC_CMD_DTYPE_SINGLE |
              SDC_CMD_WR |
              SDC_CMD_BLKLEN(MSDC_SECTOR_SIZE);

    msdc_wr(SDC_ARG, lba);
    __asm__ volatile("dsb sy" ::: "memory");
    msdc_wr(SDC_CMD, cmd_reg);

    /* Wait for CMD24 response */
    spins = 0;
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_CMD_ERR) {
            rc = -13;
            goto out;
        }
        if (ints & MSDC_INT_CMDRDY)
            break;
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
            rc = -14;
            goto out;
        }
    }

    if (msdc_rd(SDC_RESP0) & 0xfdf98000u) {
        rc = -15;
        goto out;
    }

    /* Push 128 x 32-bit words (512 bytes) into TX FIFO */
    spins = 0;
    while (words_written < (MSDC_SECTOR_SIZE / 4u)) {
        uint32_t txcnt = (msdc_rd(MSDC_FIFOCS) & MSDC_FIFOCS_TXCNT) >> MSDC_FIFOCS_TXSHIFT;
        while (txcnt <= (MSDC_FIFO_SZ - 4u) && words_written < (MSDC_SECTOR_SIZE / 4u)) {
            uint32_t off = words_written * 4u;
            uint32_t w = (uint32_t)in_512[off + 0] |
                         ((uint32_t)in_512[off + 1] << 8) |
                         ((uint32_t)in_512[off + 2] << 16) |
                         ((uint32_t)in_512[off + 3] << 24);
            msdc_wr(MSDC_TXDATA, w);
            words_written++;
            txcnt += 4u;
        }
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_DAT_ERR) {
            rc = -16;
            goto out;
        }
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
            rc = -17;
            goto out;
        }
    }

    /* Wait for transfer complete */
    spins = 0;
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_DAT_ERR) {
            rc = -18;
            goto out;
        }
        if (ints & MSDC_INT_XFER_COMPL)
            break;
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
            rc = -19;
            goto out;
        }
    }

    /* Wait for card programming busy (DAT0 low / SDC_STS_SDCBUSY) to clear */
    if (wait_sdc_idle(arch_ticks(), freq)) {
        rc = -20;
    }

out:
    msdc_last_rc = rc;
    msdc_last_words = words_written;
    msdc_last_fifocs = msdc_rd(MSDC_FIFOCS);
    msdc_last_ms = (uint32_t)((arch_ticks() - t0) * 1000ULL / freq);
    msdc_last_int = msdc_rd(MSDC_INT);
    msdc_last_sts = msdc_rd(SDC_STS);
    msdc_wr(MSDC_INT, msdc_rd(MSDC_INT));
    msdc_wr(MSDC_CFG, orig_cfg);
    return rc;
}

int msdc_read_multi(uint32_t lba, uint32_t count, uint8_t *out)
{
    if (!out || count == 0 || count > 128u || count - 1 > UINT32_MAX - lba)
        return -1;
    if (count == 1u)
        return msdc_read_sector(lba, out);

    uint64_t freq = arch_freq();
    uint64_t t0 = arch_ticks();
    uint32_t orig_cfg = msdc_rd(MSDC_CFG);
    uint32_t cmd_reg;
    uint32_t ints = 0;
    uint32_t total_words = count * (MSDC_SECTOR_SIZE / 4u);
    uint32_t words_read = 0;
    uint32_t spins = 0;
    int rc = 0;

    if (wait_sdc_idle(t0, freq)) {
        msdc_last_rc = -2;
        msdc_last_ms = (uint32_t)((arch_ticks() - t0) * 1000ULL / freq);
        msdc_last_int = msdc_rd(MSDC_INT);
        msdc_last_sts = msdc_rd(SDC_STS);
        return -2;
    }

    msdc_wr(MSDC_CFG, (orig_cfg & ~MSDC_CFG_CKPDN) | MSDC_CFG_PIO);
    msdc_clear_fifo();
    msdc_wr(MSDC_INT, msdc_rd(MSDC_INT));
    msdc_wr(SDC_BLK_NUM, count);

    cmd_reg = MMC_CMD_READ_MULTIPLE |
              SDC_CMD_RSP_R1 |
              SDC_CMD_DTYPE_MULTI |
              SDC_CMD_AUTO_CMD12 |
              SDC_CMD_BLKLEN(MSDC_SECTOR_SIZE);

    msdc_wr(SDC_ARG, lba);
    __asm__ volatile("dsb sy" ::: "memory");
    msdc_wr(SDC_CMD, cmd_reg);

    /* Wait for CMD18 response */
    spins = 0;
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_CMD_ERR) {
            rc = -3;
            goto out;
        }
        if (ints & MSDC_INT_CMDRDY)
            break;
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
            rc = -4;
            goto out;
        }
    }

    if (msdc_rd(SDC_RESP0) & 0xfdf98000u) {
        rc = -5;
        goto out;
    }

    /* Drain count * 128 words from RX FIFO */
    spins = 0;
    while (words_read < total_words) {
        uint32_t rxcnt = msdc_rd(MSDC_FIFOCS) & MSDC_FIFOCS_RXCNT;
        while (rxcnt >= 4u && words_read < total_words) {
            uint32_t w = msdc_rd(MSDC_RXDATA);
            uint32_t off = words_read * 4u;
            out[off + 0] = (uint8_t)(w & 0xffu);
            out[off + 1] = (uint8_t)((w >> 8) & 0xffu);
            out[off + 2] = (uint8_t)((w >> 16) & 0xffu);
            out[off + 3] = (uint8_t)((w >> 24) & 0xffu);
            words_read++;
            rxcnt -= 4u;
        }
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_DAT_ERR) {
            rc = -6;
            goto out;
        }
        if (++spins >= 20000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq * 2)) {
            rc = -7;
            goto out;
        }
    }

    /* Wait for XFER_COMPL (includes auto-CMD12) */
    spins = 0;
    for (;;) {
        ints = msdc_rd(MSDC_INT);
        if (ints & MSDC_INT_DAT_ERR) {
            rc = -8;
            goto out;
        }
        if (ints & MSDC_INT_XFER_COMPL)
            break;
        if (++spins >= 5000000u ||
            ((spins & 0x3ffu) == 0 && (uint64_t)(arch_ticks() - t0) >= freq)) {
            rc = -9;
            goto out;
        }
    }

    (void)wait_sdc_idle(arch_ticks(), freq / 5);

out:
    msdc_last_rc = rc;
    msdc_last_words = words_read;
    msdc_last_fifocs = msdc_rd(MSDC_FIFOCS);
    msdc_last_ms = (uint32_t)((arch_ticks() - t0) * 1000ULL / freq);
    msdc_last_int = msdc_rd(MSDC_INT);
    msdc_last_sts = msdc_rd(SDC_STS);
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


#endif
