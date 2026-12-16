// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fujitsu FMR battery-backed clock.
 *
 * There is no MC146818 on an FMR.  The battery-backed MSM58321 hangs off the
 * interval timer interface: port 0x70 is a four bit bidirectional data bus
 * and port 0x80 a command latch carrying chip select (bit 7), read (bit 2),
 * write (bit 1) and address write (bit 0).  A read of 0x70 returns the
 * selected digit in the low nibble and the /BUSY output in bit 7.
 *
 * Registers hold one decimal digit each, two per field: seconds, minutes,
 * hours, day of the month, month and a two digit year, plus a day-of-week
 * counter.  The tens-of-hours register also carries the 24-hour flag
 * (bit 3) and the PM flag (bit 2); the chip is left in 24-hour mode.
 * Registers 13 to 15 are not time digits - 14 and 15 are the 1024 Hz and
 * 1 s/1 min/1 h status outputs - and are not touched here.
 *
 * Reading one digit: put its address on 0x70, pulse ADDR_WRITE with the chip
 * selected to latch it, pulse READ and take the nibble from 0x70.  Writing
 * is the same with WRITE instead of READ, the digit having been placed on
 * 0x70 first.  The chip rewrites its registers once a second, so a snapshot
 * is taken twice and only accepted when both passes agree.
 *
 * Bit 7 of a data read is the chip's /BUSY output as this port maps it, but
 * nothing here is gated on it: its polarity and timing cannot be checked
 * against hardware, and the cscp-linux machine that was used to develop this
 * drives it inverted (src/vm/msm58321.cpp:set_busy() writes the value of
 * "busy" from before the change), so the bit reads clear except during the
 * update window.  The double read is what makes a torn snapshot detectable.
 *
 * Register numbers, bit assignments and the year boundary follow the
 * cscp-linux fmr70 machine (src/vm/fmr50/timer.cpp, src/vm/msm58321.cpp) and
 * have not been checked against FMR hardware documentation.
 */

#include <linux/export.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/rtc.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/time.h>

#include <asm/fmr.h>
#include <asm/io.h>

/* Two digit years below this are taken to be in the 2000s. */
#define FMR_RTC_YEAR_CUTOFF	70

/* Snapshot attempts before the clock is declared unreadable. */
#define FMR_RTC_ATTEMPTS	3

static DEFINE_SPINLOCK(fmr_rtc_lock);

/*
 * Space out the control pulses.  Reading the timer status port is what this
 * platform uses as its I/O delay (CONFIG_IO_DELAY_FMR); the MSM58321 needs
 * the address and control inputs stable for a few microseconds.
 */
static void fmr_rtc_sync(void)
{
	inb(FMR_PORT_TIMER);
}

static void fmr_rtc_command(u8 command)
{
	outb(command, FMR_RTC_CTRL);
	fmr_rtc_sync();
}

/* Latch a digit address.  Leaves the chip selected. */
static void fmr_rtc_latch_address(u8 reg)
{
	outb(reg & FMR_RTC_DATA_MASK, FMR_RTC_DATA);
	fmr_rtc_sync();
	fmr_rtc_command(FMR_RTC_CS | FMR_RTC_ADDR_WRITE);
	fmr_rtc_command(FMR_RTC_CS);
}

static u8 fmr_rtc_read_digit(u8 reg)
{
	u8 digit;

	fmr_rtc_latch_address(reg);
	fmr_rtc_command(FMR_RTC_CS | FMR_RTC_READ);
	digit = inb(FMR_RTC_DATA) & FMR_RTC_DATA_MASK;
	fmr_rtc_command(0);

	return digit;
}

static void fmr_rtc_write_digit(u8 reg, u8 digit)
{
	fmr_rtc_latch_address(reg);
	outb(digit & FMR_RTC_DATA_MASK, FMR_RTC_DATA);
	fmr_rtc_sync();
	fmr_rtc_command(FMR_RTC_CS | FMR_RTC_WRITE);
	fmr_rtc_command(0);
}

static void fmr_rtc_read_snapshot(u8 *regs)
{
	int i;

	for (i = 0; i < FMR_RTC_NREGS; i++)
		regs[i] = fmr_rtc_read_digit(i);
}

static int fmr_rtc_read_regs(u8 *regs)
{
	u8 check[FMR_RTC_NREGS];
	unsigned long flags;
	int attempt;

	spin_lock_irqsave(&fmr_rtc_lock, flags);
	for (attempt = 0; attempt < FMR_RTC_ATTEMPTS; attempt++) {
		fmr_rtc_read_snapshot(regs);
		fmr_rtc_read_snapshot(check);
		if (!memcmp(regs, check, FMR_RTC_NREGS)) {
			spin_unlock_irqrestore(&fmr_rtc_lock, flags);
			return 0;
		}
	}
	spin_unlock_irqrestore(&fmr_rtc_lock, flags);

	return -EIO;
}

