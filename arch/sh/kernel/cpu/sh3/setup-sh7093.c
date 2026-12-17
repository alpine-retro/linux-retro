// SPDX-License-Identifier: GPL-2.0+
/*
 * SH7093 CPU setup (Cassiopeia A-50/A-51/A-55V).
 *
 * Register/vector facts from the sh3-emu A-51 board documentation:
 * on-chip timers at 0xfffffe20/0xfffffe40 (INTEVT 0x6c0/0x6e0),
 * SCIF at 0xfffffe70 (INTEVT 0x700-0x760), priority in 0xfffffee6.
 */

#include <linux/init.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/platform_device.h>
#include <linux/serial_sci.h>
#include <linux/sh_timer.h>
#include <linux/sh_intc.h>
#include <cpu/serial.h>
#include <asm/platform_early.h>

enum {
	UNUSED = 0,
	TMU0, TMU1, SCIF0,
};

static struct intc_vect vectors[] __initdata = {
	INTC_VECT(TMU0, 0x6c0), INTC_VECT(TMU1, 0x6e0),
	INTC_VECT(SCIF0, 0x700), INTC_VECT(SCIF0, 0x720),
	INTC_VECT(SCIF0, 0x740), INTC_VECT(SCIF0, 0x760),
};

static struct intc_prio_reg prio_registers[] __initdata = {
	{ 0xfffffee6, 0, 16, 4, /* IPRA */ { TMU0, TMU1, SCIF0 } },
};

static DECLARE_INTC_DESC(intc_desc, "sh7093", vectors, NULL,
			 NULL, prio_registers, NULL);

static struct plat_sci_port scif0_platform_data = {
	.type		= PORT_SCIF,
	.regtype	= SCIx_SH3_SCIF_REGTYPE,
};

static struct resource scif0_resources[] = {
	DEFINE_RES_MEM(0xfffffe70, 0x10),
	DEFINE_RES_IRQ(evt2irq(0x700)),
};

static struct platform_device scif0_device = {
	.name		= "sh-sci",
	.id		= 0,
	.resource	= scif0_resources,
	.num_resources	= ARRAY_SIZE(scif0_resources),
	.dev		= {
		.platform_data	= &scif0_platform_data,
	},
};

static struct sh_timer_config tmu0_platform_data = {
	.channels_mask = 3,
};

static struct resource tmu0_resources[] = {
	DEFINE_RES_MEM(0xfffffe20, 0x18),
	DEFINE_RES_IRQ(evt2irq(0x6c0)),
	DEFINE_RES_IRQ(evt2irq(0x6e0)),
};

static struct platform_device tmu0_device = {
	.name		= "sh-tmu-sh3",
	.id		= 0,
	.dev = {
		.platform_data	= &tmu0_platform_data,
	},
	.resource	= tmu0_resources,
	.num_resources	= ARRAY_SIZE(tmu0_resources),
};

static struct platform_device *sh7093_devices[] __initdata = {
	&scif0_device,
	&tmu0_device,
};

static int __init sh7093_devices_setup(void)
{
	return platform_add_devices(sh7093_devices, ARRAY_SIZE(sh7093_devices));
}
arch_initcall(sh7093_devices_setup);

static struct platform_device *sh7093_early_devices[] __initdata = {
	&scif0_device,
	&tmu0_device,
};

void __init plat_early_device_setup(void)
{
	sh_early_platform_add_devices(sh7093_early_devices,
				      ARRAY_SIZE(sh7093_early_devices));
}

void __init plat_irq_setup(void)
{
	register_intc_controller(&intc_desc);
	plat_irq_setup_sh3();
}
