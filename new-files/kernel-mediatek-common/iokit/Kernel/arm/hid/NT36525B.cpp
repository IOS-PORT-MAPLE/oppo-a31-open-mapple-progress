/*
 * Mapple (MT6765, Oppo A31 / CPH2015): Novatek NF_NT36525B (no-flash, HLT
 * in-cell TDDI) touch screen driver. Matches /arm-io/touch
 * ("novatek,nf_nt36525b"); subclasses MappleHIDTouch.
 *
 * Verified hardware mapping (live.dts + live GPIO_MODE dump):
 *   SPI3 base   : 0x11013000 (GIC SPI 129)
 *   SPI3 pins   : GPIO 21 (MI), GPIO 22 (CSB), GPIO 23 (MO), GPIO 24 (CLK) - mode 1
 *   Touch reset : GPIO 178 (output; active low)
 *   LCD reset   : GPIO 45  (DO NOT toggle while display is active!)
 *   Touch IRQ   : GPIO 0 / EINT 0 (falling edge)
 *   Panel       : 720x1600, max 10 fingers
 *
 * Note: NF_NT36525B is no-flash (host-download). Vendor firmware is never
 * stored in git; it can be pushed into the kernel firmware buffer over
 * Mapple USB Link ("nvt fwbuf" + "nvt download") or passed later via boot.
 *
 * SPI protocol (mode 0, MSB first, Novatek NT36xxx):
 *   SPI_WRITE_MASK(a) = ((a) | 0x80)
 *   SPI_READ_MASK(a)  = ((a) & 0x7F)
 *   Set page          : tx { 0xFF, (addr >> 15) & 0xFF, (addr >> 7) & 0xFF }
 *   Read N bytes      : tx { SPI_READ_MASK(addr & 0x7F), dummy... } -> data starts at rx[2]
 *   Write N bytes     : tx { SPI_WRITE_MASK(addr & 0x7F), b0, b1, ... }
 *
 * Memory map (NT36525B / NT36672A):
 *   EVENT_BUF_ADDR    : 0x21c00 (65-byte event buffer; +0x60 = reset state)
 *   SWRST_N8_ADDR     : 0x3f0fe (0xAA idle, 0x69 bootloader reset)
 *   ILM_GCRC_ADDR     : 0x3f100
 *   DLM_GCRC_ADDR     : 0x3f104
 *   BOOT_RDY_ADDR     : 0x3f10d (write 0x01 after download)
 *   ILM_LEN_ADDR      : 0x3f118
 *   ILM_DES_ADDR      : 0x3f128
 *   DLM_DES_ADDR      : 0x3f12c
 *   DLM_LEN_ADDR      : 0x3f130
 *   BLD_CRC_FLAG_ADDR : 0x3f133
 *   BLD_CRC_EN_ADDR   : 0x3f30e (bit 7 = 1 enables HW CRC check)
 *
 * Note on GPIO bit-bang: SPI3 pins are driven in mode 0 (GPIO) by default
 * for maximum bring-up reliability (no clock-gate / DMA surprises).
 * "nvt mode hw" switches them back to mode 1 (SPI3 controller).
 */
#include <pexpert/arm64/board_config.h>

#if defined(ARM64_BOARD_CONFIG_MT6765)
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>

#include "MappleHIDTouch.h"
#include "../MTKIO.h"

#define GPIO_DIR_SET        0x004
#define GPIO_DIR_CLR        0x008
#define GPIO_DOUT_SET       0x104
#define GPIO_DOUT_CLR       0x108
#define GPIO_DIN            0x200
#define GPIO_MODE           0x300

#define NVT_PIN_MI          21u
#define NVT_PIN_CS          22u
#define NVT_PIN_MO          23u
#define NVT_PIN_CLK         24u
#define NVT_PIN_RST         178u
#define NVT_PIN_INT         0u

#define NVT_FINGERS         10u
#define NVT_POINT_LEN       0x4fu
#define NVT_FW_MAX          (256u * 1024u)

#define NVT_SPI_WR(a)       ((uint8_t)((a) | 0x80u))
#define NVT_SPI_RD(a)       ((uint8_t)((a) & 0x7fu))

#define NVT_EVENT_BUF_ADDR  0x21c00u
#define NVT_SWRST_N8_ADDR   0x3f0feu
#define NVT_ILM_GCRC_ADDR   0x3f100u
#define NVT_DLM_GCRC_ADDR   0x3f104u
#define NVT_BOOT_RDY_ADDR   0x3f10du
#define NVT_ILM_LEN_ADDR    0x3f118u
#define NVT_ILM_DES_ADDR    0x3f128u
#define NVT_DLM_DES_ADDR    0x3f12cu
#define NVT_DLM_LEN_ADDR    0x3f130u
#define NVT_BLD_CRC_FLAG    0x3f133u
#define NVT_BLD_CRC_EN      0x3f30eu
#define NVT_PID_ADDR        0x1f600u
#define NVT_STOP_CRC_ADDR   0x1f64eu

#define NVT_POLL_MS         16u
#define NVT_STALE_MS        150u

static uint64_t
nvtMsSince(uint64_t at)
{
	uint64_t ns;
	if (at == 0) {
		return UINT64_MAX;
	}
	absolutetime_to_nanoseconds(mach_absolute_time() - at, &ns);
	return ns / NSEC_PER_MSEC;
}

static uint32_t
dtU32(IOService *provider, const char *key, unsigned int index, uint32_t dflt)
{
	OSData *d = OSDynamicCast(OSData, provider->getProperty(key));
	return (d != NULL && d->getLength() >= 4 * (index + 1)) ?
	    ((const uint32_t *)d->getBytesNoCopy())[index] : dflt;
}

