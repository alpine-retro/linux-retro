// SPDX-License-Identifier: GPL-2.0
/*
 * Canopus CanBe power-off support.
 *
 * The CanBe sound card carries a small power management block that can
 * cut power to the machine.  The card is accessed through an index/data
 * port pair, and the shutdown command has to be clocked out slowly
 * enough for the controller to keep up.
 *
 * The register layout follows the CanBe I/O bus described by FreeBSD's
 * canbus/canbepm drivers; this implementation is local.
 */
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/pm.h>
#include <linux/reboot.h>

#define CANBE_INDEX_PORT	0xf4a
#define CANBE_DATA_PORT		0xf4b
#define CANBE_IO_DELAY_US	5000

#define CANBE_REG_SOUND_INTR	0x01
#define CANBE_REG_POWER		0x13

static u8 canbe_read(u8 reg)
{
	outb(reg, CANBE_INDEX_PORT);
	return inb(CANBE_DATA_PORT);
}

static void canbe_power_off(void)
{
	static const u8 sequence[] = {
		0x80, 0x06, 0x00, 0x00,
		0x80, 0x07, 0x00, 0x01,
		0x80, 0x01, 0x00, 0x00,
	};
	unsigned int i;

	outb(CANBE_REG_POWER, CANBE_INDEX_PORT);
	for (i = 0; i < ARRAY_SIZE(sequence); i++) {
		outb(sequence[i], CANBE_DATA_PORT);
		udelay(CANBE_IO_DELAY_US);
	}
}

/*
 * The sound interrupt register holds the configured interrupt line, so
 * only the values the card supports identify it.
 */
static bool __init canbe_present(u8 intr)
{
	switch (intr) {
	case 0x00:
	case 0x02:
	case 0x03:
	case 0x08:
		return true;
	default:
		return false;
	}
}

static int __init pc9800_canbe_init(void)
{
	int ret;

	if (!request_region(CANBE_INDEX_PORT, 2, "pc9800-canbe"))
		return -EBUSY;

	if (!canbe_present(canbe_read(CANBE_REG_SOUND_INTR))) {
		ret = -ENODEV;
		goto release;
	}

	ret = register_platform_power_off(canbe_power_off);
	if (ret)
		goto release;

	pr_info("pc9800-canbe: power-off handler installed\n");
	return 0;

release:
	release_region(CANBE_INDEX_PORT, 2);
	return ret;
}
device_initcall(pc9800_canbe_init);
