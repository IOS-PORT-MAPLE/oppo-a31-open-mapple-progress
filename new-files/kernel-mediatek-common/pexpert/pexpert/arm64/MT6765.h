/*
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

/* Enable all 8 Cortex-A53 cores (selectable at boot via cpus=N). */
#undef MAPPLE_SMP_MAX_CPUS
#define MAPPLE_SMP_MAX_CPUS 8

/* Live DTB: timer PPI 11, equivalent to GIC interrupt ID 27. */
#undef MAPPLE_VTIMER_INTID
#define MAPPLE_VTIMER_INTID 27

#define VIVA_EARLY_CONSOLE 1

#endif
