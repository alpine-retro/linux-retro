// SPDX-License-Identifier: GPL-2.0
/*
 * NEC PC-9800 platform support.
 *
 * Reset: writing anything to I/O 0xF0 resets the CPU. None of the generic x86
 * methods apply — 0x64 is not a keyboard controller here, there is no CF9
 * register and no ACPI — so the restart hooks are replaced outright rather
 * than added to the list native_machine_emergency_restart() walks.
 *
 * Clock: the RTC is a uPD4990A, not a CMOS one. It is driven serially through
 * I/O 0x20 (command bits, plus CLK and STB) and read back a bit at a time from
 * bit 0 of I/O 0x33. Replacing get_wallclock also stops the generic code from
 * touching 0x70/0x71, which on this machine are the PIT's ports.
 *
 * Platform resource allocation and machine hooks are derived from the last
 * official Linux PC-9800 port by Osamu Tomita <tomita@cinet.co.jp>.
 * Copyright (C) 2026 Awe Morris
 */
#include <linux/bcd.h>
#include <linux/i8253.h>
#include <linux/irqflags.h>
#include <linux/export.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <linux/time.h>
#include <linux/timex.h>

#include <asm/e820/api.h>
#include <asm/e820/types.h>
#include <asm/pc9800.h>
#include <asm/msr.h>
#include <asm/reboot.h>
#include <asm/setup.h>
#include <asm/setup_data.h>
#include <asm/x86_init.h>

#define PC98_RESET_PORT	0xf0

/* BIOS work area. Bit 7 of the flag byte marks an 8MHz-family machine. */
#define PC98_BIOS_FLAG	0x501
#define BIOS_FLAG_8MHZ	0x80

/*
 * Memory sizing bytes in the system common area:
 *  0x401  EXPMMSZ  — extended memory in units of 128 KiB
 *  0x594  MMSZ16M  — memory above the 16 MiB line in units of 1 MiB
 */
#define PC98_EXPMMSZ	0x401
#define PC98_MMSZ16M	0x594

#define PC98_CLOCK_5MHZ	2457600ul
#define PC98_CLOCK_8MHZ	1996800ul

/* Both the PIT and the 8251's baud generator run off this. */
unsigned long pc9800_pit_tick_rate = PC98_CLOCK_5MHZ;
EXPORT_SYMBOL_GPL(pc9800_pit_tick_rate);

/*
 * The stock 8237 pair reaches 16 MiB through the page registers.  The
 * extended page registers are not enabled until a machine that provides
 * them is confirmed, so keep the conservative default.
 */
struct pc9800_dma_caps pc9800_dma_caps = {
	.address_bits	= 24,
	.boundary	= 0x10000,
	.extended_page	= false,
};
EXPORT_SYMBOL_GPL(pc9800_dma_caps);

/*
 * Machine identification bytes in the system common area:
 *  0x620  machine type word (bit 1: EPSON compatible, bit 5: H98,
 *         bit 6: notebook)
 *  0x624  EPSON model byte, zero on NEC hardware
 *  0x400  bit 7 marks a notebook
 *  0x458  bit 7 marks an H98 (NEC only)
 *
 * The type word is only meaningful when a PC-98 aware loader filled it
 * in, so the EPSON model byte is what the detection keys on.
 */
#define PC98_SCA_MACHINE_TYPE	0x620
#define PC98_SCA_EPSON_MODEL	0x624
#define PC98_SCA_NOTE_FLAG	0x400
#define PC98_SCA_H98_FLAG	0x458

/* EPSON model IDs, as found at SCA 0x624. */
#define PC98_EPSON_386_NOTE_A	0x20
#define PC98_EPSON_386_NOTE_W	0x22
#define PC98_EPSON_386_NOTE_AE	0x27
#define PC98_EPSON_386_NOTE_WR	0x2a
#define PC98_EPSON_486_GR	0x2b
#define PC98_EPSON_486_P	0x30
#define PC98_EPSON_486_GR_SUPER	0x31
#define PC98_EPSON_486_GR_PLUS	0x32
#define PC98_EPSON_486_HX	0x34
#define PC98_EPSON_486_HG	0x35
#define PC98_EPSON_486_SE	0x37
#define PC98_EPSON_486_SR	0x38
#define PC98_EPSON_486_HA	0x3b

