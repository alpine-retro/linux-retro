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
#include <linux/kernel.h>  /* For printk */

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>   /* for clock_init routines */


void ka410_pre_vm_init(void);
void ka410_post_vm_init(void);
const char *ka410_cpu_type_str(void);

struct ka410_machine_vector {
	struct vax_mv mv;
};

struct ka410_machine_vector mv_ka410 = {
	{
		ka410_pre_vm_init,
		ka410_post_vm_init,

		ka4x_prom_putchar,  /* pre_vm_putchar */
		ka4x_prom_getchar,  /* pre_vm_getchar */

		dz11_putchar,  /* post_vm_putchar */
		dz11_getchar,  /* post_vm_getchar */

		NULL,          /* console_init */

                NULL,          /* reboot */
                NULL,          /* halt */
	        
	        NULL,	       /* mcheck - machine check */

                NULL,          /* init_devices */

		ka410_cpu_type_str,
                ka4x_clock_init,   /* dallas rtc init */
                NULL                  /* clock base */
	}
};

extern unsigned long dz_serial_console_init(unsigned long, unsigned long);

void ka410_pre_vm_init(void)
{
   /* Nothing to do here */
}

void ka410_post_vm_init(void)
{
#ifdef CONFIG_DZ
   init_dz11_console(0x200A0000, 3);

   dz_serial_console_init(0,0);
#endif
}

const char *ka410_cpu_type_str(void)
{
   return "KA410";
}

