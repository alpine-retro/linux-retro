/*
 *  This file contains machine vector handlers for the
 *  VXT CPU in the VXT2000 machines.
 *
 *  From mailing list messages the SID is 14000006 but NetBSD uses 14000008.
 */

#include <linux/types.h>   /* For NULL */
#include <linux/kernel.h>  /* For printk */

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/simple_io.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>   /* for clock_init routines */

void vxt_pre_vm_init(void);
void vxt_post_vm_init(void);
const char *vxt_cpu_type_str(void);


struct vxt_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};


struct vxt_machine_vector mv_vxt = {
	{
	vxt_pre_vm_init,
	vxt_post_vm_init,

	mtpr_putchar,  /* pre_vm_putchar */
	mtpr_getchar,  /* pre_vm_getchar */

	mtpr_putchar,  /* post_vm_putchar */
	mtpr_getchar,  /* post_vm_getchar */

	NULL,          /* console_init */

        NULL,          /* reboot */
        NULL,          /* halt */
	NULL,          /* mcheck - machine check */
	   
        NULL,          /* init_devices */

	vxt_cpu_type_str,
	generic_clock_init,
	NULL
	}
};


void vxt_pre_vm_init(void)
{
	mv_vxt.sidex = *(unsigned int *)SOC_SIDEX_ADDR;
}


void vxt_post_vm_init(void)
{
   register_console(&vax_console);
}


const char *vxt_cpu_type_str(void)
{
   return "VXT2000";
}