/*
 * The four 8237 channels reach the whole 16 MiB on NEC machines.  On the
 * EPSON compatibles the 15-16 MiB slice can be taken over by the memory
 * window, so ISA DMA is not safe there and the DMA zone stops at 15 MiB.
 */
#define PC98_DMA_LIMIT		0x01000000UL
#define PC98_DMA_LIMIT_EPSON	0x00f00000UL

struct pc9800_machine_caps pc9800_machine_caps = {
	.dma_limit	= PC98_DMA_LIMIT,
};
EXPORT_SYMBOL_GPL(pc9800_machine_caps);

static inline u8 pc9800_sca_byte(unsigned int addr)
{
	return readb((void __iomem *)(__ISA_IO_base + addr));
}

static bool __init pc9800_epson_model(u8 model)
{
	switch (model) {
	case PC98_EPSON_386_NOTE_A:
	case PC98_EPSON_386_NOTE_W:
	case PC98_EPSON_386_NOTE_AE:
	case PC98_EPSON_386_NOTE_WR:
	case PC98_EPSON_486_GR:
	case PC98_EPSON_486_P:
	case PC98_EPSON_486_GR_SUPER:
	case PC98_EPSON_486_GR_PLUS:
	case PC98_EPSON_486_HX:
	case PC98_EPSON_486_HG:
	case PC98_EPSON_486_SE:
	case PC98_EPSON_486_SR:
	case PC98_EPSON_486_HA:
		return true;
	default:
		return false;
	}
}

static bool __init pc9800_epson_note_model(u8 model)
{
	switch (model) {
	case PC98_EPSON_386_NOTE_A:
	case PC98_EPSON_386_NOTE_W:
	case PC98_EPSON_386_NOTE_AE:
	case PC98_EPSON_386_NOTE_WR:
		return true;
	default:
		return false;
	}
}

static bool __init pc9800_epson_memwin_model(u8 model)
{
	switch (model) {
	case PC98_EPSON_486_GR:
	case PC98_EPSON_486_P:
	case PC98_EPSON_486_GR_SUPER:
	case PC98_EPSON_486_GR_PLUS:
	case PC98_EPSON_486_HX:
	case PC98_EPSON_486_HG:
	case PC98_EPSON_486_SE:
	case PC98_EPSON_486_SR:
	case PC98_EPSON_486_HA:
		return true;
	default:
		return false;
	}
}

/*
 * Identify the machine.  Runs before the memory map is built, so the
 * DMA limit is in place by the time the zones are sized.  Repeated calls
 * are harmless.
 */
static void __init pc9800_detect_machine(void)
{
	struct pc9800_machine_caps *caps = &pc9800_machine_caps;
	u32 type;
	u8 model;

	if (caps->detected)
		return;

	type = (u32)pc9800_sca_byte(PC98_SCA_MACHINE_TYPE);
	type |= (u32)pc9800_sca_byte(PC98_SCA_MACHINE_TYPE + 1) << 8;
	type |= (u32)pc9800_sca_byte(PC98_SCA_MACHINE_TYPE + 2) << 16;
	type |= (u32)pc9800_sca_byte(PC98_SCA_MACHINE_TYPE + 3) << 24;
	model = pc9800_sca_byte(PC98_SCA_EPSON_MODEL);

	caps->type = type;
	caps->epson_model = model;
	caps->epson = (type & PC98_TYPE_EPSON) || pc9800_epson_model(model);
	caps->note = (type & PC98_TYPE_NOTE) ||
		     (pc9800_sca_byte(PC98_SCA_NOTE_FLAG) & 0x80) ||
		     (caps->epson && pc9800_epson_note_model(model));
	if (caps->epson)
		caps->h98 = false;
	else
		caps->h98 = (type & PC98_TYPE_H98) ||
			    (pc9800_sca_byte(PC98_SCA_H98_FLAG) & 0x80);
	caps->mem_window = caps->epson && pc9800_epson_memwin_model(model);
	if (caps->epson)
		caps->dma_limit = PC98_DMA_LIMIT_EPSON;
	caps->detected = true;

	pr_info("PC-98: %s machine, model %#04x, type %#010x%s%s\n",
		caps->epson ? "EPSON compatible" : "NEC",
		model, type,
		caps->note ? ", notebook" : "",
		caps->mem_window ? ", memory window" : "");
}

static char *__init pc9800_memory_setup(void);

