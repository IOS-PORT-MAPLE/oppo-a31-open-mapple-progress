/*
 * Oppo A31 MT6765 eMMC root disk.
 *
 * LK initializes the eMMC card; this first implementation uses polled
 * CMD17 exclusively. No storage writes, DMA or card reinitialization.
 */
#if defined(ARM64_BOARD_CONFIG_MT6765)
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/buf.h>
#include <sys/conf.h>
#include <sys/disk.h>
#include <sys/errno.h>
#include <sys/proc.h>
#include <sys/uio.h>
#include <miscfs/devfs/devfs.h>
#include <kern/locks.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <pexpert/device_tree.h>
#include "mt6765_msdc.h"

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void delay(int usec);
extern void usblink_probe(void);

static LCK_GRP_DECLARE(msdc_group, "mtk_msdc");
static LCK_MTX_DECLARE(msdc_lock, &msdc_group);
static uint64_t first_sector, sector_count;
static uint32_t logical_sector = MSDC_SECTOR_SIZE;
static dev_t msdc_root_device;
static bool ready;
static bool writable;
char mt6765_msdc_err[160];

int mtk_msdc_rootdev(dev_t *dev);
int mtk_msdc_read_raw(uint32_t lba, uint8_t *buf);

int
mtk_msdc_read_raw(uint32_t lba, uint8_t *buf)
{
    int st = -1;

    if (!ready || buf == NULL) {
        return ENXIO;
    }
    lck_mtx_lock(&msdc_lock);
    for (int attempt = 0; attempt < 4; attempt++) {
        st = msdc_read_sector(lba, buf);
        if (!st) {
            break;
        }
        msdc_soft_reset();
        delay(1000);
    }
    lck_mtx_unlock(&msdc_lock);
    return st;
}

static int
msdc_open(__unused dev_t dev, int flags, __unused int type, __unused struct proc *p)
{
    if (!ready) {
        return ENXIO;
    }
    return (flags & FWRITE) && !writable ? EROFS : 0;
}

static int
msdc_close(__unused dev_t dev, __unused int flags, __unused int type, __unused struct proc *p)
{
    return 0;
}

static void
msdc_strategy(buf_t bp)
{
    const uint32_t count = buf_count(bp);
    const daddr64_t block = buf_blkno(bp);
    const uint64_t partition_bytes = sector_count * MSDC_SECTOR_SIZE;
    caddr_t mapped = NULL;
    uint32_t transferred = 0;
    int error = 0;

    buf_setresid(bp, count);
    if (!ready) {
        error = ENXIO;
    } else if (!(buf_flags(bp) & B_READ) && !writable) {
        error = EROFS;
    } else if (block < 0 || (uint64_t)block > partition_bytes / logical_sector ||
        count % MSDC_SECTOR_SIZE != 0) {
        snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err),
            "einval b=%lld c=%u ls=%u", (long long)block, count, logical_sector);
        error = EINVAL;
    } else {
        const uint64_t offset = (uint64_t)block * logical_sector;
        const bool is_read = (buf_flags(bp) & B_READ) != 0;
        if (count > partition_bytes - offset) {
            snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err),
                "oob b=%lld c=%u", (long long)block, count);
            error = EINVAL;
        } else if (count && buf_map(bp, &mapped)) {
            snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err),
                "bmap c=%u b=%lld", count, (long long)block);
            printf("MSDC0: %s\n", mt6765_msdc_err);
            error = EIO;
        } else if (count) {
            lck_mtx_lock(&msdc_lock);
            if (is_read && count > MSDC_SECTOR_SIZE) {
                uint32_t nsec = count / MSDC_SECTOR_SIZE;
                uint64_t lba = first_sector + offset / MSDC_SECTOR_SIZE;
                if (nsec <= 128u && !msdc_read_multi((uint32_t)lba, nsec, (uint8_t *)mapped)) {
                    transferred = count;
                } else {
                    msdc_soft_reset();
                    delay(1000);
                }
            }
            while (transferred < count) {
                uint64_t lba = first_sector + (offset + transferred) / MSDC_SECTOR_SIZE;
                int st = 0;
                for (int attempt = 0; attempt < 4; attempt++) {
                    st = is_read ?
                        msdc_read_sector((uint32_t)lba, (uint8_t *)mapped + transferred) :
                        msdc_write_sector((uint32_t)lba, (const uint8_t *)mapped + transferred);
                    if (!st) {
                        break;
                    }
                    msdc_soft_reset();
                    delay(1000);
                }
                if (st) {
                    static uint32_t io_errs;
                    snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err),
                        "%s lba=%llu rc=%d ms=%u i=%x s=%x",
                        is_read ? "rd" : "wr", (unsigned long long)lba,
                        st, msdc_last_ms, msdc_last_int, msdc_last_sts);
                    if (io_errs < 4 || (io_errs & 0x3fu) == 0) {
                        printf("MSDC0: %s\n", mt6765_msdc_err);
                    }
                    io_errs++;
                    error = EIO;
                    break;
                }
                transferred += MSDC_SECTOR_SIZE;
            }
            lck_mtx_unlock(&msdc_lock);
            buf_unmap(bp);
        }
    }
    buf_setresid(bp, count - transferred);
    if (error) {
        buf_seterror(bp, error);
    }
    buf_biodone(bp);
}

