// SPDX-License-Identifier: GPL-2.0
/*
 * rtc-fmr: Fujitsu FMR battery-backed MSM58321 clock.
 *
 * The chip protocol lives in arch/x86/platform/fmr/fmr_rtc.c because the
 * boot code needs it for the initial system time, long before the driver
 * model exists; this driver only publishes the same registers through the
 * RTC class.  Years are stored as two digits and values below 70 are taken
 * to be in the 2000s, as in the platform code.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/rtc.h>

#include <asm/fmr.h>

static int fmr_rtc_class_read_time(struct device *dev, struct rtc_time *tm)
{
	return fmr_rtc_read_time(tm);
}

static int fmr_rtc_class_set_time(struct device *dev, struct rtc_time *tm)
{
	return fmr_rtc_set_time(tm);
}

static const struct rtc_class_ops fmr_rtc_ops = {
	.read_time	= fmr_rtc_class_read_time,
	.set_time	= fmr_rtc_class_set_time,
};

static int fmr_rtc_probe(struct platform_device *pdev)
{
	struct rtc_device *rtc;
	struct rtc_time tm;

	rtc = devm_rtc_device_register(&pdev->dev, "rtc-fmr", &fmr_rtc_ops,
				       THIS_MODULE);
	if (IS_ERR(rtc))
		return PTR_ERR(rtc);

	platform_set_drvdata(pdev, rtc);

	if (!fmr_rtc_read_time(&tm))
		dev_info(&pdev->dev, "MSM58321 reads %04d-%02d-%02d %02d:%02d:%02d\n",
			 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
			 tm.tm_hour, tm.tm_min, tm.tm_sec);

	return 0;
}

static struct platform_driver fmr_rtc_driver = {
	.driver = {
		.name = "rtc-fmr",
	},
	.probe = fmr_rtc_probe,
};
module_platform_driver(fmr_rtc_driver);

MODULE_DESCRIPTION("Fujitsu FMR MSM58321 RTC driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:rtc-fmr");
