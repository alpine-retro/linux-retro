/*
 *  $Id$
 *
 *  Copyright (C) 2000  Kenn Humborg
 *
 *  This file contains machine vector handlers for the
 *  KA650 CPU in the MicroVAX III series machines
 *
 */

#include <linux/types.h>  /* For NULL */
#include <linux/kernel.h>  /* For printk */

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/simple_io.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>   /* for clock_init routines */
 
void ka650_pre_vm_init(void);
void ka650_post_vm_init(void);
const char *ka650_cpu_type_str(void);

struct ka650_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};

struct ka650_machine_vector mv_ka650 = {
	{
		ka650_pre_vm_init,
		ka650_post_vm_init,

		mtpr_putchar,  /* pre_vm_putchar */
		mtpr_getchar,  /* pre_vm_getchar */

		mtpr_putchar,  /* post_vm_putchar */
		mtpr_getchar,  /* post_vm_getchar */

		NULL,          /* console_init */

                NULL,          /* reboot */
                NULL,          /* halt */
		NULL,          /* mcheck - machine check */
	   
                NULL,          /* init_devices */

		ka650_cpu_type_str,
	        generic_clock_init,
	        NULL
	},
	0	/* System ID Extension from ROM */
};

unsigned int *ka650_cacr = (unsigned int *)0x20084000;

extern void iprcons_serial_console_init(void);

void ka650_pre_vm_init(void)
{
   mv_ka650.sidex = *(unsigned int *)CVAX_SIDEX_ADDR;

   /* Disable the level 1 and level 2 caches.  My docs say that the
      caches are disabled automatically at power up and when DCOK
      is negated when the processor is halted.  The firmware BOOT
      command might also do this, but I can't find any docs to 
      prove this. */
   __mtpr(0, PR_CADR);

   *ka650_cacr = 0;

   /* We need to clear out the second level cache at some point.
      On the KA650, you do this by writing directly to the cache
      diagnostic space at 0x10000000 (physical).  The cache enable
      bit is also set here, but the cache won't actually start
      caching until the level 1 cache is enabled in post_vm_init() */

#define KA650_CACR_CPE 0x20  /* Level 2 cache parity error (write to clear) */
#define KA650_CACR_CEN 0x10  /* Level 2 cache enable */

#define KA650_L2CACHE_DIAG_ADDR 0x10000000
#define KA650_L2CACHE_DIAG_SIZE 0x00010000

   memset((void *)KA650_L2CACHE_DIAG_ADDR, 0, KA650_L2CACHE_DIAG_SIZE);

   *ka650_cacr = KA650_CACR_CPE | KA650_CACR_CEN;

}

void ka650_post_vm_init(void)
{
#define KA650_CADR_S2E 0x80  /* Enable set 2 of level 1 cache */
#define KA650_CADR_S1E 0x40  /* Enable set 1 of level 1 cache */
#define KA650_CADR_ISE 0x20  /* Enable instruction caching in level 1 cache */
#define KA650_CADR_DSE 0x10  /* Enable data caching in level 1 cache */

   /* Writing to PR_CADR on the CVAX chip implicitly clears the level 1 cache */
   __mtpr(KA650_CADR_S2E|KA650_CADR_S1E|KA650_CADR_ISE|KA650_CADR_DSE, PR_CADR);

#if defined(CONFIG_SERIAL_IPR) && defined(CONFIG_SERIAL_CONSOLE)
   iprcons_serial_console_init();
#endif

   printk("KA650 sidex = %08x\n", mv_ka650.sidex);
}

const char *ka650_cpu_type_str(void)
{
   return "KA650";
}

