/*
 *  This file contains machine vector handlers for the
 *  KA660 CPU in the VAXserver 4000-200 machines.
 *
 *  For the VAXserver machines I have, the SID is 14000006 and
 *  the sidex is 01370502.  The sidex seems to have a simlar
 *  breakdown that a CVAX with a Q22 bus has.  Bootstrap indicates
 *  a firmware rev 3.7 supporting this assumption.  If anyone knows
 *  differently, let me know.
 *
 */

#include <linux/types.h>   /* For NULL */
#include <linux/kernel.h>  /* For printk */

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/simple_io.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>   /* for clock_init routines */
 
void ka660_pre_vm_init(void);
void ka660_post_vm_init(void);
const char *ka660_cpu_type_str(void);


struct ka660_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};


struct ka660_machine_vector mv_ka660 = {
	{
	ka660_pre_vm_init,
	ka660_post_vm_init,

	mtpr_putchar,  /* pre_vm_putchar */
	mtpr_getchar,  /* pre_vm_getchar */

	mtpr_putchar,  /* post_vm_putchar */
	mtpr_getchar,  /* post_vm_getchar */

	NULL,          /* console_init */

        NULL,          /* reboot */
        NULL,          /* halt */
	NULL,          /* mcheck - machine check */
	   
        NULL,          /* init_devices */

	ka660_cpu_type_str,
	generic_clock_init,
	NULL
	}
};


void ka660_pre_vm_init(void)
{
	mv_ka660.sidex = *(unsigned int *)SOC_SIDEX_ADDR;
}


void ka660_post_vm_init(void)
{
   register_console(&vax_console);
}


const char *ka660_cpu_type_str(void)
{
   return "KA660";
}

