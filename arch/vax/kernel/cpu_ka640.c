/*
 *  $Id$
 *
 *  Copyright (C) 2000  Mattias Nordlund
 *
 *  This file contains machine vector handlers for the
 *  KA640 CPU in the MicroVAX 3400 series machines
 *
 */

#include <linux/types.h>  /* For NULL */
#include <linux/kernel.h>  /* For printk */

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/simple_io.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>   /* for clock_init routines */

void ka640_pre_vm_init(void);
void ka640_post_vm_init(void);
const char *ka640_cpu_type_str(void);

struct ka640_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};

struct ka640_machine_vector mv_ka640 = {
	{
		ka640_pre_vm_init,
		ka640_post_vm_init,

		mtpr_putchar,  /* pre_vm_putchar */
		mtpr_getchar,  /* pre_vm_getchar */

		mtpr_putchar,  /* post_vm_putchar */
		mtpr_getchar,  /* post_vm_getchar */

		NULL,          /* console_init() */

                NULL,          /* reboot */
                NULL,          /* halt */
		NULL,          /* mcheck - machine check */
	   
                NULL,          /* init_devices */

		ka640_cpu_type_str,
	        generic_clock_init,
	        NULL
	     
	},
	0	/* System ID Extension from ROM */
};

unsigned int *ka640_cacr = (unsigned int *)0x20084000;

void ka640_pre_vm_init(void)
{
   mv_ka640.sidex = *(unsigned int *)CVAX_SIDEX_ADDR;

   __mtpr(0, PR_CADR);

}

void ka640_post_vm_init(void)
{
#define KA640_CADR_S2E 0x80  /* Enable set 2 of level 1 cache */
#define KA640_CADR_S1E 0x40  /* Enable set 1 of level 1 cache */
#define KA640_CADR_ISE 0x20  /* Enable instruction caching in level 1 cache */
#define KA640_CADR_DSE 0x10  /* Enable data caching in level 1 cache */

   /* Writing to PR_CADR on the CVAX chip implicitly clears the level 1 cache */
   __mtpr(KA640_CADR_S2E|KA640_CADR_S1E|KA640_CADR_ISE|KA640_CADR_DSE, PR_CADR);

   register_console(&vax_console);

   printk("KA640 sidex = %08x\n", mv_ka640.sidex);
}

const char *ka640_cpu_type_str(void)
{
   return "KA640";
}

