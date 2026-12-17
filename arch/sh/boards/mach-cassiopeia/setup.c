// SPDX-License-Identifier: GPL-2.0+
/*
 * Casio Cassiopeia A-50/A-51/A-55V board setup (SH7093/SH7093R + FM-7403).
 *
 * Hardware facts from sh3-emu docs/machines/a-51.md: VRAM 128KB at
 * 0x08000000, ASIC registers at 0x10000000, 9x8 key matrix, SCIF and
 * timers on-chip.  Geometry defaults to the emulator's 480x240 2bpp;
 * NetBSD's table says 640x240, so this is exposed via platform data.
 *
 * PCMCIA, touchscreen, sound, backlight polarity and suspend remain TODO.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/platform_data/casio_fb.h>
#include <linux/platform_data/casio_kbd.h>
#include <asm/machvec.h>

#define CASIO_ASIC_PHYS	0x10000000
#define CASIO_ASIC_SIZE	0x400
#define CASIO_VRAM_PHYS	0x08000000
#define CASIO_VRAM_SIZE	0x20000

static void __iomem *casio_asic;

static void casio_backlight(int on)
{
	u16 v;

	if (!casio_asic)
		return;
	v = readw(casio_asic + 0x08);
	if (on)
		v |= BIT(7);
	else
		v &= ~BIT(7);
	writew(v, casio_asic + 0x08);
}

static struct casio_fb_pdata casio_fb_data = {
	.phys		= CASIO_VRAM_PHYS,
	.vram_size	= CASIO_VRAM_SIZE,
	.xres		= 480,
	.yres		= 240,
	.stride		= 256,
	.backlight	= casio_backlight,
};

static struct platform_device casio_fb_device = {
	.name	= "casio-fb",
	.id	= -1,
	.dev	= { .platform_data = &casio_fb_data },
};

static struct resource casio_kbd_resources[] = {
	DEFINE_RES_MEM(CASIO_ASIC_PHYS, CASIO_ASIC_SIZE),
};

static struct platform_device casio_kbd_device = {
	.name		= "casio-kbd",
	.id		= -1,
	.num_resources	= ARRAY_SIZE(casio_kbd_resources),
	.resource	= casio_kbd_resources,
};

static struct platform_device *casio_devices[] __initdata = {
	&casio_fb_device,
	&casio_kbd_device,
};

static int __init casio_devices_setup(void)
{
	casio_asic = ioremap(CASIO_ASIC_PHYS, CASIO_ASIC_SIZE);
	if (!casio_asic)
		return -ENOMEM;
	return platform_add_devices(casio_devices, ARRAY_SIZE(casio_devices));
}
device_initcall(casio_devices_setup);

static void __init casio_setup(char **cmdline_p)
{
	pr_info("Cassiopeia: FM-7403 FB/keyboard; PCMCIA/touch/audio TODO\n");
}

static struct sh_machine_vector mv_cassiopeia __initmv = {
	.mv_name	= "cassiopeia",
	.mv_setup	= casio_setup,
};
