# MT6765 (Helio P35) SoC definition module matching mapple_build/tools/soc/mt6781.py's role.
# All values verified directly against the live running Oppo A31 (MT6765V/CB) DTB & /proc/interrupts.

SOC_NAME = 'mt6765'
MACHINE = 'MT6765'

# ARM GICv3
GICD_BASE = 0x0c000000
GICD_SIZE = 0x00040000
GICR_BASE = 0x0c100000
GICR_SIZE = 0x00200000
GICC_BASE = 0x0c400000
GICC_SIZE = 0x00040000

# ARM Generic Timer PPIs (verified in /proc/interrupts)
TIMER_PHYS_PPI = 30  # non-secure physical timer: DT PPI 14 + 16
TIMER_VIRT_PPI = 27  # DT PPI 11 + 16, confirmed in live DTB
SYS_TIMER_BASE = 0x10017000

# Core topology: 2 clusters of 4x Cortex-A53
# Cluster 0 (MPIDR 0x000..0x003): big-clocked A53 up to 2.301 GHz
# Cluster 1 (MPIDR 0x100..0x103): efficiency-clocked A53 up to 1.800 GHz
CORES = (
    (0x000, 'arm,cortex-a53', 2301000000),
    (0x001, 'arm,cortex-a53', 2301000000),
    (0x002, 'arm,cortex-a53', 2301000000),
    (0x003, 'arm,cortex-a53', 2301000000),
    (0x100, 'arm,cortex-a53', 1800000000),
    (0x101, 'arm,cortex-a53', 1800000000),
    (0x102, 'arm,cortex-a53', 1800000000),
    (0x103, 'arm,cortex-a53', 1800000000),
)

# Watchdog / Reset (MediaTek TOPRGU)
TOPRGU_BASE = 0x10007000

# Clock / Infrastructure / Power blocks
TOPCKGEN_BASE = 0x10000000
INFRACFG_AO_BASE = 0x10001000
GPIO_BASE = 0x10005000
SCPSYS_BASE = 0x10006000
PINCTRL_EINT_BASE = 0x1000b000
APMIXED_BASE = 0x1000c000
PWRAP_BASE = 0x1000d000

# Serial consoles
UART0_BASE = 0x11002000
UART1_BASE = 0x11003000

# Storage (eMMC 5.1 MSDC0; SD MSDC1)
MSDC0_BASE = 0x11230000
MSDC0_SIZE = 0x00010000
MSDC0_SPI = 79
MSDC1_BASE = 0x11240000
MSDC1_SPI = 80

# Touch SPI3
SPI3_BASE = 0x11013000
SPI3_SPI = 129

# CONNSYS MT6631
CONNSYS_BASE = 0x18002000
CONNSYS_IRQS = (267, 269)

# GPU (PowerVR GE8320 - unsupported by open-mapple)
MFG_DOMA_BASE = 0x13000000
MFG_CFG_BASE = 0x13ffe000

# Ramoops / Pstore (verified from live DTB)
RAM_CONSOLE_BASE = 0x47c80000
RAM_CONSOLE_SIZE = 0x00010000
PSTORE_BASE = 0x47c90000
PSTORE_SIZE = 0x000e0000
MINIRDUMP_BASE = 0x47d70000
MINIRDUMP_SIZE = 0x00010000

# Verified OPP frequency tables (kHz) from live cpufreq
CLUSTER0_OPPS_KHZ = (
    2301000, 2215000, 2139000, 2074000, 2009000, 1944000, 1879000, 1814000,
    1750000, 1617000, 1484000, 1351000, 1218000, 1085000, 979000, 900000,
)
CLUSTER1_OPPS_KHZ = (
    1800000, 1682000, 1579000, 1491000, 1402000, 1314000, 1226000, 1138000,
    1050000, 948000, 846000, 745000, 643000, 542000, 501000, 400000,
)

# Interface required by the Sydney mkadt.py generator.
NAMES = dict(platform='mapple,platform', io='mapple-io', display='mapple,display',
             fbcon='mapple-fbcon', ufs='mapple-ufs', firmware='mapple-shim')
ROOT_COMPAT = 'mediatek,mt6765'
CPU_COMPAT = ('arm,cortex-a53', 'ARM,v8')
GICD = (GICD_BASE, GICD_SIZE)
GICR = (GICR_BASE, GICR_SIZE)
TIMEBASE = 13000000  # clock-frequency in live DTB; actual CNTFRQ awaits hardware test
VTIMER_INTID = TIMER_VIRT_PPI
CPU_HZ = (2301000000, 1800000000)
BIG_FROM = 4
CPU_REGS = tuple(core[0] for core in CORES)
UFS = None
