/*
 *  $Id$
 *
 *  Copyright (C) 1995  Linus Torvalds
 *  VAX port copyright  atp 1998.
 *  (C) 2000  Erik Mouw <J.A.K.Mouw@its.tudelft.nl>
 *  
 *  22-oct-2000: Erik Mouw
 *     Added some simple do_gettimeofday() and do_settimeofday()
 *     functions. Not tested due to lack of disk space.
 *
 */

/*
 * Time handling on VAXen
 */

#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/init.h>

#include <asm/irq.h>
#include <asm/mtpr.h>
#include <asm/clock.h>

static void do_timer_interrupt(int vec_num, void *dev_id, struct pt_regs *regs);

void __init time_init(void)
{
	xtime.tv_usec = 0;
	xtime.tv_sec = 0;

	if (request_irq(0x30, do_timer_interrupt, 0, "timer", NULL)) {
		printk("Panic: unable to register timer interrupt handler\n");
		asm("halt");
	}

	/* Set the clock ticking and enable clock interrupts */
        __mtpr(ICCS_ERROR | ICCS_INTERRUPT |   /* clear error and interrupt bits */
		ICCS_TRANSFER |                /* Load ICR from NICR */
		ICCS_INTENABLE | ICCS_RUN,     /* enable interrupts and go */
		 PR_ICCS);
}

/* This is the interrupt service routine for the timer interrupt */

static void do_timer_interrupt(int vec_num, void *dev_id, struct pt_regs *regs)
{
	unsigned int iccs;

	iccs = __mfpr(PR_ICCS);

	if (iccs & ICCS_ERROR) {
		printk("Clock overrun\n");
	}

	do_timer(regs);

	/* The ARM says we should do this in the clock ISR.  It isn't
	   actually required on the KA650, as the ICCS register is
	   not fully implemented.  But I don't know about the other
	   CPU's yet */

	__mtpr(ICCS_INTERRUPT |    /* Clear interrupt bit */
		ICCS_ERROR |       /* Clear error bit */
		ICCS_TRANSFER |    /* Reload ICR from NICR */
		ICCS_RUN,          /* ... and go again */
		PR_ICCS);

}





/* 
 * Function to compensate the time offset caused by calling this
 * function (I think so, yes). This function definatively needs a real
 * implementation, but it works for now. -- Erik
 */
static unsigned long do_gettimeoffset(void)
{
	/* FIXME: do something useful over here */
	return 0;
}




/*
 * do_gettimeofday() and do_settimeofday()
 *
 * Looking at the ARM and i386 implementations, it is very well
 * possible that these functions are not correct, but without hardware
 * documentation I can't think of a way to make the proper
 * corrections -- Erik.
 */
void do_gettimeofday(struct timeval *tv)
{
	unsigned long flags;

	save_and_cli(flags);

	*tv = xtime;
	tv->tv_usec += do_gettimeoffset();

	restore_flags(flags);

	if (tv->tv_usec >= 1000000) {
		tv->tv_usec -= 1000000;
		tv->tv_sec++;
	}
}




void do_settimeofday(struct timeval *tv)
{
	unsigned long flags;

	save_and_cli(flags);
	/* This is revolting. We need to set the xtime.tv_usec
	 * correctly. However, the value in this location is
	 * is value at the last tick.
	 * Discover what correction gettimeofday
	 * would have done, and then undo it!
	 */
	tv->tv_usec -= do_gettimeoffset();

	if (tv->tv_usec < 0) {
		tv->tv_usec += 1000000;
		tv->tv_sec--;
	}

	xtime = *tv;
	time_adjust = 0;		/* stop active adjtime() */
	time_status |= STA_UNSYNC;
	time_maxerror = NTP_PHASE_LIMIT;
	time_esterror = NTP_PHASE_LIMIT;
	xtime = *tv;

	restore_flags(flags);
}
