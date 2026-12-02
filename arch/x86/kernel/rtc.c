// SPDX-License-Identifier: GPL-2.0
/*
 * RTC related functions
 */
#include <linux/platform_device.h>
#include <linux/mc146818rtc.h>
#include <linux/export.h>
#include <linux/pnp.h>

#include <asm/vsyscall.h>
#include <asm/x86_init.h>
#include <asm/time.h>
#include <asm/setup.h>
#ifdef	CONFIG_X86_TOWNS
#include <asm/delay.h>
#endif	/* CONFIG_X86_TOWNS */

#ifdef CONFIG_X86_32
/*
 * This is a special lock that is owned by the CPU and holds the index
 * register we are working with.  It is required for NMI access to the
 * CMOS/RTC registers.  See arch/x86/include/asm/mc146818rtc.h for details.
 */
volatile unsigned long cmos_lock;
EXPORT_SYMBOL(cmos_lock);
#endif /* CONFIG_X86_32 */

DEFINE_SPINLOCK(rtc_lock);
EXPORT_SYMBOL(rtc_lock);

#ifdef	CONFIG_X86_TOWNS
static unsigned char rtc_event_mask = 0;
#endif /* CONFIG_X86_TOWNS */

/*
 * In order to set the CMOS clock precisely, mach_set_cmos_time has to be
 * called 500 ms after the second nowtime has started, because when
 * nowtime is written into the registers of the CMOS clock, it will
 * jump to the next second precisely 500 ms later. Check the Motorola
 * MC146818A or Dallas DS12887 data sheet for details.
 */
int mach_set_cmos_time(const struct timespec64 *now)
{
	unsigned long long nowtime = now->tv_sec;
	struct rtc_time tm;
	int retval = 0;

	rtc_time64_to_tm(nowtime, &tm);
	if (!rtc_valid_tm(&tm)) {
		retval = mc146818_set_time(&tm);
		if (retval)
			printk(KERN_ERR "%s: RTC write failed with error %d\n",
			       __func__, retval);
	} else {
		printk(KERN_ERR
		       "%s: Invalid RTC value: write of %llx to RTC failed\n",
			__func__, nowtime);
		retval = -EINVAL;
	}
	return retval;
}

void mach_get_cmos_time(struct timespec64 *now)
{
	struct rtc_time tm;

	/*
	 * If pm_trace abused the RTC as storage, set the timespec to 0,
	 * which tells the caller that this RTC value is unusable.
	 */
	if (!pm_trace_rtc_valid()) {
		now->tv_sec = now->tv_nsec = 0;
		return;
	}

	if (mc146818_get_time(&tm, 1000)) {
		pr_err("Unable to read current time from RTC\n");
		now->tv_sec = now->tv_nsec = 0;
		return;
	}

	now->tv_sec = rtc_tm_to_time64(&tm);
	now->tv_nsec = 0;
}

#ifdef CONFIG_X86_TOWNS
#define RTC_BASE	0x70
#define RTC_DATA	RTC_BASE
#define RTC_CMD		(RTC_BASE + 0x10)

#define RTC_READY 0x80

static int towns_rtc_cmos_read(int addr)
{
  int data;

  while(!(inb(RTC_DATA)& RTC_READY)) ;
  /* set reg. addr */
  outb(0x80, RTC_CMD);
  outb(addr, RTC_DATA);
  outb(0x81, RTC_CMD);
  outb(0x80, RTC_CMD);
  /* read */
  outb(0x84, RTC_CMD);
#if 0
  udelay(4);
#else
  outb(0,0x6c);
  outb(0,0x6c);
  outb(0,0x6c);
  outb(0,0x6c);
  outb(0,0x6c);
#endif
  data = inb(RTC_DATA) & 0x0f;
  /* end */
  outb_p(0x00, RTC_CMD);

  return (data);
}

static void towns_rtc_cmos_write(int addr, int data)
{
  while(!(inb(RTC_DATA)& RTC_READY)) ;
  /* set reg. addr */
  outb(0x80, RTC_CMD);
  outb(addr, RTC_DATA);
  outb(0x81, RTC_CMD);
  outb(0x80, RTC_CMD);
  /* write */
  outb(data, RTC_DATA);
  outb(0x82, RTC_CMD);
  udelay(4);
  outb(0x80, RTC_CMD);
  /* end */
  outb(0x00, RTC_CMD);
}
#endif	/* CONFIG_X86_TOWNS */

