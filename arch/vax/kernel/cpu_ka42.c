/*
 *  $Id$
 *
 *  Copyright (C) 2000  Kenn Humborg
 *
 *  This file contains generic machine vector handlers for the
 *  KA42 CPUs in the early CVAX-based VAXstation 3100 
 *  machines (models 10 to 48)
 *
 */

#include <linux/types.h>   /* For NULL */
#include <linux/kernel.h>  /* For printk */

#include <linux/config.h>
#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/vaxcpu.h>
#include <asm/vsa.h>
#include <asm/clock.h>   /* for clock_init routines */
 
void ka42_init_devices(void);
void ka42_pre_vm_init(void);
void ka42_post_vm_init(void);
const char *ka42_cpu_type_str(void);

struct ka42_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};


struct ka42_machine_vector mv_ka42 = {
	{
		ka42_pre_vm_init,
		ka42_post_vm_init,

		ka4x_prom_putchar,  /* pre_vm_putchar */
		ka4x_prom_getchar,  /* pre_vm_getchar */

		dz11_putchar,  /* post_vm_putchar */
		dz11_getchar,  /* post_vm_getchar */

		NULL,          /* console_init() */

                NULL,          /* reboot */
                NULL,          /* halt */
	        NULL,	       /* mcheck - machine check */

                ka42_init_devices,          /* init_devices */

		ka42_cpu_type_str,
                ka4x_clock_init,   /* dallas rtc init */
                NULL                  /* clock base */
	},
	0	/* System ID Extension from ROM */
};

extern unsigned long dz_serial_console_init(unsigned long, unsigned long);

void ka42_pre_vm_init(void)
{
   mv_ka42.sidex = *(unsigned int *)CVAX_SIDEX_ADDR;
}

void ka42_post_vm_init(void)
{
#define KA42_CADR_S2E 0x80
#define KA42_CADR_S1E 0x40
#define KA42_CADR_ISE 0x20
#define KA42_CADR_DSE 0x10
   __mtpr(KA42_CADR_S2E|KA42_CADR_S1E|KA42_CADR_ISE|KA42_CADR_DSE, PR_CADR);

#ifdef CONFIG_DZ
   init_dz11_console(0x200A0000, 3);

   dz_serial_console_init(0, 0);
#endif
}

void ka42_init_devices(void)
{
#ifdef CONFIG_VSBUS
	vsbus_setup();
#endif
}

const char *ka42_cpu_type_str(void)
{
   return "KA42";
}


