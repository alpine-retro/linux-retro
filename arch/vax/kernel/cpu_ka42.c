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

#include <linux/types.h>	/* For NULL */
#include <linux/kernel.h>	/* For printk */
#include <linux/config.h>
#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/vaxcpu.h>
#include <asm/vsa.h>
#include <asm/clock.h>		/* For clock_init routines */
 
static void ka42_pre_vm_init(void)
{
	mv_ka42.sidex = *(unsigned int *)CVAX_SIDEX_ADDR;
}

static void ka42_post_vm_init(void)
{
#define KA42_CADR_S2E 0x80
#define KA42_CADR_S1E 0x40
#define KA42_CADR_ISE 0x20
#define KA42_CADR_DSE 0x10
	__mtpr(KA42_CADR_S2E|KA42_CADR_S1E|KA42_CADR_ISE|KA42_CADR_DSE, PR_CADR);

#ifdef CONFIG_DZ
	init_dz11_console(0x200A0000, 3);
	dz_serial_console_init();
#endif
}

static void ka42_init_devices(void)
{
#ifdef CONFIG_VSBUS
	vsbus_setup();
#endif
}

static const char *ka42_cpu_type_str(void)
{
   return "KA42";
}

struct vax_mv mv_ka42 = {
	.pre_vm_init = ka42_pre_vm_init,
	.post_vm_init = ka42_post_vm_init,
	.pre_vm_putchar = ka4x_prom_putchar,
	.pre_vm_getchar = ka4x_prom_getchar, 
	.post_vm_putchar = dz11_putchar,
	.post_vm_getchar = dz11_getchar,
	.init_devices = ka42_init_devices,
	.cpu_type_str = ka42_cpu_type_str,
	.clock_init = ka4x_clock_init,
};

