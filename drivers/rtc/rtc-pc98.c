// SPDX-License-Identifier: GPL-2.0
/*
 * rtc-pc98: NEC PC-9800 uPD4990A serial RTC.
 *
 * The early wallclock code in arch/x86/kernel/pc9800.c owns the chip
 * protocol; this driver exposes the same registers through the RTC class.
 * Years are stored as two digits; values below 80 are taken to be in the
 * 2000s, as in the platform code.
 */

#include <linux/bcd.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/rtc.h>

#include <asm/pc9800.h>

#define PC98_RTC_YEAR_CUTOFF	80

static int pc98_rtc_read_time(struct device *dev, struct rtc_time *tm)
{
	struct pc9800_rtc_raw raw;
	unsigned int year;

	pc9800_rtc_read_raw(&raw);

	tm->tm_sec = bcd2bin(raw.sec);
	tm->tm_min = bcd2bin(raw.min);
	tm->tm_hour = bcd2bin(raw.hour);
	tm->tm_mday = bcd2bin(raw.mday);
	tm->tm_mon = (raw.month_week >> 4) - 1;
	tm->tm_wday = raw.month_week & 0x0f;

	year = bcd2bin(raw.year);
	year += (year < PC98_RTC_YEAR_CUTOFF) ? 2000 : 1900;
	tm->tm_year = year - 1900;

	return 0;
}

static int pc98_rtc_set_time(struct device *dev, struct rtc_time *tm)
{
	struct pc9800_rtc_raw raw;

	raw.sec = bin2bcd(tm->tm_sec);
	raw.min = bin2bcd(tm->tm_min);
	raw.hour = bin2bcd(tm->tm_hour);
	raw.mday = bin2bcd(tm->tm_mday);
	raw.month_week = ((tm->tm_mon + 1) << 4) | tm->tm_wday;
	raw.year = bin2bcd((tm->tm_year + 1900) % 100);

	return pc9800_rtc_write_raw(&raw);
}

static const struct rtc_class_ops pc98_rtc_ops = {
	.read_time = pc98_rtc_read_time,
	.set_time = pc98_rtc_set_time,
};

static int pc98_rtc_probe(struct platform_device *pdev)
{
	struct rtc_device *rtc;

	rtc = devm_rtc_device_register(&pdev->dev, "rtc-pc98",
				       &pc98_rtc_ops, THIS_MODULE);
	if (IS_ERR(rtc))
		return PTR_ERR(rtc);

	platform_set_drvdata(pdev, rtc);

	return 0;
}

static struct platform_driver pc98_rtc_driver = {
	.driver = {
		.name = "rtc-pc98",
	},
	.probe = pc98_rtc_probe,
};
module_platform_driver(pc98_rtc_driver);

MODULE_DESCRIPTION("NEC PC-9800 uPD4990A RTC driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:rtc-pc98");
