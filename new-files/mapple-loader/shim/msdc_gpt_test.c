#include <assert.h>
#include <stdio.h>
#include "msdc_emmc.h"
static FILE *disk;
int msdc_read_sector(uint32_t lba, uint8_t *out)
{
    if (fseek(disk, (long)lba * 512, SEEK_SET)) return -1;
    return fread(out, 1, 512, disk) == 512 ? 0 : -1;
}
int main(int argc, char **argv)
{
    assert(argc == 2);
    disk = fopen(argv[1], "rb");
    assert(disk);
    uint64_t first, count;
    assert(msdc_find_gpt_part("boot", &first, &count) == 0);
    assert(first == 1245184 && count == 65536);
    assert(msdc_find_gpt_part("userdata", &first, &count) == 0);
    assert(count > 200000000);
    assert(msdc_find_gpt_part("xnusys", &first, &count) != 0);
    puts("Captured GPT: boot and userdata found with expected bounds; xnusys absent.");
    fclose(disk);
}
