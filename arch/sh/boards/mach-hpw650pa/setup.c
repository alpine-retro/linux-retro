// SPDX-License-Identifier: GPL-2.0+
/*
 * Hitachi PERSONA HPW-650PA board support (SH7750V, HD64465 companion chip).
 *
 * Hardware facts from the NetBSD hpcsh support status page: SH4 SH7750V at
 * 128MHz, 640x480 64K colour, 16MB RAM, HD64465 + HD64464 (MQ100) graphics
 * + HD64560, PCMCIA via the HD64465.  NetBSD supports serial console and
 * partial PCMCIA only; keyboard access is reported to hang the machine.
 *
 * This file brings up the serial console and documents the missing pieces.
 * TODO: LCD framebuffer (HD64465/MQ100) and keyboard (HD64465 KBC).
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <asm/machvec.h>

static void __init hpw650pa_setup(char **cmdline_p)
{
	pr_info("HPW-650PA: serial-console-only bring-up; LCD/keyboard TODO\n");
}

static struct sh_machine_vector mv_hpw650pa __initmv = {
	.mv_name	= "hpw650pa",
	.mv_setup	= hpw650pa_setup,
};
