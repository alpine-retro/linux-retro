/*
 * Copyright (C) 1995  Linus Torvalds
 * VAX port copyright  atp 1998.
 * (C) 2000  Erik Mouw <J.A.K.Mouw@its.tudelft.nl>
 * (C) 2002  atp, Kenn Humborg
 *
 * Time handling on VAXen: the battery backed clock is read at boot to
 * initialise the wall clock, and the interval clock drives a clock event
 * device at HZ.
 */

#include <linux/bcd.h>
#include <linux/clocksource.h>
#include <linux/clockchips.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/mc146818rtc.h>
#include <linux/time.h>
#include <linux/timekeeping.h>

#include <asm/clock.h>
#include <asm/irq.h>
#include <asm/mtpr.h>
#include <asm/mv.h>

/* the interval clock interrupt vector */
#define VAX_TIMER_IRQ	0x30

/* the interval clock counts at 1 MHz */
#define VAX_TIMER_FREQ	1000000

/* last time the cmos clock got updated */
static long last_rtc_update;

static struct clock_event_device vax_clockevent;

static int set_rtc_mmss(unsigned long nowtime);
unsigned long get_cmos_time(void);

static int vax_set_next_event(unsigned long delta,
			      struct clock_event_device *evt)
{
	__mtpr(0xffffffff - delta, PR_NICR);
	__mtpr(ICCS_ERROR | ICCS_INTERRUPT | ICCS_TRANSFER |
	       ICCS_INTENABLE | ICCS_RUN, PR_ICCS);
	return 0;
}

static int vax_set_periodic(struct clock_event_device *evt)
{
	return vax_set_next_event(DIV_ROUND_CLOSEST(VAX_TIMER_FREQ, HZ), evt);
}

static int vax_set_oneshot(struct clock_event_device *evt)
{
	__mtpr(ICCS_ERROR | ICCS_INTERRUPT, PR_ICCS);
	return 0;
}

static int vax_shutdown(struct clock_event_device *evt)
{
	/* clearing RUN stops the counter */
	__mtpr(ICCS_ERROR | ICCS_INTERRUPT, PR_ICCS);
	return 0;
}

static irqreturn_t vax_timer_interrupt(int irq, void *dev_id)
{
	unsigned int iccs;

	iccs = __mfpr(PR_ICCS);
	if (iccs & ICCS_ERROR)
		printk_once(KERN_WARNING "Clock overrun\n");

	/*
	 * The interval clock reloads itself from NICR when it overflows, so
	 * periodic mode needs no further programming here.
	 */
	vax_clockevent.event_handler(&vax_clockevent);

	return IRQ_HANDLED;
}

void __init time_init(void)
{
	/* Initialise the hardware clock */
	if (mv->clock_init) {
		pr_debug("Calling mv->clock_init()\n");
		mv->clock_init();
	} else
		pr_debug("No mv->clock_init(), so not calling it...\n");

	/*
	 * Some VAX CPUs are hardwired to trigger interrupts at 100Hz, so we
	 * need to pay attention to HZ always being 100 for compatibility
	 * reasons.  For all other machines we need to supply a value to get
	 * more than one interrupt per hour.
	 */
	if (mv->nicr_required)
		__mtpr(0xffffffff - DIV_ROUND_CLOSEST(VAX_TIMER_FREQ, HZ),
		       PR_NICR);

	vax_clockevent.name = "vax-timer";
	vax_clockevent.features = CLOCK_EVT_FEAT_PERIODIC |
				  CLOCK_EVT_FEAT_ONESHOT;
	vax_clockevent.set_next_event = vax_set_next_event;
	vax_clockevent.set_state_periodic = vax_set_periodic;
	vax_clockevent.set_state_oneshot = vax_set_oneshot;
	vax_clockevent.set_state_shutdown = vax_shutdown;
	vax_clockevent.rating = 100;
	vax_clockevent.cpumask = cpu_possible_mask;
	vax_clockevent.irq = VAX_TIMER_IRQ;

	if (request_irq(VAX_TIMER_IRQ, vax_timer_interrupt, IRQF_TIMER,
			"timer", &vax_clockevent))
		panic("Unable to register timer interrupt handler\n");

	/*
	 * The tick layer picks the mode it wants (periodic or oneshot) and
	 * programs the interval clock through the callbacks above.
	 */
	clockevents_config_and_register(&vax_clockevent, VAX_TIMER_FREQ,
					0x100, 0xffffffff);
}

/*
 * In order to set the CMOS clock precisely, set_rtc_mmss has to be called
 * 500 ms after the second nowtime has started, because when nowtime is
 * written into the registers of the CMOS clock, it will jump to the next
 * second precisely 500 ms later.  Check the Motorola MC146818A or Dallas
 * DS12887 data sheet for details.
 *
 * BUG: This routine does not handle hour overflow properly; it just sets
 *      the minutes.  Usually you will only notice that after reboot!
 */
