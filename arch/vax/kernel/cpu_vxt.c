/*
 *  This file contains machine vector handlers for the
 *  VXT CPU in the VXT2000 machines.
 *
 *  From mailing list messages the SID is 14000006 but NetBSD uses 14000008.
 * 
 *  This may work for other ka48 based systems,
 *  
 *  may 2002. It looks as if the 20040058 address is right for prom output.
 */

/* FIXME: recent VXT work in 2.4 needs to be pulled over */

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

	ka4x_prom_putchar,  /* pre_vm_putchar */
	ka4x_prom_getchar,  /* pre_vm_getchar */

	dz11_putchar,  /* post_vm_putchar */
	dz11_getchar,  /* post_vm_getchar */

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

extern unsigned long dz_serial_console_init(unsigned long, unsigned long);

void vxt_pre_vm_init(void)
{
	mv_vxt.sidex = *(unsigned int *)SOC_SIDEX_ADDR;
}


void vxt_post_vm_init(void)
{
#ifdef CONFIG_DZ   
   init_dz11_console(0x200A0000, 3);
   dz_serial_console_init(0, 0);
#endif
}


const char *vxt_cpu_type_str(void)
{
   return "VXT2000";
}