static void fmr_rtc_decode(const u8 *regs, struct rtc_time *tm)
{
	unsigned int hour, year;

	tm->tm_sec	= regs[FMR_RTC_REG_SEC_LO] +
			  (regs[FMR_RTC_REG_SEC_HI] & 0x07) * 10;
	tm->tm_min	= regs[FMR_RTC_REG_MIN_LO] +
			  (regs[FMR_RTC_REG_MIN_HI] & 0x07) * 10;

	hour = regs[FMR_RTC_REG_HOUR_LO] +
	       (regs[FMR_RTC_REG_HOUR_HI] & 0x03) * 10;
	if (!(regs[FMR_RTC_REG_HOUR_HI] & FMR_RTC_HOUR_24)) {
		if (hour == 12)
			hour = 0;
		if (regs[FMR_RTC_REG_HOUR_HI] & FMR_RTC_HOUR_PM)
			hour += 12;
	}
	tm->tm_hour	= hour;

	/*
	 * The counter is 0..6 on this chip; a firmware that keeps 1..7
	 * instead must not turn a good date into an invalid one.
	 */
	tm->tm_wday	= regs[FMR_RTC_REG_WDAY] % 7;
	tm->tm_mday	= regs[FMR_RTC_REG_MDAY_LO] +
			  (regs[FMR_RTC_REG_MDAY_HI] & 0x03) * 10;
	tm->tm_mon	= regs[FMR_RTC_REG_MON_LO] +
			  (regs[FMR_RTC_REG_MON_HI] & 0x01) * 10 - 1;

	year = regs[FMR_RTC_REG_YEAR_LO] + (regs[FMR_RTC_REG_YEAR_HI] & 0x0f) * 10;
	year += (year < FMR_RTC_YEAR_CUTOFF) ? 2000 : 1900;
	tm->tm_year	= year - 1900;
	tm->tm_yday	= 0;
	tm->tm_isdst	= 0;
}

static void fmr_rtc_encode(const struct rtc_time *tm, u8 *regs)
{
	unsigned int hour = tm->tm_hour;
	unsigned int month = tm->tm_mon + 1;
	unsigned int year = (tm->tm_year + 1900) % 100;

	regs[FMR_RTC_REG_SEC_LO]  = tm->tm_sec % 10;
	regs[FMR_RTC_REG_SEC_HI]  = tm->tm_sec / 10;
	regs[FMR_RTC_REG_MIN_LO]  = tm->tm_min % 10;
	regs[FMR_RTC_REG_MIN_HI]  = tm->tm_min / 10;
	regs[FMR_RTC_REG_HOUR_LO] = hour % 10;
	regs[FMR_RTC_REG_HOUR_HI] = hour / 10 | FMR_RTC_HOUR_24 |
				    (hour >= 12 ? FMR_RTC_HOUR_PM : 0);
	regs[FMR_RTC_REG_WDAY]	  = tm->tm_wday % 7;
	regs[FMR_RTC_REG_MDAY_LO] = tm->tm_mday % 10;
	regs[FMR_RTC_REG_MDAY_HI] = tm->tm_mday / 10;
	regs[FMR_RTC_REG_MON_LO]  = month % 10;
	regs[FMR_RTC_REG_MON_HI]  = month / 10;
	regs[FMR_RTC_REG_YEAR_LO] = year % 10;
	regs[FMR_RTC_REG_YEAR_HI] = year / 10;
}

int fmr_rtc_read_time(struct rtc_time *tm)
{
	u8 regs[FMR_RTC_NREGS];
	int err;

	err = fmr_rtc_read_regs(regs);
	if (err)
		return err;

	fmr_rtc_decode(regs, tm);

	/*
	 * A chip without a battery reads back as clear, which decodes to a
	 * month of -1; do not hand that to timekeeping or to hwclock.
	 */
	if (rtc_valid_tm(tm)) {
		pr_err_once("FMR: MSM58321 holds no valid time\n");
		return -EIO;
	}

	return 0;
}
EXPORT_SYMBOL_GPL(fmr_rtc_read_time);

int fmr_rtc_set_time(const struct rtc_time *tm)
{
	u8 regs[FMR_RTC_NREGS];
	unsigned long flags;
	int i;

	fmr_rtc_encode(tm, regs);

	spin_lock_irqsave(&fmr_rtc_lock, flags);
	for (i = 0; i < FMR_RTC_NREGS; i++)
		fmr_rtc_write_digit(i, regs[i]);
	spin_unlock_irqrestore(&fmr_rtc_lock, flags);

	return 0;
}
EXPORT_SYMBOL_GPL(fmr_rtc_set_time);

/* Called by read_persistent_clock64(), before the driver model exists. */
void fmr_get_wallclock(struct timespec64 *now)
{
	struct rtc_time tm;

	now->tv_sec = now->tv_nsec = 0;

	if (fmr_rtc_read_time(&tm)) {
		pr_err_once("FMR: cannot read the MSM58321 clock\n");
		return;
	}

	now->tv_sec = rtc_tm_to_time64(&tm);
}

/* Called by update_persistent_clock64() from do_settimeofday64(). */
int fmr_set_wallclock(const struct timespec64 *now)
{
	struct rtc_time tm;

	rtc_time64_to_tm(now->tv_sec, &tm);
	if (rtc_valid_tm(&tm) < 0) {
		pr_err("FMR: refusing to write %lld to the MSM58321\n",
		       (long long)now->tv_sec);
		return -EINVAL;
	}

	return fmr_rtc_set_time(&tm);
}
