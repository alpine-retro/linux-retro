// SPDX-License-Identifier: GPL-2.0+
/*
 * Hitachi PERSONA HPW-50PAD / HPW-230JC board setup (SH7709R + HD64461).
 *
 * NetBSD hpcsh lists both as SH3 SH7709R 100MHz, 640x240 64K colour, 32MB,
 * HD64461 companion chip, PCMCIA and X server supported.  The hardware is
 * closely related to the HP Jornada 620/660/680/690, so we reuse the same
 * HD64461 CF/PCMCIA/framebuffer/keyboard stack.
 *
 * The keyboard layout is assumed to match the Jornada 680 one (both are
 * Japanese H/PC models with the same scan matrix); it can be overridden via
 * jornada680_kbd platform data once real hardware confirms the layout.
 * Speaker/touch/backlight GPIOs are Jornada-specific and left unverified.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/irq.h>
#include <linux/sh_intc.h>

#include <asm/hd64461.h>
#include <asm/io.h>
#include <asm/machvec.h>
#include <mach/hp6xx.h>

/* CF slot (HD64461 area 5), same wiring as the HP6xx family */
static struct resource cf_ide_resources[] = {
	[0] = {
		.start = 0x15000000 + 0x1f0,
		.end   = 0x15000000 + 0x1f0 + 0x08 - 0x01,
		.flags = IORESOURCE_MEM,
	},
	[1] = {
		.start = 0x15000000 + 0x1fe,
		.end   = 0x15000000 + 0x1fe + 0x01,
		.flags = IORESOURCE_MEM,
	},
	[2] = {
		.start = evt2irq(0xba0),
		.flags = IORESOURCE_IRQ,
	},
};

static struct platform_device cf_ide_device = {
	.name		= "pata_platform",
	.id		= -1,
	.num_resources	= ARRAY_SIZE(cf_ide_resources),
	.resource	= cf_ide_resources,
};

static struct platform_device persona_kbd_device = {
	.name	= "jornada680_kbd",
	.id	= -1,
};

static struct platform_device *persona_devices[] __initdata = {
	&cf_ide_device,
	&persona_kbd_device,
};

static void __init persona_init_irq(void)
{
	plat_irq_setup_pins(IRQ_MODE_IRQ);
}

static int __init persona_devices_setup(void)
{
	return platform_add_devices(persona_devices, ARRAY_SIZE(persona_devices));
}
device_initcall(persona_devices_setup);

static void __init persona_setup(char **cmdline_p)
{
	u16 v;

	/* Bring the HD64461 out of standby and enable both PCMCIA sockets. */
	v = inw(HD64461_STBCR);
	v |= HD64461_STBCR_SURTST | HD64461_STBCR_SIRST |
	     HD64461_STBCR_STM1ST | HD64461_STBCR_STM0ST |
	     HD64461_STBCR_SAFEST | HD64461_STBCR_SPC0ST |
	     HD64461_STBCR_SMIAST | HD64461_STBCR_SAFECKE_OST |
	     HD64461_STBCR_SAFECKE_IST;
#ifndef CONFIG_HD64461_ENABLER
	v |= HD64461_STBCR_SPC1ST;
#endif
	outw(v, HD64461_STBCR);

	v = inw(HD64461_GPADR);
	v |= HD64461_GPADR_PCMCIA0;
	outw(v, HD64461_GPADR);

	outw(HD64461_PCCGCR_VCC0 | HD64461_PCCSCR_VCC1, HD64461_PCC0GCR);
#ifndef CONFIG_HD64461_ENABLER
	outw(HD64461_PCCGCR_VCC0 | HD64461_PCCSCR_VCC1, HD64461_PCC1GCR);
#endif
}

static struct sh_machine_vector mv_hpw230jc __initmv = {
	.mv_name	= "hpw230jc",
	.mv_setup	= persona_setup,
	.mv_init_irq	= persona_init_irq,
};