#define PC9800_MAX_DISK_GEOMETRIES	12

struct pc9800_disk_geometry {
	u8 bios_drive;
	u8 heads;
	u8 sectors;
	u8 flags;
};

static struct pc9800_disk_geometry
	pc9800_disk_geometries[PC9800_MAX_DISK_GEOMETRIES];
static unsigned int pc9800_disk_geometry_count;
static int pc9800_boot_geometry_index = -1;

void __init pc9800_set_boot_disk_info(const struct pc98_boot_disk_setup *info)
{
	struct pc9800_disk_geometry *geometry = NULL;
	unsigned int i;

	if (info->magic != PC98_BOOT_DISK_MAGIC ||
	    info->version != PC98_BOOT_DISK_VERSION ||
	    info->size < sizeof(*info) || !info->heads || !info->sectors)
		return;

	for (i = 0; i < pc9800_disk_geometry_count; i++) {
		if (pc9800_disk_geometries[i].bios_drive == info->bios_drive) {
			geometry = &pc9800_disk_geometries[i];
			break;
		}
	}
	if (!geometry) {
		if (pc9800_disk_geometry_count >= PC9800_MAX_DISK_GEOMETRIES) {
			pr_warn("PC-98 disk geometry table is full; ignoring BIOS drive %02x\n",
				info->bios_drive);
			return;
		}
		i = pc9800_disk_geometry_count++;
		geometry = &pc9800_disk_geometries[i];
	}

	geometry->bios_drive = info->bios_drive;
	geometry->heads = info->heads;
	geometry->sectors = info->sectors;
	geometry->flags = info->flags;

	/* A single record from an older loader always describes the boot disk. */
	if (pc9800_boot_geometry_index < 0 ||
	    info->flags & PC98_BOOT_DISK_F_BOOT)
		pc9800_boot_geometry_index = i;

	pr_info("PC-98 disk: BIOS drive %02x, logical CHS */%u/%u%s%s\n",
		geometry->bios_drive, geometry->heads, geometry->sectors,
		geometry->flags & PC98_BOOT_DISK_F_BOOT ? " (boot)" : "",
		geometry->flags & PC98_BOOT_DISK_F_FALLBACK ?
		" (fallback)" : "");
}

bool pc9800_get_boot_disk_geometry(unsigned int *heads,
				   unsigned int *sectors)
{
	const struct pc9800_disk_geometry *geometry;

	if (pc9800_boot_geometry_index < 0)
		return false;

	geometry = &pc9800_disk_geometries[pc9800_boot_geometry_index];
	*heads = geometry->heads;
	*sectors = geometry->sectors;
	return true;
}
EXPORT_SYMBOL_GPL(pc9800_get_boot_disk_geometry);

bool pc9800_get_boot_disk_geometry_for(unsigned int bios_base,
				       unsigned int unit,
				       unsigned int *heads,
				       unsigned int *sectors)
{
	u8 bios_drive = (bios_base & 0xf8) | (unit & 7);
	unsigned int i;

	for (i = 0; i < pc9800_disk_geometry_count; i++) {
		if (pc9800_disk_geometries[i].bios_drive != bios_drive)
			continue;
		*heads = pc9800_disk_geometries[i].heads;
		*sectors = pc9800_disk_geometries[i].sectors;
		return true;
	}
	return false;
}
EXPORT_SYMBOL_GPL(pc9800_get_boot_disk_geometry_for);

#define PC98_RTC_CTRL	0x20		/* W: command bits, CLK, STB, data */
#define PC98_RTC_MODE	0x22		/* bit 5: uPD4993 extended format */
#define PC98_RTC_DATA	0x33		/* R: bit 0 is the serial output */
#define PC98_IO_WAIT	0x5f		/* the machine's own I/O delay port */

#define RTC_STB		0x08
#define RTC_CLK		0x10
#define RTC_DATA	0x20

#define RTC_CMD_HOLD	0x00
#define RTC_CMD_SHIFT	0x01
#define RTC_CMD_TIMESET	0x02
#define RTC_CMD_READ	0x03

static DEFINE_SPINLOCK(pc9800_rtc_lock);

static void pc9800_emergency_restart(void)
{
	for (;;) {
		outb(0, PC98_RESET_PORT);
		native_halt();
	}
}

static void pc9800_restart(char *cmd)
{
	pc9800_emergency_restart();
}

