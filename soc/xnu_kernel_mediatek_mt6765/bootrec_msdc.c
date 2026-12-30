/*
 * Open Mapple eMMC boot-args record reader (MT6765 / Oppo A31).
 * Drop-in replacement for mapple_loader/shim/bootrec.c on eMMC-only devices
 * using msdc_emmc.c (strictly read-only CMD17 PIO, zero writes).
 */
#include <stdint.h>
#include "msdc_emmc.h"
#include "console.h"
#include "bootrec.h"
#include "cmdarg.h"

#define BOOTREC_BUF_BYTES   4096u
#define BOOTREC_SECTORS     (BOOTREC_BUF_BYTES / MSDC_SECTOR_SIZE) /* 8 x 512 B */

static uint8_t rec_buf[BOOTREC_BUF_BYTES] __attribute__((aligned(16)));
static char line[BOOTREC_LINE_2];

static int arg_val(const char *cmd, unsigned max, const char *key, char *out, int cap)
{
    int found = 0;

    for (int i = 0; (unsigned)i < max && cmd[i]; i++) {
        if (i && cmd[i - 1] != ' ')
            continue;
        int k = 0;
        while (key[k] && (unsigned)(i + k) < max && cmd[i + k] == key[k])
            k++;
        if (key[k] || (unsigned)(i + k) >= max || cmd[i + k] != '=')
            continue;
        int n = 0;
        for (int j = i + k + 1; (unsigned)j < max && cmd[j] && cmd[j] != ' ' && n < cap - 1; j++)
            out[n++] = cmd[j];
        out[n] = 0;
        found = 1;
    }
    return found;
}

const char *mapple_bootfile(const char *payload, unsigned max)
{
    char v[16];
    if (arg_val(payload, max, "mp_bootrec", v, sizeof(v)) && v[0] == '0') {
        con_str("BOOTFILE", "off (mp_bootrec=0)");
        return payload;
    }

    char root[37];
    if (!arg_val(payload, max, "mp_ufsroot", root, sizeof(root))) {
        const char *d = "xnusys";
        int i = 0;
        for (; d[i]; i++)
            root[i] = d[i];
        root[i] = 0;
    }

    uint64_t first = 0, count = 0;
    int err = msdc_find_gpt_part(root, &first, &count);
    if (err || count < (uint64_t)BOOTREC_TAIL_BLOCKS * 8u || first > UINT32_MAX || count > (uint64_t)UINT32_MAX + 1 - first) {
        con_hex2("BOOTFILE", "msdc gpt err=", (uint64_t)err, "cnt=", count);
        return payload;
    }

    /* BOOTREC_TAIL_BLOCKS is measured in 4 KiB blocks (8 x 512 B sectors). */
    uint64_t rec_lba = first + count - ((uint64_t)BOOTREC_TAIL_BLOCKS * 8u);
    if (rec_lba > UINT32_MAX - (BOOTREC_SECTORS - 1)) {
        con_str("BOOTFILE", "lba > 32-bit");
        return payload;
    }
    if (msdc_read_sectors((uint32_t)rec_lba, BOOTREC_SECTORS, rec_buf)) {
        con_str("BOOTFILE", "msdc read err");
        return payload;
    }

    const struct bootrec_rec *rec = (const struct bootrec_rec *)rec_buf;
    if (!bootrec_valid(rec, bootrec_hash(payload, max)))
        return payload;

    unsigned n = bootrec_line_max(rec);
    for (unsigned i = 0; i < BOOTREC_LINE_2; i++)
        line[i] = i < n ? rec->cmdline[i] : 0;

    if (!cl_loader_args_keep(line, max, payload))
        return payload;

    return line;
}
