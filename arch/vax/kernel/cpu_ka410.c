/*
 *  $Id$
 *
 *  Copyright (C) 2000  Kenn Humborg
 *
 *  This file contains machine vector handlers for the
 *  KA410 CPU in the MicroVAX 2000 machines
 *
 */

#include <linux/types.h>
#include <linux/kernel.h>	/* For printk */

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>		/* For clock_init routines */


extern unsigned long dz_serial_console_init(unsigned long, unsigned long);

void ka410_pre_vm_init(void);
void ka410_post_vm_init(void);
const char *ka410_cpu_type_str(void);

struct vax_mv mv_ka410 = {
	.mv = {
		.pre_vm_init = ka410_pre_vm_init,
		.post_vm_init = ka410_post_vm_init,
		.pre_vm_putchar = ka4x_prom_putchar,
		.pre_vm_getchar = ka4x_prom_getchar,
		.post_vm_putchar = dz11_putchar,
		.post_vm_getchar = dz11_getchar,
		.cpu_type_str = ka410_cpu_type_str,
                .clock_init = ka4x_clock_init,
	},
	.sidex = -1,
};

void ka410_pre_vm_init(void)
{
	/* Nothing to do here */
}

void ka410_post_vm_init(void)
{
#ifdef CONFIG_DZ
	init_dz11_console(0x200A0000, 3);
	dz_serial_console_init(0, 0);
#endif
}

const char *ka410_cpu_type_str(void)
{
	return "KA410";
}

