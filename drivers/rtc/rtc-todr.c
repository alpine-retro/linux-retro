// SPDX-License-Identifier: GPL-2.0
/*
 * rtc-todr.c - RTC class driver for the VAX Time Of Day Register.
 *
 * The TODR is a 32 bit processor register that counts up once every
 * 10 milliseconds and is read and written with MFPR and MTPR.  It has
 * no epoch of its own: whoever sets the clock decides what the counter
 * means, and a value of zero means that the clock has never been set.
 * VMS stores the time of year in it, that is, the number of 100Hz
 * ticks since the start of the year with 0x10000000 added, and we
 * write the same thing so that the firmware, the simulator and other
 * operating systems all see a meaningful value.
 *
 * The counter is only 32 bits wide, so it wraps after about 16 months.
 * We keep track of the relationship between the counter and wall clock
 * time from the moment the clock was last set, which is enough to
 * reconstruct the current time until it wraps.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/rtc.h>

#include <asm/mtpr.h>

/* The TODR counts at 100 Hz */
#define TODR_HZ		100

/* Marker that VMS adds to the tick count, and the bits it lives in */
#define TODR_VMS_MARK	0x10000000

#define TODR_SECS_PER_DAY	86400

/*
 * Wall clock time that corresponds to todr_base_ticks.  Both are
 * updated together when the clock is set, so that reads can work out
 * how much time has passed since then.
 */
static time64_t todr_base;
static u32 todr_base_ticks;

/* Decode the counter as a VMS style time of year */
static void todr_show_time_of_year(void)
{
	u32 ticks = __mfpr(PR_TODR);
	u32 secs;

	if (!ticks) {
		pr_info("todr: clock has not been set\n");
		return;
	}

	secs = (ticks - TODR_VMS_MARK) / TODR_HZ;

	pr_info("todr: counter 0x%08x, time of year day %u %02u:%02u:%02u\n",
		ticks, secs / TODR_SECS_PER_DAY + 1,
		(secs % TODR_SECS_PER_DAY) / 3600,
		(secs % 3600) / 60, secs % 60);
}

static int todr_read_time(struct device *dev, struct rtc_time *tm)
{
	u32 ticks = __mfpr(PR_TODR);
	time64_t now;

	if (!ticks)
		return -EINVAL;

	now = todr_base + (u32)(ticks - todr_base_ticks) / TODR_HZ;

	rtc_time64_to_tm(now, tm);

	return 0;
}

static int todr_set_time(struct device *dev, struct rtc_time *tm)
{
	struct rtc_time jan1 = *tm;
	time64_t secs = rtc_tm_to_time64(tm);
	time64_t year_start;
	u32 ticks;

	jan1.tm_mon = 0;
	jan1.tm_mday = 1;
	jan1.tm_hour = 0;
	jan1.tm_min = 0;
	jan1.tm_sec = 0;
	year_start = rtc_tm_to_time64(&jan1);

	ticks = TODR_VMS_MARK + (u32)(secs - year_start) * TODR_HZ;

	__mtpr(ticks, PR_TODR);

	todr_base = secs;
	todr_base_ticks = __mfpr(PR_TODR);

	return 0;
}

static const struct rtc_class_ops todr_rtc_ops = {
	.read_time	= todr_read_time,
	.set_time	= todr_set_time,
};

static int todr_probe(struct platform_device *pdev)
{
	struct rtc_device *rtc;

	todr_show_time_of_year();

	/*
	 * Whatever the clock currently holds, treat it as being correct
	 * as of now.  The counter itself is what keeps time from here on.
	 */
	todr_base = ktime_get_real_seconds();
	todr_base_ticks = __mfpr(PR_TODR);

	rtc = devm_rtc_allocate_device(&pdev->dev);
	if (IS_ERR(rtc))
		return PTR_ERR(rtc);

	rtc->ops = &todr_rtc_ops;

	return devm_rtc_register_device(rtc);
}

static struct platform_driver todr_driver = {
	.probe	= todr_probe,
	.driver	= {
		.name	= "todr",
	},
};

static int __init todr_init(void)
{
	return platform_driver_register(&todr_driver);
}
subsys_initcall(todr_init);

MODULE_AUTHOR("Linux/VAX");
MODULE_DESCRIPTION("VAX Time Of Day Register");
MODULE_LICENSE("GPL");
