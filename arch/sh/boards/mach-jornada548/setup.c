// SPDX-License-Identifier: GPL-2.0+
/*
 * HP Jornada 548 board setup (SH7709A 133MHz, HP F1796 ASIC).
 *
 * NetBSD hpcsh lists this machine with 240x320 64K colour, 32MB RAM and
 * no PCMCIA support.  Unlike the Jornada 680/690, which use the well-known
 * HD64461 companion chip, the 548 uses the HP F1796 ASIC, for which no
 * register documentation exists in this tree, in linux-hpc or in sh3-emu.
 *
 * Consequently this board brings up the on-chip SH7709A SCIF serial
 * console only.  LCD, keyboard, touchscreen, PCMCIA and power management
 * are left as TODO until the F1796 ASIC is documented.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <asm/machvec.h>

static void __init jornada548_setup(char **cmdline_p)
{
	pr_info("Jornada 548: serial console only; F1796 LCD/keyboard/PCMCIA TODO\n");
}

static struct sh_machine_vector mv_jornada548 __initmv = {
	.mv_name	= "jornada548",
	.mv_setup	= jornada548_setup,
};