/*
 * The RTC wants a couple of microseconds per edge, and udelay() is not
 * calibrated yet when the wallclock is first read, so spend the time the way
 * the machine itself does.
 */
static void pc9800_io_wait(void)
{
	outb(0, PC98_IO_WAIT);
	outb(0, PC98_IO_WAIT);
}

static void pc9800_rtc_cmd(u8 cmd)
{
	outb(cmd, PC98_RTC_CTRL);		/* select the command */
	pc9800_io_wait();
	outb(cmd | RTC_STB, PC98_RTC_CTRL);	/* strobe runs it */
	pc9800_io_wait();
	outb(cmd, PC98_RTC_CTRL);
	pc9800_io_wait();
}

/* Registers shift out least significant bit first, seconds first. */
static u8 pc9800_rtc_shift_byte(void)
{
	u8 val = 0;
	int i;

	for (i = 0; i < 8; i++) {
		if (inb(PC98_RTC_DATA) & 1)
			val |= 1 << i;
		outb(RTC_CLK, PC98_RTC_CTRL);
		pc9800_io_wait();
		outb(0, PC98_RTC_CTRL);
		pc9800_io_wait();
	}
	return val;
}

/*
 * After the shift command the chip needs about 19 us before the first bit
 * is valid; one pass through the I/O delay port takes roughly a microsecond
 * on the slowest machines.
 */
static void pc9800_rtc_shift_delay(void)
{
	int i;

	for (i = 0; i < 20; i++)
		pc9800_io_wait();
}

/*
 * Data is sampled on the clock edge; keeping it valid through both edges
 * costs nothing and covers the shift-register timing either way.
 */
static void pc9800_rtc_shift_out_byte(u8 val)
{
	int i;

	for (i = 0; i < 8; i++) {
		u8 data = (val >> i) & 1 ? RTC_DATA : 0;

		outb(data, PC98_RTC_CTRL);
		pc9800_io_wait();
		outb(data | RTC_CLK, PC98_RTC_CTRL);
		pc9800_io_wait();
		outb(data, PC98_RTC_CTRL);
		pc9800_io_wait();
	}
}

void pc9800_rtc_read_raw(struct pc9800_rtc_raw *raw)
{
	unsigned long flags;

	spin_lock_irqsave(&pc9800_rtc_lock, flags);

	/*
	 * Later PC-98 models can expose the uPD4993 extended serial format,
	 * which prefixes the usual 48-bit uPD4990A payload with four bits.
	 * Firmware is free to leave that mode selected.  Select the format
	 * decoded below explicitly instead of inheriting the firmware state.
	 */
	outb(0, PC98_RTC_MODE);
	pc9800_io_wait();

	pc9800_rtc_cmd(RTC_CMD_READ);		/* latch the current time */
	pc9800_rtc_cmd(RTC_CMD_SHIFT);		/* and start clocking it out */
	pc9800_rtc_shift_delay();

	raw->sec	= pc9800_rtc_shift_byte();
	raw->min	= pc9800_rtc_shift_byte();
	raw->hour	= pc9800_rtc_shift_byte();
	raw->mday	= pc9800_rtc_shift_byte();
	raw->month_week	= pc9800_rtc_shift_byte();
	raw->year	= pc9800_rtc_shift_byte();

	pc9800_rtc_cmd(RTC_CMD_HOLD);

	spin_unlock_irqrestore(&pc9800_rtc_lock, flags);
}
EXPORT_SYMBOL_GPL(pc9800_rtc_read_raw);

int pc9800_rtc_write_raw(const struct pc9800_rtc_raw *raw)
{
	const u8 bytes[6] = {
		raw->sec, raw->min, raw->hour, raw->mday, raw->month_week,
		raw->year,
	};
	unsigned long flags;
	int i;

	spin_lock_irqsave(&pc9800_rtc_lock, flags);

	outb(0, PC98_RTC_MODE);
	pc9800_io_wait();

	pc9800_rtc_cmd(RTC_CMD_SHIFT);
	for (i = 0; i < sizeof(bytes); i++)
		pc9800_rtc_shift_out_byte(bytes[i]);

	/* Transfer the shift register and stop the counters, then release. */
	pc9800_rtc_cmd(RTC_CMD_TIMESET);
	pc9800_rtc_cmd(RTC_CMD_HOLD);

	spin_unlock_irqrestore(&pc9800_rtc_lock, flags);
	return 0;
}
EXPORT_SYMBOL_GPL(pc9800_rtc_write_raw);

