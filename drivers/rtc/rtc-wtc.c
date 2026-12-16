// SPDX-License-Identifier: GPL-2.0
/*
 * rtc-wtc.c - RTC class driver for the VAX watch chip.
 *
 * The desktop VAXen keep the time of day in a battery backed Dallas watch
 * chip, an MC146818 lookalike, rather than in the time of day register of
 * the big machines.  On the 4xx machines it sits in the non volatile RAM
 * page and is reached with ka4x_clock_read() and ka4x_clock_write(), which
 * hide the way the chip is wired to the bus.
 *
 * The chip counts in BCD and can run its hours in either 12 or 24 hour
 * form, both of which the control register says.  The rest of the kernel
 * expects plain numbers, so the driver puts the chip into binary 24 hour
 * mode when it probes and reads and writes it that way from then on.
 */

#include <linux/bcd.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/mc146818rtc.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/rtc.h>

#include <asm/mc146818rtc.h>
#include <asm/mv.h>

/* Two digit years below this are in the 2000s, the rest in the 1900s */
#define WTC_YEAR_BASE	70

/* The chip's own 12/24 hour and AM/PM bits, which the RTC layer lacks */
#define WTC_HOURS_12	0x40
#define WTC_HOURS_PM	0x80

static int wtc_read_time(struct device *dev, struct rtc_time *tm)
{
	unsigned int sec, min, hour, mday, mon, year, wday;
	unsigned int control, twelve_hour;
	int i;

	/*
	 * The chip updates its registers once a second.  Wait for the update
	 * to finish, then read them until the seconds register no longer
	 * changes across the read, which is the usual way of being sure that
	 * the snapshot is consistent.
	 */
	for (i = 0; i < 1000000; i++)
		if (!(CMOS_READ(RTC_FREQ_SELECT) & RTC_UIP))
			break;

	do {
		sec = CMOS_READ(RTC_SECONDS);
		min = CMOS_READ(RTC_MINUTES);
		hour = CMOS_READ(RTC_HOURS);
		mday = CMOS_READ(RTC_DAY_OF_MONTH);
		mon = CMOS_READ(RTC_MONTH);
		year = CMOS_READ(RTC_YEAR);
	} while (sec != CMOS_READ(RTC_SECONDS));

	wday = CMOS_READ(RTC_DAY_OF_WEEK);
	control = CMOS_READ(RTC_CONTROL);

	twelve_hour = hour & (WTC_HOURS_12 | WTC_HOURS_PM);
	hour &= ~(WTC_HOURS_12 | WTC_HOURS_PM);

	if (!(control & RTC_DM_BINARY)) {
		sec = bcd2bin(sec);
		min = bcd2bin(min);
		hour = bcd2bin(hour);
		mday = bcd2bin(mday);
		mon = bcd2bin(mon);
		year = bcd2bin(year);
	}

	if (!(control & RTC_24H)) {
		if (hour == 12)
			hour = 0;
		if (twelve_hour & WTC_HOURS_PM)
			hour += 12;
	}

	year += (year < WTC_YEAR_BASE) ? 2000 : 1900;

	tm->tm_sec = sec;
	tm->tm_min = min;
	tm->tm_hour = hour;
	tm->tm_mday = mday;
	tm->tm_mon = mon - 1;
	tm->tm_year = year - 1900;
	tm->tm_wday = wday - 1;
	tm->tm_yday = 0;
	tm->tm_isdst = 0;

	return rtc_valid_tm(tm);
}

static int wtc_set_time(struct device *dev, struct rtc_time *tm)
{
	unsigned int control;
	unsigned int sec, min, hour, mday, mon, year;

	if (rtc_valid_tm(tm))
		return -EINVAL;

	sec = tm->tm_sec;
	min = tm->tm_min;
	hour = tm->tm_hour;
	mday = tm->tm_mday;
	mon = tm->tm_mon + 1;
	year = (tm->tm_year + 1900) % 100;

	control = CMOS_READ(RTC_CONTROL);

	if (!(control & RTC_DM_BINARY)) {
		sec = bin2bcd(sec);
		min = bin2bcd(min);
		mday = bin2bcd(mday);
		mon = bin2bcd(mon);
		year = bin2bcd(year);
	}

	if (!(control & RTC_24H) && hour > 12) {
		hour -= 12;
		hour |= WTC_HOURS_PM;
	}
	if (!(control & RTC_DM_BINARY))
		hour = bin2bcd(hour);

	/* Stop the chip from updating while we write to it */
	CMOS_WRITE(control | RTC_SET, RTC_CONTROL);

	CMOS_WRITE(sec, RTC_SECONDS);
	CMOS_WRITE(min, RTC_MINUTES);
	CMOS_WRITE(hour, RTC_HOURS);
	CMOS_WRITE(mday, RTC_DAY_OF_MONTH);
	CMOS_WRITE(mon, RTC_MONTH);
	CMOS_WRITE(year, RTC_YEAR);

	CMOS_WRITE(control & ~RTC_SET, RTC_CONTROL);

	return 0;
}

static const struct rtc_class_ops wtc_rtc_ops = {
	.read_time	= wtc_read_time,
	.set_time	= wtc_set_time,
};

static int wtc_probe(struct platform_device *pdev)
{
	struct rtc_device *rtc;

	/*
	 * ka4x_clock_read() needs the clock page, which the machine vector
	 * gets in time_init().
	 */
	if (!mv || !mv->clock_base)
		return -ENODEV;

	/*
	 * Switch the chip to binary 24 hour mode.  get_cmos_time() and
	 * set_rtc_mmss() look at the same bits, so everything agrees on what
	 * the registers hold.
	 */
	CMOS_WRITE(CMOS_READ(RTC_CONTROL) | RTC_24H | RTC_DM_BINARY,
		   RTC_CONTROL);

	rtc = devm_rtc_allocate_device(&pdev->dev);
	if (IS_ERR(rtc))
		return PTR_ERR(rtc);

	rtc->ops = &wtc_rtc_ops;

	return devm_rtc_register_device(rtc);
}

static struct platform_driver wtc_driver = {
	.probe	= wtc_probe,
	.driver	= {
		.name	= "wtc",
	},
};

static int __init wtc_init(void)
{
	return platform_driver_register(&wtc_driver);
}
subsys_initcall(wtc_init);

MODULE_AUTHOR("Linux/VAX");
MODULE_DESCRIPTION("VAX watch chip");
MODULE_LICENSE("GPL");
