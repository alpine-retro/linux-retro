/*
 * Copyright (C) 2000  Kenn Humborg
 *
 * This file contains machine vector handlers for the
 * KA630 CPU in the MicroVAX II machines
 */

#include <linux/types.h>	/* For NULL */
#include <linux/kernel.h>	/* For printk */
#include <linux/err.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/vaxcpu.h>
#include <asm/clock.h>		/* For clock_init routines */

static const char *ka630_cpu_type_str(void)
{
	return "KA630";
}

struct vax_mv mv_ka630 = {
	.pre_vm_putchar = mtpr_putchar,
	.pre_vm_getchar = mtpr_getchar,
	.post_vm_putchar = mtpr_putchar,
	.post_vm_getchar = mtpr_getchar,
	.cpu_type_str = ka630_cpu_type_str,
	.clock_init = generic_clock_init,
	.has_console_uart = 1,
};

static struct cpu_match __CPU_MATCH cpumatch_ka630 = {
        .mv = &mv_ka630,
        .sid_mask = VAX_SID_FAMILY_MASK | UVAX2_SID_SUBTYPE_MASK,
        .sid_match = (VAX_UVAX2 << VAX_SID_FAMILY_SHIFT) |
                        (UVAX2_SID_SUBTYPE_KA630 << UVAX2_SID_SUBTYPE_SHIFT),
        .sidex_addr = 0,
        .sidex_mask = 0x00000000,
        .sidex_match = 0x00000000,
};

/*
 * The Q-bus adapter is part of the CPU, so the machine code is what
 * has to bring it up.  Without it there are no Q-bus devices at all.
 */
static int __init ka630_platform_device_init(void)
{
	if (!is_ka630())
		return -ENODEV;

	if (IS_ERR(platform_device_register_simple("ka630-qbus", -1, NULL, 0))) {
		pr_warn("KA630: unable to register the Q-bus adapter\n");
		return -ENODEV;
	}

	return 0;
}

arch_initcall(ka630_platform_device_init);

static struct cpu_match __CPU_MATCH cpumatch_charon = {
        .mv = &mv_ka630,
        .sid_mask = VAX_SID_FAMILY_MASK | UVAX2_SID_SUBTYPE_MASK,
        .sid_match = (VAX_UVAX2 << VAX_SID_FAMILY_SHIFT) |
                        (UVAX2_SID_SUBTYPE_CHARON << UVAX2_SID_SUBTYPE_SHIFT),
        .sidex_addr = 0,
        .sidex_mask = 0x00000000,
        .sidex_match = 0x00000000,
};