/* Routines for accessing the CMOS RAM/RTC. */
unsigned char rtc_cmos_read(unsigned char addr)
{
	unsigned char val;

#ifdef CONFIG_X86_TOWNS
	switch (addr) {
	    unsigned char ctrl;
	 case RTC_FREQ_SELECT:
	     val = (!(inb_p(RTC_DATA) & RTC_READY)) ? RTC_UIP : 0;
	     break;
	 case RTC_SECONDS:
	     val = towns_rtc_cmos_read(0) + towns_rtc_cmos_read(1) * 10;
	     break;
	 case RTC_MINUTES:
	     val = towns_rtc_cmos_read(2) + towns_rtc_cmos_read(3) * 10;
	     break;
	 case RTC_HOURS:
	     ctrl = towns_rtc_cmos_read(5);
	     val = towns_rtc_cmos_read(4) + (ctrl & 0x03) * 10;
	     if (ctrl & 0x04) /* P.M. ?  (12H clock) */
		 val += 12;
	     break;
	 case RTC_DAY_OF_WEEK:
	     val = towns_rtc_cmos_read(6);
	     break;
	 case RTC_DAY_OF_MONTH:
	     val = towns_rtc_cmos_read(7) + (towns_rtc_cmos_read(8) & 0x03) * 10;
	     break;
	 case RTC_MONTH:
	     val = towns_rtc_cmos_read(9) + towns_rtc_cmos_read(10) * 10;
	     break;
	 case RTC_YEAR:
	     val = towns_rtc_cmos_read(11) + towns_rtc_cmos_read(12) * 10;
	     if (val >= 100)
		val -= 100;
	     break;
	 case RTC_VALID:
	     val = RTC_VRT;
	     break;
	 case RTC_CONTROL:
	     val = rtc_event_mask | RTC_DM_BINARY;
	     val &= ~(RTC_24H);
	     if (towns_rtc_cmos_read(5) & 0x08) {
		 val |= RTC_24H;
	     }
	     break;
	 case RTC_INTR_FLAGS:
	 default:
	     val = 0;
	     break;
	}
#else
	lock_cmos_prefix(addr);
	outb(addr, RTC_PORT(0));
	val = inb(RTC_PORT(1));
	lock_cmos_suffix(addr);
#endif	/* not CONFIG_X86_TOWNS */

	return val;
}
EXPORT_SYMBOL(rtc_cmos_read);

void rtc_cmos_write(unsigned char val, unsigned char addr)
{
#ifdef CONFIG_X86_TOWNS
    switch (addr) {
     case RTC_YEAR:
	if (val <= 69)
		val += 100;
	 towns_rtc_cmos_write(12, val / 10);
	 towns_rtc_cmos_write(11, val % 10);
	 break;
     case RTC_MONTH:
	 towns_rtc_cmos_write(10, val / 10);
	 towns_rtc_cmos_write(9, val % 10);
	 break;
     case RTC_DAY_OF_MONTH:
	 towns_rtc_cmos_write(8, val / 10);
	 towns_rtc_cmos_write(7, val % 10);
	 break;
     case RTC_DAY_OF_WEEK:
	 towns_rtc_cmos_write(6,val);
	 break;
     case RTC_HOURS:
	 towns_rtc_cmos_write(5, (val / 10)|0x08);
	 towns_rtc_cmos_write(4, val % 10);
	 break;
     case RTC_MINUTES:
	 towns_rtc_cmos_write(3, val / 10);
	 towns_rtc_cmos_write(2, val % 10);
	 break;
     case RTC_SECONDS:
	 towns_rtc_cmos_write(1, val / 10);
	 towns_rtc_cmos_write(0, val % 10);
	 break;
     case RTC_CONTROL:
	 if (val & RTC_SET) {
	     towns_rtc_cmos_write(13,0); // reset
	 }
	 rtc_event_mask = val & ~(RTC_SET);
	 break;
     case RTC_FREQ_SELECT:
     default:
	 break;
    }
#else
	lock_cmos_prefix(addr);
	outb(addr, RTC_PORT(0));
	outb(val, RTC_PORT(1));
	lock_cmos_suffix(addr);
#endif /* TOWNS */
}
EXPORT_SYMBOL(rtc_cmos_write);

int update_persistent_clock64(struct timespec64 now)
{
	return x86_platform.set_wallclock(&now);
}

/* not static: needed by APM */
void read_persistent_clock64(struct timespec64 *ts)
{
	x86_platform.get_wallclock(ts);
}

#ifndef CONFIG_X86_TOWNS
static struct resource rtc_resources[] = {
	[0] = {
		.start	= RTC_PORT(0),
		.end	= RTC_PORT(1),
		.flags	= IORESOURCE_IO,
	},
	[1] = {
		.start	= RTC_IRQ,
		.end	= RTC_IRQ,
		.flags	= IORESOURCE_IRQ,
	}
};
#endif /* TOWNS */

static struct platform_device rtc_device = {
#ifdef CONFIG_X86_TOWNS
	.name		= "rtc-towns",
	.id		= -1,
#else
	.name		= "rtc_cmos",
	.id		= -1,
	.resource	= rtc_resources,
	.num_resources	= ARRAY_SIZE(rtc_resources),
#endif /* TOWNS */
};

static __init int add_rtc_cmos(void)
{
#ifdef CONFIG_PNP
	static const char * const ids[] __initconst =
	    { "PNP0b00", "PNP0b01", "PNP0b02", };
	struct pnp_dev *dev;
	int i;

	pnp_for_each_dev(dev) {
		for (i = 0; i < ARRAY_SIZE(ids); i++) {
			if (compare_pnp_id(dev->id, ids[i]) != 0)
				return 0;
		}
	}
#endif
	if (!x86_platform.legacy.rtc)
		return -ENODEV;

	platform_device_register(&rtc_device);
	dev_info(&rtc_device.dev,
		 "registered platform RTC device (no PNP device found)\n");

	return 0;
}
device_initcall(add_rtc_cmos);
