#ifndef	_VAX_CLOCK_H_
#define	_VAX_CLOCK_H_

/*
 * VAX/Linux clock.h
 * Definitions for VAX clocks (interval counter and time-of-day)
 */

/* structure of ICCS register (Interval Clock Control and Status) */

#define ICCS_ERROR       (0x80000000)   /* counter overflowed, INTERRUPT
					   already set, write 1 to clear */
#define ICCS_INTERRUPT   (0x00000080)   /* Set when ICR overflows, write 1
					   to clear */
#define ICCS_TRANSFER    (0x00000040)   /* Copy NICR to ICR */
#define ICCS_SINGLESTEP  (0x00000020)   /* increment Interval Count Register
					   (ICR) by one, only if RUN is 0 */
#define ICCS_INTENABLE   (0x00000010)   /* enable clock interrupts */
#define ICCS_RUN         (0x00000001)   /* enable counter */

/* prototypes for clock handling functions in arch/vax/clock.c */
void generic_clock_init(void);
void ka4x_clock_init(void);

#endif /* _VAX_CLOCK_H_ */
