/*
 * mc146818.h.  macros for /dev/rtc (see drivers/char/rtc.c
 *              and functions in arch/vax/kernel/time.c
 * 
 * Copyright atp Mar 2002.
 * 
 * Adapted from asm-mips/mc146818rtc.h for decstations.
 * 
 *  There are two types of "hardware clock" for the VAX family of 
 * systems. These are the TODR (time of day register) used on the
 * big vaxes, and the standard CMOS clock, which is based on the 
 * familiar dallas chip, used in the desktop vaxes (KA41, 42, etc.. 
 * 
 *  This file only addresses the desktop vax CMOS clock.  
 */
#ifndef _ASM_MC146818RTC_H
#define _ASM_MC146818RTC_H

#include <linux/config.h>
#include <asm/mv.h>       /* machine vector */

#ifndef RTC_PORT
#define RTC_PORT(x)	((x))
#endif


/* access macros for the clock page. */
/* -- we should have these in the mv too, perhaps with a
 *    single rtc_ops structure like the mips, which the 
 *    mv entry can point at. However at the mo, we only 
 *    have a real implementation for the ka4x cmos clock.
 */
unsigned char ka4x_clock_read(unsigned long addr);
void ka4x_clock_write(unsigned char val, unsigned long addr);

#define CMOS_READ(addr) ({  \
     ka4x_clock_read(addr); \
})
  
#define CMOS_WRITE(val, addr) ({  \
     ka4x_clock_write(val, addr); \
})

#define RTC_ALWAYS_BCD 0

/* for the time being, unless there is a vsbus int for it */
#define RTC_IRQ 0

#endif /* _ASM_MC146818RTC_H */