static int
msdc_raw_read(__unused dev_t dev, struct uio *uio, __unused int ioflag)
{
    const uint64_t partition_bytes = sector_count * MSDC_SECTOR_SIZE;
    uint8_t sector[MSDC_SECTOR_SIZE];
    if (!ready) {
        return ENXIO;
    }
    if (uio_offset(uio) < 0 || (uint64_t)uio_offset(uio) > partition_bytes ||
        uio_offset(uio) % MSDC_SECTOR_SIZE || uio_resid(uio) % MSDC_SECTOR_SIZE) {
        return EINVAL;
    }
    while (uio_resid(uio) > 0 && (uint64_t)uio_offset(uio) < partition_bytes) {
        const uint64_t lba = first_sector + (uint64_t)uio_offset(uio) / MSDC_SECTOR_SIZE;
        lck_mtx_lock(&msdc_lock);
        int status = msdc_read_sector((uint32_t)lba, sector);
        lck_mtx_unlock(&msdc_lock);
        if (status) {
            return EIO;
        }
        int error = uiomove((char *)sector, sizeof(sector), uio);
        if (error) {
            return error;
        }
    }
    return 0;
}

static int
msdc_raw_write(__unused dev_t dev, struct uio *uio, __unused int flags)
{
    const uint64_t partition_bytes = sector_count * MSDC_SECTOR_SIZE;
    uint8_t sector[MSDC_SECTOR_SIZE];
    if (!ready) {
        return ENXIO;
    }
    if (!writable) {
        return EROFS;
    }
    if (uio_offset(uio) < 0 || (uint64_t)uio_offset(uio) > partition_bytes ||
        uio_offset(uio) % MSDC_SECTOR_SIZE || uio_resid(uio) % MSDC_SECTOR_SIZE) {
        return EINVAL;
    }
    while (uio_resid(uio) > 0 && (uint64_t)uio_offset(uio) < partition_bytes) {
        const uint64_t lba = first_sector + (uint64_t)uio_offset(uio) / MSDC_SECTOR_SIZE;
        int error = uiomove((char *)sector, sizeof(sector), uio);
        if (error) {
            return error;
        }
        lck_mtx_lock(&msdc_lock);
        int status = msdc_write_sector((uint32_t)lba, sector);
        lck_mtx_unlock(&msdc_lock);
        if (status) {
            return EIO;
        }
    }
    return 0;
}