static void pc9800_get_wallclock(struct timespec64 *now)
{
	struct pc9800_rtc_raw raw;
	unsigned int y;

	pc9800_rtc_read_raw(&raw);

	/* Everything is BCD except the month, which is a plain 1-12 in the top
	 * nibble with the weekday below it. The year has two digits. */
	y = bcd2bin(raw.year);
	y += (y < 80) ? 2000 : 1900;

	now->tv_sec = mktime64(y, raw.month_week >> 4, bcd2bin(raw.mday),
			       bcd2bin(raw.hour), bcd2bin(raw.min),
			       bcd2bin(raw.sec));
	now->tv_nsec = 0;
}

static int pc9800_set_wallclock(const struct timespec64 *now)
{
	struct pc9800_rtc_raw raw;
	struct tm tm;

	time64_to_tm(now->tv_sec, 0, &tm);

	raw.sec		= bin2bcd(tm.tm_sec);
	raw.min		= bin2bcd(tm.tm_min);
	raw.hour	= bin2bcd(tm.tm_hour);
	raw.mday	= bin2bcd(tm.tm_mday);
	raw.month_week	= ((tm.tm_mon + 1) << 4) | tm.tm_wday;
	raw.year	= bin2bcd((tm.tm_year + 1900) % 100);

	return pc9800_rtc_write_raw(&raw);
}


/*
 * PC-98 TSC calibration.
 *
 * arch/x86/kernel/tsc.c still contains PC/AT assumptions: it gates and
 * reads PIT channel 2 through ports 0x61/0x43/0x42 and waits for the
 * speaker-gate output bit.  None of those exist on a PC-9800, and channel
 * 2 is the 8251 baud-rate generator there, so it must not be disturbed.
 *
 * Use PIT channel 0 instead, in mode 0, with a 10 ms one-shot count.
 * Channel 0 is free when this runs from tsc_early_init(), before the
 * normal timer initialisation reprograms it.  It must therefore be
 * programmed exactly once: tsc_init() runs after timer_init() and
 * recalibrate_cpu_khz() can run at any time, and at that point the
 * counter belongs to the clockevent code.  Later calls return the
 * cached result without touching the PIT.
 *
 * The frequency is derived from two full {counter, TSC} samples taken a
 * few milliseconds apart, so the counter delta matches the TSC delta
 * instead of assuming the initial load value was still current.  The
 * second sample is taken before the counter reaches its terminal count;
 * in mode 0 the counter stops at zero, and TSC time after that would not
 * be accounted for.  The 10 ms interval fits in the 16-bit counter for
 * both PC-98 PIT clock families.
 */
#define PC98_CAL_MS		10
#define PC98_PIT_LATCH_CMD	0x00	/* latch counter 0 */
#define PC98_PIT_CH0_MODE0	0x30	/* channel 0, mode 0, binary, LSB/MSB */

struct pc9800_pit_sample {
	u64 tsc;
	u16 count;
};

static u16 pc9800_pit_read_ch0(void)
{
	u8 lo, hi;

	/* Latch both bytes so the two reads belong to the same count. */
	outb(PC98_PIT_LATCH_CMD, PIT_MODE);
	lo = inb(PIT_CH0);
	hi = inb(PIT_CH0);
	return lo | (hi << 8);
}

static struct pc9800_pit_sample pc9800_pit_sample(void)
{
	struct pc9800_pit_sample s;

	s.count = pc9800_pit_read_ch0();
	s.tsc = rdtsc_ordered();

	return s;
}

