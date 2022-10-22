// SPDX-License-Identifier: GPL-2.0-only
/*
 * Phytium FT-1500A power off and restart.
 *
 * The FT-1500A boot firmware predates PSCI: there is no SYSTEM_OFF or
 * SYSTEM_RESET call to make, and no reset controller either.  Both are wired
 * to two pins of the SoC's GPIO block at 0x28006000 instead, which is laid out
 * as three words per 8-pin bank: the output register, the direction register
 * and a register selecting between software control and a hardware function.
 *
 *   pin 13 pulled low, pin 14 high -> power off
 *   pin 13 high, pin 14 pulled low -> reset
 *
 * Both pins idle as hardware-driven inputs, so the sequence first drives them
 * high while they are still inputs, then switches them to software-driven
 * outputs, and only then drops the pin that does the work.  There is nothing to
 * poll afterwards: the SoC cuts power or asserts reset a few milliseconds
 * later, and the CPU spins until it does.
 */

#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/pm.h>
#include <linux/printk.h>
#include <linux/processor.h>
#include <linux/reboot.h>

#define FT1500A_GPIO_BASE	0x28006000
#define FT1500A_GPIO_SIZE	0x80

#define FT1500A_GPIO_OUT(port)	((port) * 0xc + 0x0)
#define FT1500A_GPIO_IOC(port)	((port) * 0xc + 0x4)
#define FT1500A_GPIO_SHC(port)	((port) * 0xc + 0x8)

#define FT1500A_PIN_POWER_OFF	13
#define FT1500A_PIN_RESET	14

static void __iomem *ft1500a_gpio;

static void ft1500a_gpio_write(int pin, bool value)
{
	u32 port = pin / 8, mask = BIT(pin % 8);
	u32 val = readl(ft1500a_gpio + FT1500A_GPIO_OUT(port));

	if (value)
		val |= mask;
	else
		val &= ~mask;

	writel(val, ft1500a_gpio + FT1500A_GPIO_OUT(port));
}

static void ft1500a_gpio_drive(int pin)
{
	u32 port = pin / 8, mask = BIT(pin % 8);
	u32 val;

	/* software mode first, so the pad never follows a stale output bit */
	val = readl(ft1500a_gpio + FT1500A_GPIO_SHC(port));
	writel(val & ~mask, ft1500a_gpio + FT1500A_GPIO_SHC(port));

	val = readl(ft1500a_gpio + FT1500A_GPIO_IOC(port));
	writel(val | mask, ft1500a_gpio + FT1500A_GPIO_IOC(port));
}

static void ft1500a_shutdown(int pin)
{
	if (!ft1500a_gpio)
		return;

	ft1500a_gpio_write(FT1500A_PIN_POWER_OFF, true);
	ft1500a_gpio_write(FT1500A_PIN_RESET, true);
	ft1500a_gpio_drive(FT1500A_PIN_POWER_OFF);
	ft1500a_gpio_drive(FT1500A_PIN_RESET);
	mdelay(10);
	ft1500a_gpio_write(pin, false);

	for (;;)
		cpu_relax();
}

static void ft1500a_power_off(void)
{
	pr_info("FT-1500A: powering off\n");
	ft1500a_shutdown(FT1500A_PIN_POWER_OFF);
}

static int ft1500a_restart(struct notifier_block *this, unsigned long mode,
			   void *cmd)
{
	pr_info("FT-1500A: restarting\n");
	ft1500a_shutdown(FT1500A_PIN_RESET);

	return NOTIFY_DONE;
}

static struct notifier_block ft1500a_restart_nb = {
	.notifier_call = ft1500a_restart,
	.priority = 128,
};

static int __init ft1500a_power_init(void)
{
	u32 port = FT1500A_PIN_POWER_OFF / 8;
	u32 mask = BIT(FT1500A_PIN_POWER_OFF % 8) | BIT(FT1500A_PIN_RESET % 8);

	if (!of_machine_is_compatible("phytium,ft-1500a"))
		return 0;

	ft1500a_gpio = ioremap(FT1500A_GPIO_BASE, FT1500A_GPIO_SIZE);
	if (!ft1500a_gpio) {
		pr_err("FT-1500A: cannot map the GPIO block, no power off\n");
		return -ENOMEM;
	}

	/* both pins idle as hardware-driven inputs */
	writel(readl(ft1500a_gpio + FT1500A_GPIO_IOC(port)) & ~mask,
	       ft1500a_gpio + FT1500A_GPIO_IOC(port));
	writel(readl(ft1500a_gpio + FT1500A_GPIO_SHC(port)) | mask,
	       ft1500a_gpio + FT1500A_GPIO_SHC(port));

	pm_power_off = ft1500a_power_off;
	if (register_restart_handler(&ft1500a_restart_nb))
		pr_warn("FT-1500A: cannot register the restart handler\n");

	return 0;
}
arch_initcall(ft1500a_power_init);