static int
msdc_ioctl(u_long cmd, caddr_t data, bool character_device)
{
    uint32_t *value = (uint32_t *)data;
    uint64_t *wide = (uint64_t *)data;
    switch (cmd) {
    case DKIOCGETBLOCKSIZE:
        *value = logical_sector;
        return 0;
    case DKIOCSETBLOCKSIZE:
        if (character_device) {
            return ENODEV;
        }
        if (*value < MSDC_SECTOR_SIZE || *value > 4096 || (*value & (*value - 1))) {
            return EINVAL;
        }
        logical_sector = *value;
        return 0;
    case DKIOCGETPHYSICALBLOCKSIZE:
        *value = MSDC_SECTOR_SIZE;
        return 0;
    case DKIOCGETBLOCKCOUNT:
        *wide = sector_count * MSDC_SECTOR_SIZE / logical_sector;
        return 0;
    case DKIOCISWRITABLE:
        *value = writable ? 1 : 0;
        return 0;
    case DKIOCSYNCHRONIZE:
    case DKIOCSYNCHRONIZECACHE:
        return 0;
    case DKIOCGETMAXBLOCKCOUNTREAD:
        *wide = (64 * 1024) / logical_sector;
        return 0;
    case DKIOCGETMAXBLOCKCOUNTWRITE:
        *wide = writable ? (64 * 1024) / logical_sector : 0;
        return 0;
    case DKIOCGETMAXSEGMENTCOUNTREAD:
    case DKIOCGETMAXSEGMENTCOUNTWRITE:
        *wide = 1;
        return 0;
    default:
        return ENOTTY;
    }
}

static int
msdc_bioctl(__unused dev_t dev, u_long cmd, caddr_t data, __unused int flags,
    __unused struct proc *p)
{
    return msdc_ioctl(cmd, data, false);
}

static int
msdc_cioctl(__unused dev_t dev, u_long cmd, caddr_t data, __unused int flags,
    __unused struct proc *p)
{
    return msdc_ioctl(cmd, data, true);
}

static int
msdc_psize(__unused dev_t dev)
{
    return ready ? (int)MIN(sector_count * MSDC_SECTOR_SIZE / logical_sector, INT_MAX) : -1;
}

static const struct bdevsw msdc_bdevsw = {
    .d_open = msdc_open, .d_close = msdc_close,
    .d_strategy = msdc_strategy, .d_ioctl = msdc_bioctl,
    .d_dump = eno_dump, .d_psize = msdc_psize, .d_type = D_DISK,
};

static const struct cdevsw msdc_cdevsw = {
    .d_open = msdc_open, .d_close = msdc_close,
    .d_read = msdc_raw_read, .d_write = msdc_raw_write, .d_ioctl = msdc_cioctl,
    .d_stop = eno_stop, .d_reset = eno_reset, .d_ttys = NULL,
    .d_select = eno_select, .d_mmap = eno_mmap, .d_strategy = eno_strat,
    .d_reserved_1 = eno_getc, .d_reserved_2 = eno_putc, .d_type = D_DISK,
};