static unsigned long pc9800_calibrate_tsc_once(void)
{
	struct pc9800_pit_sample first, now;
	unsigned long flags, latch, ticks;
	u64 delta;
	int budget = 1000000;

	latch = pc9800_pit_tick_rate / (1000 / PC98_CAL_MS);
	if (!latch || latch > 0xffff)
		return 0;

	local_irq_save(flags);

	/* Channel 0, mode 0, binary, LSB then MSB. */
	outb(PC98_PIT_CH0_MODE0, PIT_MODE);
	outb(latch & 0xff, PIT_CH0);
	outb((latch >> 8) & 0xff, PIT_CH0);

	/*
	 * The first sample must land close to the initial load: if it is
	 * late, the remaining interval is too short to be trusted.
	 */
	first = pc9800_pit_sample();
	if (!first.count || first.count > latch || first.count < latch / 2) {
		local_irq_restore(flags);
		return 0;
	}

	/*
	 * Wait until at least half the initial count has elapsed, and stop
	 * before the terminal count: after zero the PIT no longer advances
	 * while the TSC keeps running.
	 */
	do {
		now = pc9800_pit_sample();
		if (!now.count || now.count >= first.count)
			break;
	} while (first.count - now.count < first.count / 2 && --budget);

	local_irq_restore(flags);

	if (budget <= 0 || !now.count || now.count >= first.count)
		return 0;

	/* Enforce a minimum sampling interval (and thus resolution). */
	ticks = first.count - now.count;
	if (ticks < first.count / 2)
		return 0;

	delta = now.tsc - first.tsc;
	delta *= pc9800_pit_tick_rate;
	do_div(delta, (u64)ticks * 1000);

	return (unsigned long)delta;
}

static bool pc9800_tsc_calibrated;
static unsigned long pc9800_tsc_cal_khz;

static unsigned long pc9800_calibrate_tsc(void)
{
	if (!boot_cpu_has(X86_FEATURE_TSC))
		return 0;

	/*
	 * Only the first call may program PIT channel 0; by the time
	 * tsc_init() retries (after timer_init()) or cpufreq calls
	 * recalibrate_cpu_khz(), the clockevent code owns the counter.
	 * A failed attempt is cached as well: there is no second chance
	 * once the counter belongs to the clockevent.
	 */
	if (!pc9800_tsc_calibrated) {
		pc9800_tsc_calibrated = true;
		pc9800_tsc_cal_khz = pc9800_calibrate_tsc_once();
		if (!pc9800_tsc_cal_khz)
			pr_warn("PC-98: PIT-based TSC calibration failed, keeping the PIT clocksource\n");
	}

	return pc9800_tsc_cal_khz;
}

void __init pc9800_init_platform(void)
{
	u8 flag = readb((void __iomem *)(__ISA_IO_base + PC98_BIOS_FLAG));

	pc9800_detect_machine();

	/* Runs from setup_arch(), so this lands before the PIT is programmed
	 * and before the TSC is calibrated against it. */
	if (flag & BIOS_FLAG_8MHZ)
		pc9800_pit_tick_rate = PC98_CLOCK_8MHZ;

	/* No CMOS RTC and no 8042 on this machine. Letting the generic code
	 * poke at them would be actively harmful: 0x71 is a PIT counter and
	 * 0x60 is the text GDC. */
	x86_platform.legacy.rtc = 0;
	x86_platform.legacy.i8042 = X86_LEGACY_I8042_PLATFORM_ABSENT;

	x86_platform.get_wallclock = pc9800_get_wallclock;
	x86_platform.set_wallclock = pc9800_set_wallclock;

	/* Do not let tsc.c touch the PC/AT speaker gate or PIT CH2. */
	x86_platform.calibrate_cpu = pc9800_calibrate_tsc;
	x86_platform.calibrate_tsc = pc9800_calibrate_tsc;

	/* No BIOS memory services: read the system common area instead. */
	x86_init.resources.memory_setup = pc9800_memory_setup;
}

/*
 * Open the EPSON memory window at 15-16 MiB.
 *
 * The window takes over the top RAM slice below 16 MiB, so the slice has
 * to be disconnected first.  The 486 HX/HG/HA program the cache
 * controller; the GR family uses the paging ports.
 */
static void __init pc9800_epson_memwin(void)
{
	switch (pc9800_machine_caps.epson_model) {
	case PC98_EPSON_486_HX:
	case PC98_EPSON_486_HG:
	case PC98_EPSON_486_HA:
		/* Cache-controller sequence. */
		outb(0x42, 0x43f);
		outw(0x0033, 0xc40);
		outb(0x49, 0xc48);
		outb(0x00, 0xc4c);
		outb(0x48, 0xc48);
		outb(0xf0, 0xc4c);
		outb(0x4d, 0xc48);
		outb(0x00, 0xc4c);
		outb(0x4c, 0xc48);
		outb(0xff, 0xc4c);
		outb(0x4f, 0xc48);
		outb(0x00, 0xc4c);
		outb(0x40, 0x43f);
		break;
	default:
		/* Paging sequence. */
		outb(0x42, 0x43f);
		outb(0xe0, 0x467);
		outb(0xd8, 0x567);
		outb(0x40, 0x43f);
		outb(0xe0, 0x467);
		outb(0xe0, 0x567);
		break;
	}

	/* Disconnect the slice from RAM and enable the window decode. */
	outb(inb(0x43b) & ~0x02, 0x43b);
}

