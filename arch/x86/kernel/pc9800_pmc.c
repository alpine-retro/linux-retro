// SPDX-License-Identifier: GPL-2.0
/*
 * NEC PC-98Note power management controller.
 *
 * Many Note models switch the machine off through a small controller at
 * I/O ports 0x8f0-0x8f3: an index port and a data port, both 16 bits.
 * The controller is detected by writing an index register and checking
 * that the value reads back, so machines without it are left alone.
 *
 * The register values follow FreeBSD's pc98 pmc driver; this
 * implementation is local.
 */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/pm.h>
#include <linux/reboot.h>

#define PM9800_PMC_BASE		0x8f0
#define PM9800_PMC_INDEX	(PM9800_PMC_BASE + 0)
#define PM9800_PMC_DATA		(PM9800_PMC_BASE + 2)
#define PM9800_PMC_SIZE		4

#define PM9800_PMC_PROBE_INDEX	0x0052
#define PM9800_PMC_POWER_INDEX	0x0044
#define PM9800_PMC_POWER_DATA	(1 << 10)
#define PM9800_NS_POWER_INDEX	0xf00a
#define PM9800_NS_POWER_DATA	(1 << 9)

#define PM9800_FDD_LED_PORT	0x5e8e
#define PM9800_FDD_LED_MASK	0x11

/*
 * The probe register accepts the low six bits, so clearing and setting
 * them must read back unchanged for the controller to be there.
 */
static bool __init pm9800_pmc_present(void)
{
	u16 save, tmp;

	outw(PM9800_PMC_PROBE_INDEX, PM9800_PMC_INDEX);
	save = inw(PM9800_PMC_DATA);

	tmp = save & ~0x3f;
	outw(tmp, PM9800_PMC_DATA);
	if (inw(PM9800_PMC_DATA) != tmp)
		goto restore;

	tmp |= 0x3e;
	outw(tmp, PM9800_PMC_DATA);
	if (inw(PM9800_PMC_DATA) != tmp)
		goto restore;

	outw(save, PM9800_PMC_DATA);
	return true;

restore:
	outw(save, PM9800_PMC_DATA);
	return false;
}

static void pm9800_pmc_power_off(void)
{
	/* Leave the floppy LED off rather than lit through the power cut. */
	outb(inb(PM9800_FDD_LED_PORT) & ~PM9800_FDD_LED_MASK,
	     PM9800_FDD_LED_PORT);

	outw(PM9800_PMC_POWER_INDEX, PM9800_PMC_INDEX);
	outw(PM9800_PMC_POWER_DATA, PM9800_PMC_DATA);

	/* The 9801NS/T uses a different register. */
	outw(PM9800_NS_POWER_INDEX, PM9800_PMC_INDEX);
	outw(PM9800_NS_POWER_DATA, PM9800_PMC_DATA);
}

static int __init pm9800_pmc_init(void)
{
	int ret;

	if (!request_region(PM9800_PMC_BASE, PM9800_PMC_SIZE, "pc9800-pmc"))
		return -EBUSY;

	if (!pm9800_pmc_present()) {
		ret = -ENODEV;
		goto release;
	}

	ret = register_platform_power_off(pm9800_pmc_power_off);
	if (ret)
		goto release;

	pr_info("pc9800-pmc: power management controller detected\n");
	return 0;

release:
	release_region(PM9800_PMC_BASE, PM9800_PMC_SIZE);
	return ret;
}
device_initcall(pm9800_pmc_init);