int
mtk_msdc_rootdev(dev_t *dev)
{
    if (ready) {
        *dev = msdc_root_device;
        return 0;
    }

    printf("[DBG] msdc: enter\n");
    DTEntry node;
    if (SecureDTLookupEntry(NULL, "/arm-io/emmc", &node) != kSuccess) {
        snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err), "no /arm-io/emmc DT node");
        printf("[DBG] msdc: %s\n", mt6765_msdc_err);
        return ENXIO;
    }
    char name[37] = "xnusys";
    PE_parse_boot_argn("mp_emmcroot", name, sizeof(name));
    name[sizeof(name) - 1] = '\0';
    printf("[DBG] msdc: mapping base for %s\n", name);
    vm_offset_t mapped = ml_io_map(MT6765_MSDC0_BASE, 0x10000);
    if (!mapped) {
        snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err), "ml_io_map failed");
        printf("[DBG] msdc: %s\n", mt6765_msdc_err);
        return ENXIO;
    }
    printf("[DBG] msdc: mapped=0x%llx cfg=%x ps=%x int=%x sts=%x\n",
        (unsigned long long)mapped,
        *(volatile uint32_t *)(mapped + MSDC_CFG),
        *(volatile uint32_t *)(mapped + MSDC_PS),
        *(volatile uint32_t *)(mapped + MSDC_INT),
        *(volatile uint32_t *)(mapped + SDC_STS));
    uint32_t pre_sts = *(volatile uint32_t *)(mapped + SDC_STS);
    uint32_t pre_int = *(volatile uint32_t *)(mapped + MSDC_INT);
    msdc_set_base(mapped);
    if (pre_sts & (SDC_STS_SDCBUSY | SDC_STS_CMDBUSY)) {
        printf("[DBG] msdc: busy at entry (sts=%x int=%x), soft-resetting\n", pre_sts, pre_int);
        msdc_soft_reset();
        printf("[DBG] msdc: post-reset sts=%x int=%x cfg=%x\n",
            *(volatile uint32_t *)(mapped + SDC_STS),
            *(volatile uint32_t *)(mapped + MSDC_INT),
            *(volatile uint32_t *)(mapped + MSDC_CFG));
    }
    int gpt_rc = msdc_find_gpt_part(name, &first_sector, &sector_count);
    if (gpt_rc) {
        msdc_soft_reset();
        gpt_rc = msdc_find_gpt_part(name, &first_sector, &sector_count);
    }
    if (gpt_rc) {
        uint32_t cfg = *(volatile uint32_t *)(mapped + MSDC_CFG);
        uint32_t ps = *(volatile uint32_t *)(mapped + MSDC_PS);
        uint32_t scfg = *(volatile uint32_t *)(mapped + SDC_CFG);
        uint32_t iocon = *(volatile uint32_t *)(mapped + MSDC_IOCON);
        uint32_t resp0 = *(volatile uint32_t *)(mapped + SDC_RESP0);
        snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err),
            "g=%d l=%d ms=%u i=%x s=%x cfg=%x ps=%x sc=%x io=%x r0=%x",
            gpt_rc, msdc_last_rc, msdc_last_ms, msdc_last_int, msdc_last_sts,
            cfg, ps, scfg, iocon, resp0);
        printf("MSDC0: root partition %s unavailable (%s)\n", name, mt6765_msdc_err);
        return ENXIO;
    }
    int bmajor = bdevsw_add(-1, &msdc_bdevsw);
    if (bmajor < 0) {
        snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err), "bdevsw_add failed");
        return ENXIO;
    }
    int cmajor = cdevsw_add_with_bdev(-1, &msdc_cdevsw, bmajor);
    if (cmajor < 0) {
        bdevsw_remove(bmajor, &msdc_bdevsw);
        snprintf(mt6765_msdc_err, sizeof(mt6765_msdc_err), "cdevsw_add failed");
        return ENXIO;
    }
    uint32_t rw = 0;
    PE_parse_boot_argn("mp_emmcrw", &rw, sizeof(rw));
    writable = (rw != 0);
    if (writable) {
        msdc_set_write_bounds(first_sector, sector_count);
    }
    msdc_root_device = makedev(bmajor, 0);
    devfs_make_node(msdc_root_device, DEVFS_BLOCK, UID_ROOT, GID_OPERATOR, writable ? 0640 : 0440, "emmcroot0");
    devfs_make_node(makedev(cmajor, 0), DEVFS_CHAR, UID_ROOT, GID_OPERATOR, writable ? 0640 : 0440, "remmcroot0");
    ready = true;
    *dev = msdc_root_device;
    printf("MSDC0: %s first sector %llu, sectors %llu (%s)\n",
        name, first_sector, sector_count, writable ? "read-write" : "read-only");
    usblink_probe();
    return 0;
}
#endif
