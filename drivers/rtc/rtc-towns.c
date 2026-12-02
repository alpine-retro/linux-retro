// SPDX-License-Identifier: GPL-2.0-only
/* rtc-towns: RTC driver based on rtc-generic.c
 *
 * Copyright (C) 2008 Kyle McMartin <kyle@mcmartin.ca> : rtc-generic.c
 * Copyright (C) 2013 Osamu KURATI <kurati@bigfoot.com> : towns port
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/time.h>
#include <linux/platform_device.h>
#include <linux/rtc.h>
#include <linux/mc146818rtc.h>

static int towns_get_time(struct device *dev, struct rtc_time *tm)
{
    mc146818_get_time(tm, 1000);

    return 0;
}

static int towns_set_time(struct device *dev, struct rtc_time *tm)
{
	if (mc146818_set_time(tm) < 0)
		return -EOPNOTSUPP;

	return 0;
}

static const struct rtc_class_ops towns_rtc_ops = {
	.read_time = towns_get_time,
	.set_time = towns_set_time,
};

static int __init towns_rtc_probe(struct platform_device *dev)
{
	struct rtc_device *rtc;

	rtc = devm_rtc_device_register(&dev->dev, "rtc-towns",
					&towns_rtc_ops, THIS_MODULE);

	if (IS_ERR(rtc)) {
		return PTR_ERR(rtc);
	}

	platform_set_drvdata(dev, rtc);

	return 0;
}

static struct platform_driver towns_rtc_driver = {
	.driver = {
		.name = "rtc-towns",
		.owner = THIS_MODULE,
	},
};

static bool platform_driver_registered = false;

static int __init towns_rtc_init(void)
{
	int retval = 0;

	if (!platform_driver_registered) {
		retval = platform_driver_probe(&towns_rtc_driver,
					       towns_rtc_probe);
		if (retval == 0)
			platform_driver_registered = true;
	}

	if (retval == 0)
		return 0;

	return retval;
}

static void __exit towns_rtc_exit(void)
{
	if (platform_driver_registered)
		platform_driver_unregister(&towns_rtc_driver);
}

module_init(towns_rtc_init);
module_exit(towns_rtc_exit);

MODULE_AUTHOR("Osamu KURATI <kurati@bigfoot.com>");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Towns RTC driver");
MODULE_ALIAS("platform:rtc-towns");