static int set_rtc_mmss(unsigned long nowtime)
{
	int retval = 0;
	int real_seconds, real_minutes, cmos_minutes;
	unsigned char save_control, save_freq_select;

	/* gets recalled with irq locally disabled */
	save_control = CMOS_READ(RTC_CONTROL); /* tell the clock it's being set */
	CMOS_WRITE((save_control | RTC_SET), RTC_CONTROL);

	save_freq_select = CMOS_READ(RTC_FREQ_SELECT); /* stop and reset prescaler */
	CMOS_WRITE((save_freq_select | RTC_DIV_RESET2), RTC_FREQ_SELECT);

	cmos_minutes = CMOS_READ(RTC_MINUTES);
	if (!(save_control & RTC_DM_BINARY) || RTC_ALWAYS_BCD)
		cmos_minutes = bcd2bin(cmos_minutes);

	/*
	 * since we're only adjusting minutes and seconds, don't interfere
	 * with hour overflow.  This avoids messing with unknown time zones
	 * but requires your RTC not to be off by more than 15 minutes
	 */
	real_seconds = nowtime % 60;
	real_minutes = nowtime / 60;
	if (((abs(real_minutes - cmos_minutes) + 15) / 30) & 1)
		real_minutes += 30;		/* correct for half hour time zone */
	real_minutes %= 60;

	if (abs(real_minutes - cmos_minutes) < 30) {
		if (!(save_control & RTC_DM_BINARY) || RTC_ALWAYS_BCD) {
			real_seconds = bin2bcd(real_seconds);
			real_minutes = bin2bcd(real_minutes);
		}
		CMOS_WRITE(real_seconds, RTC_SECONDS);
		CMOS_WRITE(real_minutes, RTC_MINUTES);
	} else {
		printk(KERN_WARNING
		       "set_rtc_mmss: can't update from %d to %d\n",
		       cmos_minutes, real_minutes);
		retval = -1;
	}

	/* The following flags have to be released exactly in this order,
	 * otherwise the DS12887 (popular MC146818A clone with integrated
	 * battery and quartz) will not reset the oscillator and will not
	 * update precisely 500 ms later.  You won't find this mentioned in
	 * the Dallas Semiconductor data sheets, but who believes data
	 * sheets anyway ...                           -- Markus Kuhn
	 */
	CMOS_WRITE(save_control, RTC_CONTROL);
	CMOS_WRITE(save_freq_select, RTC_FREQ_SELECT);

	return retval;
}

/*
 * Read the wall clock from the persistent clock at boot.
 */
void read_persistent_clock64(struct timespec64 *ts)
{
	time64_t now = get_cmos_time();

	ts->tv_sec = now;
	ts->tv_nsec = 0;
}

/*
 * Write the wall clock back to the persistent clock, called by the NTP
 * machinery every ~11 minutes when the clock is synchronised.
 */
int update_persistent_clock64(struct timespec64 *now)
{
	unsigned long secs = now->tv_sec;

	if (secs - last_rtc_update < 660)
		return 0;

	if (set_rtc_mmss(secs) == 0)
		last_rtc_update = secs;
	else
		last_rtc_update = secs - 600;	/* do it again in 60 s */

	return 0;
}

unsigned long get_cmos_time(void)
{
	unsigned int year, mon, day, hour, min, sec;
	int i;

	/* The Linux interpretation of the CMOS clock register contents:
	 * When the Update-In-Progress (UIP) flag goes from 1 to 0, the
	 * RTC registers show the second which has precisely just started.
	 * Let's hope other operating systems interpret the RTC the same way.
	 */
	/* read RTC exactly on falling edge of update flag */
	for (i = 0 ; i < 1000000 ; i++)	/* may take up to 1 second... */
		if (CMOS_READ(RTC_FREQ_SELECT) & RTC_UIP)
			break;
	for (i = 0 ; i < 1000000 ; i++)	/* must try at least 2.228 ms */
		if (!(CMOS_READ(RTC_FREQ_SELECT) & RTC_UIP))
			break;
	do { /* Isn't this overkill ? UIP above should guarantee consistency */
		sec = CMOS_READ(RTC_SECONDS);
		min = CMOS_READ(RTC_MINUTES);
		hour = CMOS_READ(RTC_HOURS);
		day = CMOS_READ(RTC_DAY_OF_MONTH);
		mon = CMOS_READ(RTC_MONTH);
		year = CMOS_READ(RTC_YEAR);
	} while (sec != CMOS_READ(RTC_SECONDS));
	if (!(CMOS_READ(RTC_CONTROL) & RTC_DM_BINARY) || RTC_ALWAYS_BCD) {
		sec = bcd2bin(sec);
		min = bcd2bin(min);
		hour = bcd2bin(hour);
		day = bcd2bin(day);
		mon = bcd2bin(mon);
		year = bcd2bin(year);
	}
	if ((year += 1900) < 1970)
		year += 100;
	return mktime64(year, mon, day, hour, min, sec);
}
