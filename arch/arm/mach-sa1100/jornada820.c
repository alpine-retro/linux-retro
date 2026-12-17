// SPDX-License-Identifier: GPL-2.0+
/*
 * HP Jornada 820 init code (SA-1100 + SA-1101 companion chip).
 *
 * Based on the 2.4 Jornada 820 patch by George Almasi, which itself drew on
 * John Ankcorn's Jornada 720 work.  The WinCE loader leaves the hardware in
 * a usable state; we re-init the SA-1101 clocks and take over its interrupts.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/gpio/machine.h>
#include <linux/platform_data/sa11x0-serial.h>
#include <linux/platform_device.h>
#include <linux/ioport.h>
#include <video/sa1100fb.h>

#include <asm/hardware/ssp.h>
#include <asm/mach-types.h>
#include <asm/mach/arch.h>
#include <asm/mach/map.h>
#include <asm/setup.h>

#include <mach/hardware.h>
#include <mach/irqs.h>
#include <mach/sa1101.h>

#include "generic.h"

#define SA1101_VIRT_BASE	0xf4000000

static struct map_desc jornada820_io_desc[] __initdata = {
	{
		.virtual	= SA1101_VIRT_BASE,
		.pfn		= __phys_to_pfn(SA1101_PHYS_BASE),
		.length		= SA1101_MAP_SIZE,
		.type		= MT_DEVICE,
	},
};

static void jornada820_backlight_power(int on)
{
	if (on) {
		GPSR = GPIO_GPIO23;
		sa1101_set_dac(sa1101_get(), 0xc0, 0xc0);
	} else {
		GPCR = GPIO_GPIO23;
		sa1101_set_dac(sa1101_get(), 0, 0);
	}
}

static struct sa1100fb_mach_info jornada820_lcd_info = {
	.pixclock	= 305000,
	.bpp		= 8,
	.xres		= 640,
	.yres		= 480,

	.hsync_len	= 3,
	.vsync_len	= 1,
	.left_margin	= 2,
	.upper_margin	= 0,
	.right_margin	= 2,
	.lower_margin	= 0,

	.sync		= FB_SYNC_HOR_HIGH_ACT | FB_SYNC_VERT_HIGH_ACT,

	.lccr0		= LCCR0_Color | LCCR0_Dual | LCCR0_DPD | LCCR0_Pas,
	.lccr3		= LCCR3_ACBsDiv(512),

	.backlight_power = jornada820_backlight_power,
};

static struct resource jornada820_kbd_resources[] = {
	DEFINE_RES_IRQ(IRQ_GPIO0),
};

static struct platform_device jornada820_kbd_device = {
	.name		= "jornada820_kbd",
	.id		= -1,
	.num_resources	= ARRAY_SIZE(jornada820_kbd_resources),
	.resource	= jornada820_kbd_resources,
};

static struct platform_device *devices[] __initdata = {
	&jornada820_kbd_device,
};

static void __init jornada820_map_io(void)
{
	sa1100_map_io();
	iotable_init(jornada820_io_desc, ARRAY_SIZE(jornada820_io_desc));

	sa1100_register_uart(0, 3);	/* RS232 */
	sa1100_register_uart(1, 1);	/* diagnostic */
}

static void __init jornada820_init(void)
{
	struct sa1101_data *sd;

	if (!machine_is_jornada820())
		return;

	/* Route the SSP pins and bring up the keyboard clock. */
	Ser4MCCR0 &= ~MCCR0_MCE;
	PPAR |= PPAR_SSPGPIO;
	GAFR |= (GPIO_GPIO10 | GPIO_GPIO11 | GPIO_GPIO12 | GPIO_GPIO13);
	GPDR |= (GPIO_GPIO10 | GPIO_GPIO12 | GPIO_GPIO13);
	GPDR &= ~GPIO_GPIO11;
	if (ssp_init())
		pr_warn("Jornada 820: SSP init failed\n");
	Ser4SSCR0 = SSCR0_DataSize(8) | SSCR0_Motorola | SSCR0_SSE |
		    SSCR0_SerClkDiv(8);
	ssp_enable();
	Ser4MCCR0 |= MCCR0_MCE;

	/* Chain the SA-1101 interrupt controller off SA-1100 GPIO14. */
	sd = sa1101_init(SA1101_PHYS_BASE, IRQ_GPIO14);
	if (IS_ERR(sd)) {
		pr_err("Jornada 820: SA-1101 init failed (%ld)\n", PTR_ERR(sd));
		return;
	}

	/* Bring the companion chip out of reset and program its clocks. */
	sa1101_wake(sd);

	sa11x0_register_lcd(&jornada820_lcd_info);
	platform_add_devices(devices, ARRAY_SIZE(devices));
}

MACHINE_START(JORNADA820, "HP Jornada 820")
	/* Maintainer: CodeBuddy (port from 2.4 by George Almasi) */
	.atag_offset	= 0x100,
	.map_io		= jornada820_map_io,
	.nr_irqs	= SA1100_NR_IRQS,
	.init_irq	= sa1100_init_irq,
	.init_time	= sa1100_timer_init,
	.init_machine	= jornada820_init,
	.init_late	= sa11x0_init_late,
	.restart	= sa11x0_restart,
MACHINE_END
