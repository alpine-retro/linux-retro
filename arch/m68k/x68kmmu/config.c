// SPDX-License-Identifier: GPL-2.0
/*
 * config.c - Sharp X68030 (MMU) platform specific drivers
 *
 * Copyright 2026 Yuichi Nakamura (@yunkya2)
 */

#include <linux/console.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/platform_data/simplefb.h>
#include <linux/timekeeping.h>

#include <asm/config.h>
#include <asm/machdep.h>
#include <asm/x68k.h>

static irqreturn_t x68k_timer_interrupt(int irq, void *dev_id)
{
	static int count;

	if (++count < CONFIG_X68K_LEGACY_TICK_DIVISOR)
		return IRQ_HANDLED;
	count = 0;

	legacy_timer_tick(CONFIG_X68K_LEGACY_TICK_DIVISOR);
	return IRQ_HANDLED;
}

/* Human68k keeps MFP Timer C running at 1kHz; reuse it as the tick source */
static void __init x68kmmu_sched_init(void)
{
	if (request_irq(X68K_MFP_IRQ(X68K_MFP_TIMER_C), x68k_timer_interrupt,
			IRQF_TIMER, "timer", NULL))
		pr_err("Couldn't register timer interrupt\n");
}

#if IS_ENABLED(CONFIG_FB_SIMPLE) && !IS_ENABLED(CONFIG_FB_X68K_TVRAM)
static int __init x68k_simplefb_init(void)
{
	static const struct simplefb_platform_data mode = {
		.width	= 512,
		.height	= 512,
		.stride	= 1024,
		.format	= "r5g5b5a1",
	};

	static struct resource res = {
		.start	= 0x00c00000,
		.end	= 0x00c7ffff,
		.flags	= IORESOURCE_MEM,
	};

	return PTR_ERR_OR_ZERO(platform_device_register_resndata(NULL,
					"simple-framebuffer",
					PLATFORM_DEVID_NONE,
					&res, 1, &mode, sizeof(mode)));
}

arch_initcall(x68k_simplefb_init);
#endif

void __init config_x68kmmu(void)
{
#ifdef CONFIG_X68K_IOCS_CONSOLE
	conswitchp = &x68k_iocs_con;
#endif

	mach_init_IRQ = x68kmmu_init_IRQ;
	mach_sched_init = x68kmmu_sched_init;
}