/*
 * PC-9800 memory sizing.
 *
 * The PC-98 BIOS has no int 15h services a PC/AT kernel could use — no
 * e820, no e801, not even int 12h.  Memory size lives in the system
 * common area instead:
 *
 *   byte 0x501 bits 0-2   conventional memory, in units of 128 KiB, minus 1
 *   byte 0x401 (EXPMMSZ)  extended memory, in units of 128 KiB
 *   word 0x594 (MMSZ16M)  memory above the 16 MiB line, in units of 1 MiB
 *
 * EXPMMSZ saturates at 15 MiB (0x78): machines with more memory report
 * the 15-16 MiB slice plus everything above 16 MiB through MMSZ16M, so
 * the total above 1 MiB is EXPMMSZ + MMSZ16M contiguous, with no hole
 * at 15-16 MiB.  When EXPMMSZ is below its saturation value the 15-16
 * MiB slice does not exist at all, and memory above 16 MiB — if the
 * machine has any — starts at exactly 16 MiB.
 *
 * This mirrors the sizing in the official PC-9800 port.  If the boot
 * loader did hand us an e820 table, prefer that: it can describe holes
 * this scheme cannot.
 *
 * With CONFIG_PC9800_EPSON_MEMWIN the window is opened instead and the
 * 15-16 MiB slice is excluded from the map even when EXPMMSZ counts it
 * as RAM.  The register sequence cannot be validated on an emulator, so
 * the option is off by default; the NEC path is unaffected.
 */
static char *__init pc9800_memory_setup(void)
{
	u8 exp, flag;
	u16 mm16;
	u64 low, lower_high, higher_high;
	bool memwin = false;

	if (boot_params.e820_entries)
		return e820__memory_setup_default();

	flag = pc9800_sca_byte(PC98_BIOS_FLAG);
	exp = pc9800_sca_byte(PC98_EXPMMSZ);
	mm16 = pc9800_sca_byte(PC98_MMSZ16M) |
	       (pc9800_sca_byte(PC98_MMSZ16M + 1) << 8);

	low = ((u64)(flag & 7) + 1) << 17;
	lower_high = (u64)exp << 17;
	higher_high = (u64)mm16 << 20;

	if (IS_ENABLED(CONFIG_PC9800_EPSON_MEMWIN) &&
	    pc9800_machine_caps.mem_window) {
		pc9800_epson_memwin();
		memwin = true;
		/* RAM below 16 MiB now ends at 15 MiB. */
		if (lower_high > 0x00e00000UL)
			lower_high = 0x00e00000UL;
	}

	e820_table->nr_entries = 0;
	e820__range_add(0, low, E820_TYPE_RAM);
	if (!memwin && lower_high == 0x00f00000UL) {
		e820__range_add(HIGH_MEMORY, lower_high + higher_high,
				E820_TYPE_RAM);
	} else {
		e820__range_add(HIGH_MEMORY, lower_high, E820_TYPE_RAM);
		if (higher_high)
			e820__range_add(0x01000000UL, higher_high,
					E820_TYPE_RAM);
	}

	e820__update_table(e820_table);

	pr_info("PC-98 memory: low %llu KiB, ext %u x 128 KiB, above-16M %u MiB\n",
		low >> 10, exp, mm16);
	if (memwin)
		pr_info("PC-98: EPSON memory window owns 15-16 MiB\n");

	return "PC-98 system common area";
}

static int __init pc9800_reboot_init(void)
{
	machine_ops.restart = pc9800_restart;
	machine_ops.emergency_restart = pc9800_emergency_restart;
	return 0;
}
arch_initcall(pc9800_reboot_init);

static struct platform_device pc9800_rtc_device = {
	.name	= "rtc-pc98",
	.id	= -1,
};

static int __init pc9800_rtc_device_init(void)
{
	return platform_device_register(&pc9800_rtc_device);
}
device_initcall(pc9800_rtc_device_init);