static int
hexNibble(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static uint32_t
parseHexBytes(const char **sp, uint8_t *out, uint32_t maxLen)
{
	const char *s = *sp;
	uint32_t n = 0;

	while (n < maxLen) {
		while (*s == ' ' || *s == '\t' || *s == ':') s++;
		int hi = hexNibble(s[0]);
		if (hi < 0) break;
		int lo = hexNibble(s[1]);
		if (lo < 0) break;
		out[n++] = (uint8_t)((hi << 4) | lo);
		s += 2;
	}
	*sp = s;
	return n;
}

class NT36525B : public MappleHIDTouch {
	OSDeclareDefaultStructors(NT36525B);

public:
	virtual bool start(IOService *provider) APPLE_KEXT_OVERRIDE;
	virtual void free(void) APPLE_KEXT_OVERRIDE;
	virtual IOWorkLoop *getWorkLoop(void) const APPLE_KEXT_OVERRIDE;

	void diag(char *out, size_t len);
	void linkCmd(const char *args, char *out, size_t outLen);

protected:
	virtual OSString *getProduct() APPLE_KEXT_OVERRIDE { return OSString::withCString("NT36525B"); }
	virtual UInt32 getVendorID() APPLE_KEXT_OVERRIDE { return 0x0603; }
	virtual UInt32 getProductID() APPLE_KEXT_OVERRIDE { return 0x3652; }

private:
	static void interruptOccurred(OSObject *owner, IOInterruptEventSource *src, int count);
	static void timerFired(OSObject *owner, IOTimerEventSource *src);

	inline uint32_t rd(uint32_t off) { return *(volatile uint32_t *)(fGPIO + off); }
	inline void wr(uint32_t off, uint32_t v)
	{
		*(volatile uint32_t *)(fGPIO + off) = v;
		__asm__ volatile ("dsb sy" ::: "memory");
	}
	inline void pinSet(uint32_t pin, bool high)
	{
		wr((high ? GPIO_DOUT_SET : GPIO_DOUT_CLR) + 0x10u * (pin / 32u), 1u << (pin % 32u));
	}
	inline uint32_t pinGet(uint32_t pin)
	{
		return (rd(GPIO_DIN + 0x10u * (pin / 32u)) >> (pin % 32u)) & 1u;
	}
	void pinMode(uint32_t pin, uint32_t func);
	void pinsGPIO(void);
	void pinsHW(void);
	void rstSet(bool high);
	void rstPulse(void);

	void spiXfer(const uint8_t *tx, uint32_t txLen, uint8_t *rx, uint32_t rxLen);
	void setPage(uint32_t addr);
	void writeReg(uint32_t addr, uint8_t val);
	void writeBytes(uint32_t addr, const uint8_t *data, uint32_t len);
	void readBytes(uint32_t addr, uint8_t *data, uint32_t len);
	void readBytesNoPage(uint32_t addr, uint8_t *data, uint32_t len);
	void swResetIdle(void);
	void bootloaderReset(void);
	void setBldCrcBank(uint32_t desReg, uint32_t sramAddr, uint32_t lenReg, uint32_t lenMinus1, uint32_t crcReg, uint32_t crc);
	int hostCmd(uint8_t cmd, uint8_t *lastVal);
	int downloadHwCrc(char *logBuf, size_t logLen, uint8_t hostCmdInit, bool readCrcRegs);
	uint8_t readResetState(void);
	int downloadBin(char *logBuf, size_t logLen);
	int readReport(void);
	void liftAll(void);

	IOWorkLoop             *fWorkLoop;
	IOInterruptEventSource *fInterrupt;
	IOTimerEventSource     *fTimer;
	IOMemoryMap            *fGPIOMap;
	IOLock                 *fBusLock;
	vm_offset_t             fGPIO;

	uint32_t                fMO, fMI, fCLK, fCS, fRST, fINT;
	uint32_t                fMaxX, fMaxY, fPanelW, fPanelH;
	uint32_t                fLog;
	bool                    fGPIOMode;
	bool                    fPolling;
	bool                    fFWLoaded;
	bool                    fIrqEnabled;
	uint32_t                fIrqs, fReports, fBad, fWdt, fDownMap;
	uint32_t                fLastX[NVT_FINGERS], fLastY[NVT_FINGERS];
	uint64_t                fLastIrqAt, fLastReportAt;

	uint8_t                *fFWBuf;
	uint32_t                fFWLen;
	uint32_t                fLastResetState;
};

OSDefineMetaClassAndStructors(NT36525B, MappleHIDTouch);

static NT36525B *gNVT;

IOWorkLoop *
NT36525B::getWorkLoop(void) const
{
	return fWorkLoop;
}

void
NT36525B::pinMode(uint32_t pin, uint32_t func)
{
	uint32_t reg = GPIO_MODE + 0x10u * (pin / 8u);
	uint32_t shift = (pin % 8u) * 4u;
	wr(reg, (rd(reg) & ~(0xfu << shift)) | (func << shift));
}

void
NT36525B::pinsGPIO(void)
{
	pinSet(fCS, true);
	pinSet(fCLK, false);
	pinSet(fMO, false);
	wr(GPIO_DIR_SET + 0x10u * (fCS / 32u), 1u << (fCS % 32u));
	wr(GPIO_DIR_SET + 0x10u * (fCLK / 32u), 1u << (fCLK % 32u));
	wr(GPIO_DIR_SET + 0x10u * (fMO / 32u), 1u << (fMO % 32u));
	wr(GPIO_DIR_CLR + 0x10u * (fMI / 32u), 1u << (fMI % 32u));
	pinMode(fCS, 0);
	pinMode(fCLK, 0);
	pinMode(fMO, 0);
	pinMode(fMI, 0);
	fGPIOMode = true;
}

void
NT36525B::pinsHW(void)
{
	pinMode(fMI, 1);
	pinMode(fCS, 1);
	pinMode(fMO, 1);
	pinMode(fCLK, 1);
	fGPIOMode = false;
}

void
NT36525B::rstSet(bool high)
{
	pinSet(fRST, high);
	wr(GPIO_DIR_SET + 0x10u * (fRST / 32u), 1u << (fRST % 32u));
	pinMode(fRST, 0);
}

void
NT36525B::rstPulse(void)
{
	rstSet(true);
	IOSleep(5);
	rstSet(false);
	IOSleep(10);
	rstSet(true);
	IOSleep(20);
}

/* Full-duplex SPI mode 0, MSB first, bit-banged on GPIO 21..24. */
void
NT36525B::spiXfer(const uint8_t *tx, uint32_t txLen, uint8_t *rx, uint32_t totalLen)
{
	if (!fGPIOMode) {
		pinsGPIO();
	}
	pinSet(fCS, false);
	(void)pinGet(fMI);
	for (uint32_t i = 0; i < totalLen; i++) {
		uint8_t out = (tx != NULL && i < txLen) ? tx[i] : 0;
		uint8_t in = 0;

		for (int bit = 7; bit >= 0; bit--) {
			pinSet(fMO, (out >> bit) & 1u);
			pinSet(fCLK, true);
			in = (uint8_t)((in << 1) | pinGet(fMI));
			pinSet(fCLK, false);
			(void)pinGet(fMI);
		}
		if (rx != NULL) {
			rx[i] = in;
		}
	}
	pinSet(fCS, true);
	(void)pinGet(fMI);
}

void
NT36525B::setPage(uint32_t addr)
{
	uint8_t buf[3] = {
		0xff,
		(uint8_t)((addr >> 15) & 0xffu),
		(uint8_t)((addr >> 7) & 0xffu),
	};
	spiXfer(buf, 3, NULL, 3);
}

void
NT36525B::writeReg(uint32_t addr, uint8_t val)
{
	uint8_t buf[2] = { NVT_SPI_WR(addr & 0x7fu), val };
	setPage(addr);
	spiXfer(buf, 2, NULL, 2);
}

/* Write arbitrary bytes starting at addr, splitting at 128-byte page boundaries. */
void
NT36525B::writeBytes(uint32_t addr, const uint8_t *data, uint32_t len)
{
	static uint8_t tx[1 + 128];
	uint32_t off = 0;

	while (off < len) {
		uint32_t cur = addr + off;
		uint32_t pageRem = 128u - (cur & 0x7fu);
		uint32_t chunk = (len - off < pageRem) ? (len - off) : pageRem;

		setPage(cur);
		tx[0] = NVT_SPI_WR(cur & 0x7fu);
		memcpy(tx + 1, data + off, chunk);
		spiXfer(tx, 1u + chunk, NULL, 1u + chunk);
		off += chunk;
	}
}

/* Read len bytes starting at addr into data (handles Novatek 1 dummy byte after addr). */
void
NT36525B::readBytes(uint32_t addr, uint8_t *data, uint32_t len)
{
	static uint8_t rx[2 + 128];
	uint32_t off = 0;

	while (off < len) {
		uint32_t cur = addr + off;
		uint32_t pageRem = 128u - (cur & 0x7fu);
		uint32_t chunk = (len - off < pageRem) ? (len - off) : pageRem;
		uint8_t cmd = NVT_SPI_RD(cur & 0x7fu);

		setPage(cur);
		spiXfer(&cmd, 1, rx, 2u + chunk);
		memcpy(data + off, rx + 2, chunk);
		off += chunk;
	}
}

/* Read len bytes on the currently selected 128-byte page (no 0xFF page write). */
void
NT36525B::readBytesNoPage(uint32_t addr, uint8_t *data, uint32_t len)
{
	static uint8_t rx[2 + 128];
	uint32_t chunk = (len > 128u) ? 128u : len;
	uint8_t cmd = NVT_SPI_RD(addr & 0x7fu);

	spiXfer(&cmd, 1, rx, 2u + chunk);
	memcpy(data, rx + 2, chunk);
}

void
NT36525B::swResetIdle(void)
{
	writeReg(NVT_SWRST_N8_ADDR, 0xaa);
	IOSleep(5);
}

void
NT36525B::bootloaderReset(void)
{
	/* Exact sequence from Oppo A31 stock kernel nvt_bootloader_reset_noflash (0xa20170):
	 * set page 0x3f0fe, write 0x69, sleep ~22 ms. */
	writeReg(NVT_SWRST_N8_ADDR, 0x69);
	IOSleep(25);
}

void
NT36525B::setBldCrcBank(uint32_t desReg, uint32_t sramAddr, uint32_t lenReg, uint32_t lenMinus1, uint32_t crcReg, uint32_t crc)
{
	uint8_t b4[4];
	b4[0] = (uint8_t)sramAddr;
	b4[1] = (uint8_t)(sramAddr >> 8);
	b4[2] = (uint8_t)(sramAddr >> 16);
	writeBytes(desReg, b4, 3);

	b4[0] = (uint8_t)lenMinus1;
	b4[1] = (uint8_t)(lenMinus1 >> 8);
	b4[2] = (uint8_t)(lenMinus1 >> 16);
	writeBytes(lenReg, b4, 3);

	b4[0] = (uint8_t)crc;
	b4[1] = (uint8_t)(crc >> 8);
	b4[2] = (uint8_t)(crc >> 16);
	b4[3] = (uint8_t)(crc >> 24);
	writeBytes(crcReg, b4, 4);
}

static uint32_t
nvtRdU32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Send HOST_CMD (0x21c50 = cmd) and poll until 0x21c50 clears to 0x00 (matches stock 0xa2678c). */
int
NT36525B::hostCmd(uint8_t cmd, uint8_t *lastVal)
{
	uint8_t v = 0xff;
	setPage(NVT_EVENT_BUF_ADDR);
	for (int i = 0; i < 20; i++) {
		uint8_t wr[2] = { NVT_SPI_WR(0x50u), cmd };
		spiXfer(wr, 2, NULL, 2);
		IOSleep(35);
		readBytesNoPage(NVT_EVENT_BUF_ADDR + 0x50u, &v, 1);
		if (v == 0x00) {
			if (lastVal != NULL) *lastVal = v;
			return 0;
		}
	}
	if (lastVal != NULL) *lastVal = v;
	return -1;
}

/*
 * Exact Download_Firmware_HW_CRC sequence from Oppo A31 stock kernel (0xa25ca4..0xa260d0).
 * Expects fFWBuf to hold the raw Novatek binary (with 0x50-byte FwUp header stripped).
 * Automatically reads ILM (0x00..0x0f), DLM (0x10..0x1f), OVL0 (0x30..0x3f), OVL1 (0x40..0x4f).
 */
int
NT36525B::downloadHwCrc(char *logBuf, size_t logLen, uint8_t hostCmdInit, bool readCrcRegs)
{
	if (fFWBuf == NULL || fFWLen < 0x100) {
		snprintf(logBuf, logLen, "nvt hw_dl: fw buffer empty (%uB)\n", fFWLen);
		return -1;
	}
	uint32_t ilm_bin  = nvtRdU32(fFWBuf + 0x00);
	uint32_t ilm_sram = nvtRdU32(fFWBuf + 0x04);
	uint32_t ilm_len1 = nvtRdU32(fFWBuf + 0x08); /* len - 1 */
	uint32_t dlm_bin  = nvtRdU32(fFWBuf + 0x0c);
	uint32_t dlm_sram = nvtRdU32(fFWBuf + 0x10);
	uint32_t dlm_len1 = nvtRdU32(fFWBuf + 0x14); /* len - 1 */
	uint32_t ilm_gcrc = nvtRdU32(fFWBuf + 0x18);
	uint32_t dlm_gcrc = nvtRdU32(fFWBuf + 0x1c);

	uint32_t ovl0_sram = nvtRdU32(fFWBuf + 0x30);
	uint32_t ovl0_len1 = nvtRdU32(fFWBuf + 0x34);
	uint32_t ovl0_bin  = nvtRdU32(fFWBuf + 0x38);
	uint32_t ovl1_sram = nvtRdU32(fFWBuf + 0x40);
	uint32_t ovl1_len1 = nvtRdU32(fFWBuf + 0x44);
	uint32_t ovl1_bin  = nvtRdU32(fFWBuf + 0x48);

	if (ilm_bin + ilm_len1 + 1u > fFWLen || dlm_bin + dlm_len1 + 1u > fFWLen) {
		snprintf(logBuf, logLen, "nvt hw_dl: bad hdr ilm=(%#x+%#x) dlm=(%#x+%#x) fwlen=%#x\n",
		    ilm_bin, ilm_len1 + 1u, dlm_bin, dlm_len1 + 1u, fFWLen);
		return -2;
	}

	/* Step 1: nvt_bootloader_reset_noflash() */
	bootloaderReset();

	/* Step 2: Write ILM, DLM, Info-0/1 tables from DLM header, and any present overlays into SRAM */
	writeBytes(ilm_sram, fFWBuf + ilm_bin, ilm_len1 + 1u);
	writeBytes(dlm_sram, fFWBuf + dlm_bin, dlm_len1 + 1u);
	/* DLM starts with two 16-byte descriptors (sram, len-1, bin, crc) for table0/table1 */
	if (dlm_len1 + 1u >= 0x20u) {
		for (int ti = 0; ti < 2; ti++) {
			const uint8_t *td = fFWBuf + dlm_bin + ti * 0x10;
			uint32_t ts = nvtRdU32(td + 0);
			uint32_t tl1 = nvtRdU32(td + 4);
			uint32_t tb = nvtRdU32(td + 8);
			if (tl1 != 0 && tl1 < 0x10000u && tb + tl1 + 1u <= fFWLen) {
				writeBytes(ts, fFWBuf + tb, tl1 + 1u);
			}
		}
	}
	if (ovl0_len1 != 0 && ovl0_bin + ovl0_len1 + 1u <= fFWLen) {
		writeBytes(ovl0_sram, fFWBuf + ovl0_bin, ovl0_len1 + 1u);
	}
	if (ovl1_len1 != 0 && ovl1_bin + ovl1_len1 + 1u <= fFWLen) {
		writeBytes(ovl1_sram, fFWBuf + ovl1_bin, ovl1_len1 + 1u);
	}

	/* Step 3: Set BLD HW CRC banks (ILM & DLM) */
	setBldCrcBank(NVT_ILM_DES_ADDR, ilm_sram, NVT_ILM_LEN_ADDR, ilm_len1, NVT_ILM_GCRC_ADDR, ilm_gcrc);
	setBldCrcBank(NVT_DLM_DES_ADDR, dlm_sram, NVT_DLM_LEN_ADDR, dlm_len1, NVT_DLM_GCRC_ADDR, dlm_gcrc);

	/* Step 4: Enable BLD CRC (0x3f30e |= 0x80) */
	uint8_t bld_en = 0;
	readBytes(NVT_BLD_CRC_EN, &bld_en, 1);
	writeReg(NVT_BLD_CRC_EN, (uint8_t)(bld_en | 0x80u));

	/* Step 5: Clear reset complete (0x21c60 = 0x00) and set HOST_CMD (0x21c50 = hostCmdInit).
	 * Stock kernel writes 0xAE at 0xa25f04; live test with 0x00 hit 0xA3 directly. */
	writeReg(NVT_EVENT_BUF_ADDR + 0x60u, 0x00);
	writeReg(NVT_EVENT_BUF_ADDR + 0x50u, hostCmdInit);

	/* Step 6: Trigger BOOT_RDY (0x3f10d = 0x01), wait 20 ms, switch back to 0x21c00 once
	 * and STAY on page 0x21c00 (matching stock 0xa25fdc..0xa26024). */
	writeReg(NVT_BOOT_RDY_ADDR, 0x01);
	IOSleep(20);
	setPage(NVT_EVENT_BUF_ADDR);

	uint8_t st = 0, crc_flag = 0, r_ilm[4] = {0}, r_dlm[4] = {0}, fwi[2] = {0};
	uint8_t evt6[6] = {0}, st6[6] = {0};
	size_t pos = 0;
	static const uint32_t delays[8] = { 0, 10, 20, 40, 80, 150, 200, 300 };
	uint32_t elapsed = 20;
	char hist[768];
	size_t hpos = 0;
	hist[0] = '\0';

	for (int i = 0; i < 8; i++) {
		if (delays[i] > 0) {
			IOSleep(delays[i]);
			elapsed += delays[i];
		}
		uint8_t iv = (uint8_t)pinGet(fINT);
		readBytesNoPage(NVT_EVENT_BUF_ADDR, evt6, 6);
		readBytesNoPage(NVT_EVENT_BUF_ADDR + 0x60u, st6, 6);
		st = st6[0];
		fLastResetState = st;
		if (hpos + 48 < sizeof(hist)) {
			hpos += (size_t)snprintf(hist + hpos, sizeof(hist) - hpos,
			    " %ums:%02x/%02x%02x/i%u", elapsed, st, evt6[0], evt6[1], iv);
		}
	}
	readBytesNoPage(NVT_EVENT_BUF_ADDR + 0x78u, fwi, 2);

	fFWLoaded = (st >= 0xa0u && st <= 0xafu);
	/* Match stock 0xa26024: only switch away to read 0x3f133/0x3f120/0x3f124 on failure or if requested. */
	if (readCrcRegs || !fFWLoaded) {
		readBytes(NVT_BLD_CRC_FLAG, &crc_flag, 1);
		readBytes(0x3f120u, r_ilm, 4);
		readBytes(0x3f124u, r_dlm, 4);
		setPage(NVT_EVENT_BUF_ADDR);
		pos += (size_t)snprintf(logBuf + pos, logLen - pos,
		    "nvt hw_dl(hc=%02x): st=%#x (%s) crc=%#x r_ilm=%08x r_dlm=%08x fwi=%02x,%02x\n  hist:%s\n",
		    hostCmdInit, st, fFWLoaded ? "READY" : "NOT_READY", crc_flag,
		    nvtRdU32(r_ilm), nvtRdU32(r_dlm), fwi[0], fwi[1], hist);
	} else {
		pos += (size_t)snprintf(logBuf + pos, logLen - pos,
		    "nvt hw_dl(hc=%02x): st=%#x (%s) fwi=%02x,%02x (stayed on 0x21c00)\n  hist:%s\n",
		    hostCmdInit, st, fFWLoaded ? "READY" : "NOT_READY", fwi[0], fwi[1], hist);
	}
	(void)pos;
	return fFWLoaded ? 0 : -3;
}

uint8_t
NT36525B::readResetState(void)
{
	uint8_t st = 0;
	readBytes(NVT_EVENT_BUF_ADDR + 0x60u, &st, 1);
	fLastResetState = st;
	return st;
}

/*
 * Parse Novatek host-download BIN header (standard nt36xxx format):
 *   Offset 0x00..0x3F: header
 *   At 0x20: bin_map table starts? On NT36525B / NT36672A OPPO firmware,
 *   the binary is parsed from the trailing/partition table at 0x00..0xFF.
 *   We check standard NT36xxx partition layout:
 *     - header[0x34..0x35] = partition count (or fixed ILM/DLM offsets)
 *   For bring-up safety, we dump header bytes if signature doesn't match.
 */
int
NT36525B::downloadBin(char *logBuf, size_t logLen)
{
	size_t pos = 0;

	if (fFWBuf == NULL || fFWLen < 0x100) {
		snprintf(logBuf, logLen, "nvt: fw buffer empty (%u bytes)\n", fFWLen);
		return -1;
	}
	/* Ensure reset is released and stop CRC reboot */
	rstPulse();
	swResetIdle();
	writeReg(NVT_STOP_CRC_ADDR, 0xa5);
	IOSleep(5);

	/* Standard NT36xxx no-flash partition header check (4-byte entries at 0x00..0xFF):
	 *   offset 0x00: "NVT" or version header, partition info starts at 0x28:
	 *   For NT36xxx bin_map (11 bytes each or 20 bytes each), OPPO nt36525b
	 *   uses ILM/DLM blocks. First try standard bin_header:
	 *     bytes 0x100..0x103 = ILM/DLM map if not matched we report raw hdr.
	 */
	uint32_t ilm_sram = 0x00000u, ilm_len = 0, ilm_bin = 0, ilm_crc = 0;
	uint32_t dlm_sram = 0x20000u, dlm_len = 0, dlm_bin = 0, dlm_crc = 0;
	uint32_t parts = fFWBuf[0x34];

	if (parts == 0 || parts > 16) {
		/* Try common fixed offset layout check from header bytes */
		pos += (size_t)snprintf(logBuf + pos, logLen - pos,
		    "nvt: len=%u hdr[0..15]=%02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x parts=%u\n",
		    fFWLen,
		    fFWBuf[0], fFWBuf[1], fFWBuf[2], fFWBuf[3],
		    fFWBuf[4], fFWBuf[5], fFWBuf[6], fFWBuf[7],
		    fFWBuf[8], fFWBuf[9], fFWBuf[10], fFWBuf[11],
		    fFWBuf[12], fFWBuf[13], fFWBuf[14], fFWBuf[15],
		    parts);
		return -2;
	}

	/* Parse standard 14-byte bin_map entries starting at 0x50 (or 0x40). */
	uint32_t base = (fFWBuf[0x40] != 0) ? 0x40u : 0x50u;
	uint32_t entrySz = 14u;
	if (fFWBuf[0x35] != 0) {
		entrySz = 16u;
	}
	for (uint32_t i = 0; i < parts && base + (i + 1u) * entrySz <= 0x200u; i++) {
		const uint8_t *e = fFWBuf + base + i * entrySz;
		uint32_t sram = (uint32_t)e[0] | ((uint32_t)e[1] << 8) | ((uint32_t)e[2] << 16) | ((uint32_t)e[3] << 24);
		uint32_t sz   = (uint32_t)e[4] | ((uint32_t)e[5] << 8) | ((uint32_t)e[6] << 16) | ((uint32_t)e[7] << 24);
		uint32_t boff = (uint32_t)e[8] | ((uint32_t)e[9] << 8) | ((uint32_t)e[10] << 16) | ((uint32_t)e[11] << 24);
		if (i == 0) {
			ilm_sram = sram; ilm_len = sz; ilm_bin = boff;
		} else if (i == 1) {
			dlm_sram = sram; dlm_len = sz; dlm_bin = boff;
		}
	}
	if (ilm_len == 0 || ilm_bin + ilm_len > fFWLen || dlm_bin + dlm_len > fFWLen) {
		pos += (size_t)snprintf(logBuf + pos, logLen - pos,
		    "nvt: parsed bad map parts=%u base=%#x esz=%u ilm=(%#x,%#x,%#x) dlm=(%#x,%#x,%#x) len=%u\n",
		    parts, base, entrySz, ilm_sram, ilm_len, ilm_bin, dlm_sram, dlm_len, dlm_bin, fFWLen);
		return -3;
	}

	/* Upload ILM & DLM */
	writeBytes(ilm_sram, fFWBuf + ilm_bin, ilm_len);
	if (dlm_len > 0) {
		writeBytes(dlm_sram, fFWBuf + dlm_bin, dlm_len);
	}
	/* Write lengths, destinations, disable CRC check for initial bring-up, signal boot ready */
	uint8_t b4[4];
	b4[0] = (uint8_t)ilm_sram; b4[1] = (uint8_t)(ilm_sram >> 8); b4[2] = (uint8_t)(ilm_sram >> 16); b4[3] = 0;
	writeBytes(NVT_ILM_DES_ADDR, b4, 3);
	b4[0] = (uint8_t)ilm_len; b4[1] = (uint8_t)(ilm_len >> 8); b4[2] = (uint8_t)(ilm_len >> 16);
	writeBytes(NVT_ILM_LEN_ADDR, b4, 3);
	b4[0] = (uint8_t)dlm_sram; b4[1] = (uint8_t)(dlm_sram >> 8); b4[2] = (uint8_t)(dlm_sram >> 16);
	writeBytes(NVT_DLM_DES_ADDR, b4, 3);
	b4[0] = (uint8_t)dlm_len; b4[1] = (uint8_t)(dlm_len >> 8); b4[2] = (uint8_t)(dlm_len >> 16);
	writeBytes(NVT_DLM_LEN_ADDR, b4, 3);
	(void)ilm_crc;
	(void)dlm_crc;
	writeReg(NVT_BLD_CRC_EN, 0x00);
	writeReg(NVT_BOOT_RDY_ADDR, 0x01);

	uint8_t st = 0;
	for (int i = 0; i < 40; i++) {
		IOSleep(10);
		st = readResetState();
		if (st >= 0xa0) {
			break;
		}
	}
	fFWLoaded = (st >= 0xa0);
	snprintf(logBuf, logLen,
	    "nvt: downloaded ilm=%#x(%u) dlm=%#x(%u) -> reset_state=%#x (%s)\n",
	    ilm_sram, ilm_len, dlm_sram, dlm_len, st, fFWLoaded ? "READY" : "NOT_READY");
	return fFWLoaded ? 0 : -4;
}

void
NT36525B::liftAll(void)
{
	for (uint32_t f = 0; f < NVT_FINGERS; f++) {
		if (fDownMap & (1u << f)) {
			touch((int)f, false, (int)fLastX[f], (int)fLastY[f]);
		}
	}
	fDownMap = 0;
}

int
NT36525B::readReport(void)
{
	uint8_t buf[NVT_POINT_LEN];
	uint32_t newMap = 0;

	IOLockLock(fBusLock);
	setPage(NVT_EVENT_BUF_ADDR);
	readBytesNoPage(NVT_EVENT_BUF_ADDR, buf, NVT_POINT_LEN);
	IOLockUnlock(fBusLock);

	/* Match stock nvt_ts_work_func (0xa22070..0xa2212c):
	 * detect WDT / FW-reset pattern (0xFD/0xFE) and 0x77 init pattern cleanly. */
	if (((uint8_t)(buf[0] + 3u) <= 1u) &&
	    ((uint8_t)(buf[1] + 3u) <= 1u) &&
	    ((uint8_t)(buf[2] + 3u) <= 1u) &&
	    ((uint8_t)(buf[3] + 3u) <= 1u) &&
	    ((uint8_t)(buf[4] + 3u) <= 1u) &&
	    ((uint8_t)(buf[5] + 3u) <= 1u)) {
		fWdt++;
		return -1;
	}
	if ((buf[0] == 0x77 && buf[1] == 0x77 && buf[2] == 0x77 &&
	     buf[3] == 0x77 && buf[4] == 0x77 && buf[5] == 0x77) ||
	    (buf[0] == 0x00 && buf[1] == 0x00 && buf[2] == 0x00) ||
	    (buf[0] == 0xff && buf[1] == 0xff && buf[2] == 0xff)) {
		fBad++;
		return -1;
	}

	fReports++;
	fLastReportAt = mach_absolute_time();

	for (uint32_t i = 0; i < NVT_FINGERS; i++) {
		uint32_t pos = 6u * i;
		uint8_t id = (uint8_t)(buf[pos] >> 3);
		uint8_t status = (uint8_t)(buf[pos] & 0x07u);

		if (id == 0 || id > NVT_FINGERS) {
			continue;
		}
		if (status == 0x01u || status == 0x02u) {
			uint32_t f = id - 1u;
			uint32_t x = ((uint32_t)buf[pos + 1] << 4) | (uint32_t)(buf[pos + 3] >> 4);
			uint32_t y = ((uint32_t)buf[pos + 2] << 4) | (uint32_t)(buf[pos + 3] & 0x0fu);

			if (fMaxX > 0 && fPanelW > 0 && fMaxX != fPanelW - 1u) {
				x = (x * (fPanelW - 1u)) / fMaxX;
			}
			if (fMaxY > 0 && fPanelH > 0 && fMaxY != fPanelH - 1u) {
				y = (y * (fPanelH - 1u)) / fMaxY;
			}
			if (x >= fPanelW) x = fPanelW - 1u;
			if (y >= fPanelH) y = fPanelH - 1u;

			newMap |= (1u << f);
			fLastX[f] = x;
			fLastY[f] = y;
			if (fLog && !(fDownMap & (1u << f))) {
				IOLog("NVT: f%u down %u,%u\n", f, x, y);
			}
			touch((int)f, true, (int)x, (int)y);
		}
	}

	for (uint32_t f = 0; f < NVT_FINGERS; f++) {
		if ((fDownMap & (1u << f)) && !(newMap & (1u << f))) {
			if (fLog) {
				IOLog("NVT: f%u up %u,%u\n", f, fLastX[f], fLastY[f]);
			}
			touch((int)f, false, (int)fLastX[f], (int)fLastY[f]);
		}
	}
	fDownMap = newMap;
	return (int)newMap;
}

bool
NT36525B::start(IOService *provider)
{
	uint32_t on = 1;

	PE_parse_boot_argn("mp_nvt_touch", &on, sizeof(on));
	if (!on) {
		return false;
	}
	PE_parse_boot_argn_alias("mp_touchlog", "touchlog", &fLog, sizeof(fLog));

	fMO = NVT_PIN_MO;
	fMI = NVT_PIN_MI;
	fCLK = NVT_PIN_CLK;
	fCS = NVT_PIN_CS;
	fRST = dtU32(provider, "reset-gpio", 0, NVT_PIN_RST);
	fINT = dtU32(provider, "interrupts", 0, NVT_PIN_INT);
	fMaxX = dtU32(provider, "max-x", 0, 719);
	fMaxY = dtU32(provider, "max-y", 0, 1599);
	fPanelW = dtU32(provider, "panel-size", 0, 720);
	fPanelH = dtU32(provider, "panel-size", 1, 1600);

	fBusLock = IOLockAlloc();
	fWorkLoop = IOWorkLoop::workLoop();
	MTKGPIO *gpio = MTKGPIO::wait();
	if (gpio != NULL) {
		fGPIOMap = gpio->getProvider()->mapDeviceMemoryWithIndex(0);
	}
	if (fBusLock == NULL || fWorkLoop == NULL || fGPIOMap == NULL) {
		IOLog("NVT: missing GPIO, lock or work loop\n");
		return false;
	}
	fGPIO = (vm_offset_t)fGPIOMap->getVirtualAddress();
	fFWBuf = (uint8_t *)IOMalloc(NVT_FW_MAX);
	fFWLen = 0;

	/* Do NOT toggle lcd-reset-gpio (45). Start with SPI pins kept in their LK mode
	 * until user probes or loads firmware via USB link / boot. */
	fGPIOMode = false;
	IOLog("NVT: NF_NT36525B ready (RST=%u INT=%u SPI=GPIO%u/%u/%u/%u panel=%ux%u%s)\n",
	    fRST, fINT, fMI, fCS, fMO, fCLK, fPanelW, fPanelH, fLog ? ", touchlog" : "");

	if (!MappleHIDTouch::start(provider)) {
		return false;
	}

	fTimer = IOTimerEventSource::timerEventSource(this, &NT36525B::timerFired);
	if (fTimer != NULL && fWorkLoop->addEventSource(fTimer) != kIOReturnSuccess) {
		fTimer->release();
		fTimer = NULL;
	}
	fInterrupt = IOInterruptEventSource::interruptEventSource(this, &NT36525B::interruptOccurred, provider, 0);
	if (fInterrupt != NULL && fWorkLoop->addEventSource(fInterrupt) == kIOReturnSuccess) {
		fIrqEnabled = true;
	} else {
		IOLog("NVT: EINT %u unavailable (polling still available)\n", fINT);
		if (fInterrupt != NULL) {
			fInterrupt->release();
			fInterrupt = NULL;
		}
	}

	gNVT = this;
	return true;
}

void
NT36525B::free(void)
{
	if (fInterrupt != NULL) {
		fInterrupt->disable();
		if (fWorkLoop != NULL) fWorkLoop->removeEventSource(fInterrupt);
	}
	if (fTimer != NULL) {
		fTimer->cancelTimeout();
		if (fWorkLoop != NULL) fWorkLoop->removeEventSource(fTimer);
	}
	OSSafeReleaseNULL(fInterrupt);
	OSSafeReleaseNULL(fTimer);
	OSSafeReleaseNULL(fGPIOMap);
	if (fFWBuf != NULL) {
		IOFree(fFWBuf, NVT_FW_MAX);
		fFWBuf = NULL;
	}
	if (fBusLock != NULL) {
		IOLockFree(fBusLock);
		fBusLock = NULL;
	}
	MappleHIDTouch::free();
	OSSafeReleaseNULL(fWorkLoop);
}

void
NT36525B::interruptOccurred(OSObject *owner, IOInterruptEventSource *src __unused, int count __unused)
{
	NT36525B *self = OSDynamicCast(NT36525B, owner);
	if (self != NULL && self->fFWLoaded) {
		self->fIrqs++;
		self->fLastIrqAt = mach_absolute_time();
		self->readReport();
	}
}

void
NT36525B::timerFired(OSObject *owner, IOTimerEventSource *src __unused)
{
	NT36525B *self = OSDynamicCast(NT36525B, owner);
	if (self == NULL) {
		return;
	}
	if (self->fPolling) {
		self->readReport();
		self->fTimer->setTimeoutMS(NVT_POLL_MS);
	}
}

void
NT36525B::diag(char *out, size_t len)
{
	snprintf(out, len,
	    "touch: NT36525B RST=%u(%u) INT=%u(%s) mode=%s fw=%s(%uB) rst_st=%#x poll=%u irq_avail=%u irqs=%u reports=%u bad=%u wdt=%u last_irq=%llu ms last_rep=%llu ms\n",
	    fRST, pinGet(fRST), fINT, pinGet(fINT) ? "high" : "low",
	    fGPIOMode ? "gpio" : "hw",
	    fFWLoaded ? "loaded" : "none", fFWLen, fLastResetState,
	    fPolling ? 1u : 0u, fIrqEnabled ? 1u : 0u,
	    fIrqs, fReports, fBad, fWdt, nvtMsSince(fLastIrqAt), nvtMsSince(fLastReportAt));
}

void
NT36525B::linkCmd(const char *args, char *out, size_t outLen)
{
	while (*args == ' ') args++;
	if (*args == '\0' || strncmp(args, "status", 6) == 0) {
		diag(out, outLen);
	} else if (strncmp(args, "probe", 5) == 0) {
		uint8_t pid[6] = { 0 }, evt[16] = { 0 }, st = 0, swrst = 0;
		IOLockLock(fBusLock);
		readBytes(NVT_PID_ADDR, pid, 6);
		readBytes(NVT_SWRST_N8_ADDR, &swrst, 1);
		readBytes(NVT_EVENT_BUF_ADDR, evt, 16);
		st = readResetState();
		IOLockUnlock(fBusLock);
		snprintf(out, outLen,
		    "nvt probe: RST=%u INT=%u mode=%s swrst=%02x rst_st=%02x pid=%02x%02x%02x%02x%02x%02x "
		    "evt=%02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x\n",
		    pinGet(fRST), pinGet(fINT), fGPIOMode ? "gpio" : "hw", swrst, st,
		    pid[0], pid[1], pid[2], pid[3], pid[4], pid[5],
		    evt[0], evt[1], evt[2], evt[3], evt[4], evt[5], evt[6], evt[7],
		    evt[8], evt[9], evt[10], evt[11], evt[12], evt[13], evt[14], evt[15]);
	} else if (strncmp(args, "reset", 5) == 0) {
		const char *p = args + 5;
		while (*p == ' ') p++;
		IOLockLock(fBusLock);
		if (strncmp(p, "pulse", 5) == 0) {
			rstPulse();
		} else if (*p == '0') {
			rstSet(false);
		} else if (*p == '1') {
			rstSet(true);
		}
		IOLockUnlock(fBusLock);
		snprintf(out, outLen, "nvt reset: GPIO %u = %u, INT = %u\n", fRST, pinGet(fRST), pinGet(fINT));
	} else if (strncmp(args, "mode", 4) == 0) {
		const char *p = args + 4;
		while (*p == ' ') p++;
		IOLockLock(fBusLock);
		if (strncmp(p, "gpio", 4) == 0) {
			pinsGPIO();
		} else if (strncmp(p, "hw", 2) == 0) {
			pinsHW();
		}
		IOLockUnlock(fBusLock);
		snprintf(out, outLen, "nvt mode: %s\n", fGPIOMode ? "gpio" : "hw");
	} else if (strncmp(args, "xfer", 4) == 0) {
		const char *p = args + 4;
		uint8_t tx[132], rx[132];
		uint32_t n = parseHexBytes(&p, tx, sizeof(tx));
		if (n == 0) {
			snprintf(out, outLen, "nvt xfer HEX...\n");
			return;
		}
		IOLockLock(fBusLock);
		spiXfer(tx, n, rx, n);
		IOLockUnlock(fBusLock);
		size_t pos = (size_t)snprintf(out, outLen, "nvt rx:");
		for (uint32_t i = 0; i < n && pos + 4 < outLen; i++) {
			pos += (size_t)snprintf(out + pos, outLen - pos, " %02x", rx[i]);
		}
		snprintf(out + pos, outLen - pos, "\n");
	} else if (strncmp(args, "poll", 4) == 0) {
		const char *p = args + 4;
		while (*p == ' ') p++;
		if (strncmp(p, "on", 2) == 0 && fTimer != NULL) {
			fPolling = true;
			fTimer->setTimeoutMS(NVT_POLL_MS);
		} else if (strncmp(p, "off", 3) == 0) {
			fPolling = false;
			if (fTimer != NULL) fTimer->cancelTimeout();
			liftAll();
		}
		snprintf(out, outLen, "nvt poll: %s\n", fPolling ? "on" : "off");
	} else if (strncmp(args, "irq", 3) == 0) {
		const char *p = args + 3;
		while (*p == ' ') p++;
		if (fInterrupt != NULL) {
			if (strncmp(p, "on", 2) == 0) {
				fInterrupt->enable();
				snprintf(out, outLen, "nvt irq: enabled\n");
			} else if (strncmp(p, "off", 3) == 0) {
				fInterrupt->disable();
				snprintf(out, outLen, "nvt irq: disabled\n");
			} else {
				snprintf(out, outLen, "nvt irq on|off\n");
			}
		} else {
			snprintf(out, outLen, "nvt irq: unavailable\n");
		}
	} else if (strncmp(args, "fwreset", 7) == 0) {
		fFWLen = 0;
		fFWLoaded = false;
		snprintf(out, outLen, "nvt fwbuf cleared\n");
	} else if (strncmp(args, "fwbuf", 5) == 0) {
		if (fFWBuf == NULL) {
			snprintf(out, outLen, "nvt: no fwbuf\n");
			return;
		}
		const char *p = args + 5;
		while (*p == ' ') p++;
		uint32_t off = 0;
		while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F') || *p == 'x' || *p == 'X') {
			if (*p == 'x' || *p == 'X') { p++; continue; }
			int d = hexNibble(*p++);
			if (d < 0) break;
			off = (off << 4) | (uint32_t)d;
		}
		if (off >= NVT_FW_MAX) {
			snprintf(out, outLen, "nvt fwbuf: bad off %#x\n", off);
			return;
		}
		uint32_t max = NVT_FW_MAX - off;
		if (max > 1536u) max = 1536u;
		uint32_t n = parseHexBytes(&p, fFWBuf + off, max);
		if (off + n > fFWLen) fFWLen = off + n;
		snprintf(out, outLen, "nvt fwbuf: +%u @ %#x (total %u)\n", n, off, fFWLen);
	} else if (strncmp(args, "fwcrc", 5) == 0) {
		uint32_t sum = 0;
		for (uint32_t i = 0; i < fFWLen; i++) sum += fFWBuf[i];
		snprintf(out, outLen, "nvt fwcrc: len=%u sum=%#x\n", fFWLen, sum);
	} else if (strncmp(args, "hw_dl", 5) == 0) {
		const char *p = args + 5;
		uint8_t hc = 0x00;
		bool readCrc = false;
		while (*p != '\0') {
			while (*p == ' ') p++;
			if (strncmp(p, "ae", 2) == 0) { hc = 0xae; p += 2; }
			else if (strncmp(p, "crc", 3) == 0) { readCrc = true; p += 3; }
			else break;
		}
		/* Do NOT auto-enable IRQ inside hw_dl; use "nvt irq on" after verifying stability. */
		if (fInterrupt != NULL) {
			fInterrupt->disable();
		}
		IOLockLock(fBusLock);
		(void)downloadHwCrc(out, outLen, hc, readCrc);
		IOLockUnlock(fBusLock);
	} else if (strncmp(args, "watch", 5) == 0) {
		const char *p = args + 5;
		while (*p == ' ') p++;
		uint32_t ms = 1500;
		if (*p >= '0' && *p <= '9') {
			ms = 0;
			while (*p >= '0' && *p <= '9') ms = ms * 10u + (uint32_t)(*p++ - '0');
		}
		if (ms < 50u) ms = 50u;
		if (ms > 5000u) ms = 5000u;
		size_t pos = (size_t)snprintf(out, outLen, "nvt watch %ums:", ms);
		uint8_t prevSt = 0x55, prevE0 = 0x55, prevI = 2;
		uint32_t changes = 0;
		IOLockLock(fBusLock);
		setPage(NVT_EVENT_BUF_ADDR);
		for (uint32_t t = 0; t <= ms; t += 10u) {
			uint8_t evt[6] = {0}, st = 0, iv = (uint8_t)pinGet(fINT);
			readBytesNoPage(NVT_EVENT_BUF_ADDR, evt, 6);
			readBytesNoPage(NVT_EVENT_BUF_ADDR + 0x60u, &st, 1);
			fLastResetState = st;
			if (st != prevSt || evt[0] != prevE0 || iv != prevI || t == 0 || t == ms || (t % 500u) == 0) {
				if (pos + 40 < outLen && changes < 24u) {
					pos += (size_t)snprintf(out + pos, outLen - pos,
					    " %ums:%02x/%02x%02x/i%u", t, st, evt[0], evt[1], iv);
					changes++;
				}
				prevSt = st; prevE0 = evt[0]; prevI = iv;
			}
			if (t < ms) IOSleep(10);
		}
		IOLockUnlock(fBusLock);
		snprintf(out + pos, outLen - pos, "\n");
	} else if (strncmp(args, "cmd", 3) == 0) {
		const char *p = args + 3;
		while (*p == ' ') p++;
		if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
		uint32_t v = 0;
		while (hexNibble(*p) >= 0) v = (v << 4) | (uint32_t)hexNibble(*p++);
		uint8_t last = 0;
		IOLockLock(fBusLock);
		int rc = hostCmd((uint8_t)v, &last);
		IOLockUnlock(fBusLock);
		snprintf(out, outLen, "nvt cmd %#x: rc=%d last=%#x\n", v, rc, last);
	} else if (strncmp(args, "fwinfo", 6) == 0) {
		uint8_t info[32] = {0};
		IOLockLock(fBusLock);
		setPage(NVT_EVENT_BUF_ADDR);
		readBytesNoPage(NVT_EVENT_BUF_ADDR + 0x60u, info, 32);
		IOLockUnlock(fBusLock);
		size_t pos = (size_t)snprintf(out, outLen, "nvt fwinfo (0x21c60..7f):");
		for (uint32_t i = 0; i < 32 && pos + 4 < outLen; i++) {
			pos += (size_t)snprintf(out + pos, outLen - pos, " %02x", info[i]);
		}
		snprintf(out + pos, outLen - pos, "\n");
	} else if (strncmp(args, "evt", 3) == 0) {
		uint8_t buf[NVT_POINT_LEN];
		IOLockLock(fBusLock);
		readBytes(NVT_EVENT_BUF_ADDR, buf, NVT_POINT_LEN);
		IOLockUnlock(fBusLock);
		size_t pos = (size_t)snprintf(out, outLen, "nvt evt:");
		for (uint32_t i = 0; i < 36 && pos + 4 < outLen; i++) {
			pos += (size_t)snprintf(out + pos, outLen - pos, " %02x", buf[i]);
		}
		snprintf(out + pos, outLen - pos, "\n");
	} else if (strncmp(args, "download", 8) == 0) {
		IOLockLock(fBusLock);
		int rc = downloadBin(out, outLen);
		IOLockUnlock(fBusLock);
		if (rc == 0 && fInterrupt != NULL) {
			fInterrupt->enable();
		}
	} else if (strncmp(args, "raw_dl", 6) == 0) {
		/* nvt raw_dl ILM_SRAM ILM_BIN ILM_LEN DLM_SRAM DLM_BIN DLM_LEN */
		const char *p = args + 6;
		uint32_t vals[6] = { 0 };
		for (int i = 0; i < 6; i++) {
			while (*p == ' ') p++;
			if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
			while (hexNibble(*p) >= 0) {
				vals[i] = (vals[i] << 4) | (uint32_t)hexNibble(*p++);
			}
		}
		uint32_t ilm_s = vals[0], ilm_b = vals[1], ilm_l = vals[2];
		uint32_t dlm_s = vals[3], dlm_b = vals[4], dlm_l = vals[5];
		if (ilm_l == 0 || ilm_b + ilm_l > fFWLen || dlm_b + dlm_l > fFWLen) {
			snprintf(out, outLen, "nvt raw_dl: bad args (fwlen=%u)\n", fFWLen);
			return;
		}
		IOLockLock(fBusLock);
		rstPulse();
		swResetIdle();
		writeReg(NVT_STOP_CRC_ADDR, 0xa5);
		IOSleep(5);
		writeBytes(ilm_s, fFWBuf + ilm_b, ilm_l);
		if (dlm_l > 0) writeBytes(dlm_s, fFWBuf + dlm_b, dlm_l);
		uint8_t b3[3];
		b3[0] = (uint8_t)ilm_s; b3[1] = (uint8_t)(ilm_s >> 8); b3[2] = (uint8_t)(ilm_s >> 16);
		writeBytes(NVT_ILM_DES_ADDR, b3, 3);
		b3[0] = (uint8_t)ilm_l; b3[1] = (uint8_t)(ilm_l >> 8); b3[2] = (uint8_t)(ilm_l >> 16);
		writeBytes(NVT_ILM_LEN_ADDR, b3, 3);
		b3[0] = (uint8_t)dlm_s; b3[1] = (uint8_t)(dlm_s >> 8); b3[2] = (uint8_t)(dlm_s >> 16);
		writeBytes(NVT_DLM_DES_ADDR, b3, 3);
		b3[0] = (uint8_t)dlm_l; b3[1] = (uint8_t)(dlm_l >> 8); b3[2] = (uint8_t)(dlm_l >> 16);
		writeBytes(NVT_DLM_LEN_ADDR, b3, 3);
		writeReg(NVT_BLD_CRC_EN, 0x00);
		writeReg(NVT_BOOT_RDY_ADDR, 0x01);
		uint8_t st = 0;
		for (int i = 0; i < 40; i++) {
			IOSleep(10);
			st = readResetState();
			if (st >= 0xa0) break;
		}
		fFWLoaded = (st >= 0xa0);
		IOLockUnlock(fBusLock);
		snprintf(out, outLen, "nvt raw_dl: ilm=%#x(%u) dlm=%#x(%u) -> st=%#x\n", ilm_s, ilm_l, dlm_s, dlm_l, st);
	} else if (strncmp(args, "test", 4) == 0) {
		const char *p = args + 4;
		bool down = true;
		while (*p == ' ') p++;
		if (strncmp(p, "up", 2) == 0) { down = false; p += 2; }
		else if (strncmp(p, "down", 4) == 0) { down = true; p += 4; }
		else if (strncmp(p, "move", 4) == 0) { down = true; p += 4; }
		int coords[2] = { 360, 800 };
		for (int i = 0; i < 2; i++) {
			while (*p == ' ') p++;
			if (*p >= '0' && *p <= '9') {
				int v = 0;
				while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
				coords[i] = v;
			}
		}
		touch(0, down, coords[0], coords[1]);
		snprintf(out, outLen, "nvt test: f0 %s %d,%d\n", down ? "down" : "up", coords[0], coords[1]);
	} else if (strncmp(args, "swipe", 5) == 0) {
		/* nvt swipe — synthetic bottom-to-top home-gesture swipe */
		for (int y = 1580; y >= 900; y -= 40) {
			touch(0, true, 360, y);
			IOSleep(12);
		}
		touch(0, false, 360, 900);
		snprintf(out, outLen, "nvt swipe: sent (360,1580)->(360,900)\n");
	} else {
		snprintf(out, outLen, "nvt: status | probe | reset [0|1|pulse] | mode [gpio|hw] | xfer HEX | poll [on|off] | irq [on|off] | fwreset | fwbuf OFF HEX | fwcrc | hw_dl [ae] [crc] | watch [MS] | cmd HEX | fwinfo | evt | download | raw_dl ... | test down|move|up X Y | swipe\n");
	}
}

extern "C" void mapple_touch_link(char *out, size_t len);
extern "C" void mapple_nvt_link(const char *args, char *out, size_t outLen);

extern "C" void
mapple_touch_link(char *out, size_t len)
{
	if (gNVT == NULL) {
		snprintf(out, len, "touch: no NT36525B\n");
		return;
	}
	gNVT->diag(out, len);
}

extern "C" void
mapple_nvt_link(const char *args, char *out, size_t outLen)
{
	if (gNVT == NULL) {
		snprintf(out, outLen, "nvt: driver not attached\n");
		return;
	}
	gNVT->linkCmd(args, out, outLen);
}
#endif /* ARM64_BOARD_CONFIG_MT6765 */
