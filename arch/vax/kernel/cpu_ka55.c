/*
 *  $Id$
 *
 *  Copyright (C) 2000  Kenn Humborg
 *
 *  This file contains generic machine vector handlers for the
 *  KA5 CPU in the NVAX-based MicroVAX 3100 Model 85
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
 
void ka55_pre_vm_init(void);
void ka55_post_vm_init(void);
void ka55_prom_putchar(int);
int ka55_prom_getchar(void);
void ka55_init_devices(void);

const char *ka55_cpu_type_str(void);

struct ka55_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};

struct ka55_machine_vector mv_ka55 = {
	{
		ka55_pre_vm_init,
		ka55_post_vm_init,

		ka55_prom_putchar,  /* pre_vm_putchar */
		ka55_prom_getchar,  /* pre_vm_getchar */

		dz11_putchar,  /* post_vm_putchar */
		dz11_getchar,  /* post_vm_getchar */

		NULL,          /* console_init */

		NULL,          /* reboot */
		NULL,          /* halt */

		NULL,          /* mcheck - machine check */
		ka55_init_devices,          /* init_devices */
	   
		ka55_cpu_type_str,
	        generic_clock_init,
	        NULL,
	},
	0	/* System ID Extension from ROM */
};

/* Defined over in drivers/char/dz.c */
extern unsigned long dz_serial_console_init(unsigned long, unsigned long);

void ka55_prom_putchar(int c)
{
	asm ("
		movl $0x2014044b, %%r11     # console page addr
	1:
		jsb *0x20(%%r11)           # ready to TX?
		blbc %%r0, 1b
		movl %0, %%r1
		jsb *0x24(%%r11)           # TX char in R11
	" : /* no outputs */ 
	  : "g"(c) 
	  : "r0", "r1", "r11" );
}

int ka55_prom_getchar(void)
{
        /* Not yet implemented */
        asm("halt");
        return 0;
}


void ka55_pre_vm_init(void)
{
   mv_ka55.sidex = *(unsigned int *)RIGEL_SIDEX_ADDR;
}

void ka55_post_vm_init(void)
{
#ifdef CONFIG_DZ
   init_dz11_console(0x25000000, 3);

   dz_serial_console_init(0, 0);
#endif
}

const char *ka55_cpu_type_str(void)
{
   return "KA55";
}

void ka55_init_devices(void)
{
#ifdef CONFIG_VSBUS
  vsbus_setup();
#endif
}
