/*
 *  $Id$
 *
 *  Copyright (C) 2000  Kenn Humborg
 *
 *  This file contains machine vector handlers for the
 *  KA630 CPU in the MicroVAX II machines
 *
 */

#include <linux/types.h>   /* For NULL */
#include <linux/kernel.h>  /* For printk */

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/simple_io.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>   /* for clock_init routines */
 
void ka630_pre_vm_init(void);
void ka630_post_vm_init(void);
const char *ka630_cpu_type_str(void);

struct ka630_machine_vector {
	struct vax_mv mv;
};

struct ka630_machine_vector mv_ka630 = {
	{
		ka630_pre_vm_init,
		ka630_post_vm_init,

		mtpr_putchar,  /* pre_vm_putchar */
		mtpr_getchar,  /* pre_vm_getchar */

		mtpr_putchar,  /* post_vm_putchar */
		mtpr_getchar,  /* post_vm_getchar */

		NULL,          /* console_init() */

                NULL,          /* reboot */
                NULL,          /* halt */
		NULL,          /* mcheck - machine check */
	   
                NULL,          /* init_devices */

		ka630_cpu_type_str,
	        generic_clock_init,
	        NULL
	}
};

void ka630_pre_vm_init(void)
{
   /* Nothing to do here */
}

void ka630_post_vm_init(void)
{
   register_console(&vax_console);
}

const char *ka630_cpu_type_str(void)
{
   return "KA630";
}

