#if defined(ARM64_BOARD_CONFIG_MT6765)
/* Read-only GPT lookup shared by the raw loader and the shim. */
#include "mt6765_msdc.h"

static uint64_t le_val(const uint8_t *p, int n)
{
    uint64_t v = 0;
    for (int i = n - 1; i >= 0; i--)
        v = (v << 8) | p[i];
    return v;
}

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* Locate a GPT partition by UTF-16LE ASCII name (e.g. "xnusys" or "userdata"). */
int msdc_find_gpt_part(const char *name, uint64_t *first_lba, uint64_t *num_sectors)
{
    uint8_t sec[MSDC_SECTOR_SIZE];
    static const uint8_t efi_sig[8] = { 'E', 'F', 'I', ' ', 'P', 'A', 'R', 'T' };

    if (!name || !first_lba || !num_sectors)
        return -1;
    if (msdc_read_sector(1u, sec))
        return -2;
    for (int i = 0; i < 8; i++) {
        if (sec[i] != efi_sig[i])
            return -3;
    }

    uint64_t first_usable = le_val(sec + 40, 8);
    uint64_t last_usable = le_val(sec + 48, 8);
    uint64_t entries_lba = le_val(sec + 72, 8);
    uint32_t num_entries = (uint32_t)le_val(sec + 80, 4);
    uint32_t entry_size = (uint32_t)le_val(sec + 84, 4);
    if (first_usable > last_usable || last_usable > UINT32_MAX)
        return -4;
    if (entry_size != 128u || num_entries == 0u || num_entries > 1024u)
        return -4;

    uint32_t per_sec = MSDC_SECTOR_SIZE / entry_size; /* 4 */
    uint32_t total_secs = (num_entries + per_sec - 1u) / per_sec;
    if (entries_lba < 2 || entries_lba > UINT32_MAX - (total_secs - 1) || entries_lba + total_secs > first_usable)
        return -4;

    for (uint32_t s = 0; s < total_secs; s++) {
        if (msdc_read_sector((uint32_t)(entries_lba + s), sec))
            return -5;
        for (uint32_t i = 0; i < per_sec && s * per_sec + i < num_entries; i++) {
            const uint8_t *e = sec + i * entry_size;
            uint8_t used = 0;
            for (int k = 0; k < 16; ++k)
                used |= e[k];
            if (!used)
                continue;
            char nm[37];
            int c;
            for (c = 0; c < 36; c++) {
                uint16_t ch = (uint16_t)(e[56 + 2 * c] | (e[57 + 2 * c] << 8));
                if (ch == 0)
                    break;
                if (ch > 0x7fu) {
                    c = -1;
                    break;
                }
                nm[c] = (char)ch;
            }
            if (c < 0)
                continue;
            nm[c] = 0;
            if (!str_eq(nm, name))
                continue;
            uint64_t f = le_val(e + 32, 8);
            uint64_t l = le_val(e + 40, 8);
            if (l < f || f < first_usable || l > last_usable)
                return -6;
            *first_lba = f;
            *num_sectors = l - f + 1u;
            return 0;
        }
    }
    return -7;
}

#endif
