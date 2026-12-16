/*
 * linux/arch/vax/include/asm/timex.h
 *
 * vax architecture timex specifications
 * FIXME: this is wrong.
 */
#ifndef _ASM_VAX_TIMEX_H
#define _ASM_VAX_TIMEX_H

#define CLOCK_TICK_RATE	1193180 /* Underlying HZ */
#define CLOCK_TICK_FACTOR	20	/* Factor of both 1000000 and CLOCK_TICK_RATE */
#define FINETUNE ((((((long)LATCH * HZ - CLOCK_TICK_RATE) << SHIFT_HZ) * \
	(1000000/CLOCK_TICK_FACTOR) / (CLOCK_TICK_RATE/CLOCK_TICK_FACTOR)) \
		<< (SHIFT_SCALE-SHIFT_HZ)) / HZ)

typedef unsigned long long cycles_t;

extern cycles_t cacheflush_time;

static inline cycles_t get_cycles(void)
{
	return 0;
}

#endif /* ASM_VAX_TIMEX_H */
