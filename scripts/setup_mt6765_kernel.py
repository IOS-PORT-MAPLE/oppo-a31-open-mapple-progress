from pathlib import Path
import shutil
common=Path('work/xnu_kernel_mediatek-common')
overlay=Path('work/source/oppo-a31-open-mapple/xnu_kernel_mediatek_mt6765')
old=Path('work/xnu_kernel_mediatek_mt6781')
def edit(file, old, new):
    p=common/file
    s=p.read_text()
    assert old in s, p
    p.write_text(s.replace(old,new,1))
# Legacy macro keeps the existing generic Mapple MediaTek hooks enabled.
edit('makedefs/MakeInc.def','VMAPPLE MT6781\n','VMAPPLE MT6781 MT6765\n')
edit('makedefs/MakeInc.def','MACHINE_FLAGS_ARM64_MT6781 = -DARM64_BOARD_CONFIG_MT6781                -march=armv8.2-a+crypto','''MACHINE_FLAGS_ARM64_MT6781 = -DARM64_BOARD_CONFIG_MT6781                -march=armv8.2-a+crypto
# MT6765 uses the generic Mapple MTK paths; use its own board header and ARMv8.0 CPU flags.
MACHINE_FLAGS_ARM64_MT6765 = -DARM64_BOARD_CONFIG_MT6765 -DARM64_BOARD_CONFIG_MT6781 -march=armv8-a+crypto+crc''')
edit('makedefs/MakeInc.def','ifneq ($(CURRENT_MACHINE_CONFIG),MT6781)','ifeq ($(filter MT6781 MT6765,$(CURRENT_MACHINE_CONFIG)),)')
edit('pexpert/pexpert/arm64/board_config.h','#include <pexpert/arm64/MT6781.h>','#ifdef ARM64_BOARD_CONFIG_MT6765\n#include <pexpert/arm64/MT6765.h>\n#else\n#include <pexpert/arm64/MT6781.h>\n#endif')
edit('pexpert/pexpert/arm64/Makefile','\tMT6781.h','\tMT6781.h \\\n\tMT6765.h')
header=common/'pexpert/pexpert/arm64/MT6765.h'
header.write_text('''/*
 * Oppo A31, MT6765, Cortex-A53 (ARMv8.0).
 * Use the shared Mapple MediaTek platform paths with 4 KiB hardware
 * translation pages and XNU's software page-size selection.
 */
#ifndef _PEXPERT_ARM64_MT6765_H
#define _PEXPERT_ARM64_MT6765_H

#include <pexpert/arm64/MT6781.h>
#define MT6765 1

/* Cortex-A53 does not implement 16 KiB translation granules or PAN. */
#undef __ARM_16K_PG__
#undef __ARM_PAN_AVAILABLE__
#define __ARM64_PMAP_SUBPAGE_L1__ 1

/* Start with the boot CPU; bring other clusters up after hardware proof. */
#undef MAPPLE_SMP_MAX_CPUS
#define MAPPLE_SMP_MAX_CPUS 1

/* Live DTB: timer PPI 11, equivalent to GIC interrupt ID 27. */
#undef MAPPLE_VTIMER_INTID
#define MAPPLE_VTIMER_INTID 27

#endif
''')
shutil.copyfile(common/'config/MASTER.arm64.mt6781',common/'config/MASTER.arm64.mt6765')
# Increase the 4 KiB bootstrap table capacity for the 4 GiB contiguous top bank.
edit('osfmk/arm/pmap/pmap.h','#if defined(ARM_LARGE_MEMORY)\n/*\n * 2 L1 tables', '#if defined(MT6765)\n/* Four-KiB hardware pages require more L2 tables for this RAM window. */\n#define BOOTSTRAP_TABLE_SIZE (ARM_PGBYTES * 34)\n#elif defined(ARM_LARGE_MEMORY)\n/*\n * 2 L1 tables')
# Copy the common kernel's required SoC linkage files, retaining initialization gates.
# They are provisional compatibility implementations until individual drivers are adapted.
for name in ('iokit','osfmk'):
    shutil.copytree(old/name,overlay/name,dirs_exist_ok=True)
