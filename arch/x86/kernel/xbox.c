// SPDX-License-Identifier: GPL-2.0
/*
 * Original Microsoft Xbox (2001) platform support.
 *
 * The Xbox is a PC-derived machine, but it has no PC/AT firmware:
 * no BIOS, no i8042, no VGA text mode and no ISA bus.  The north bridge
 * is an NV2A (PCI 10de:02a0) and the south bridge is an MCPX
 * (10de:02a5).  The SMC hangs off the MCPX SMBus controller at a fixed
 * I/O port and is used for power, reset and the DVD tray.
 *
 * This file is a compile-time platform, like PC-9800 and FM-TOWNS: an
 * X86_XBOX kernel is not expected to run on a PC/AT machine.
 *
 * Based on the xbox-linux 2.6.16 patch's arch/i386/mach-xbox/setup.c
 * and reboot.c:
 *   Copyright (C) 2003 Olivier Fauchon <olivier.fauchon@free.fr>
 *   Copyright (C) 2003 Anders Gustafsson <andersg@0x63.nu>
 *
 * The SMC transaction and machine-detection sequences also follow
 * haxar's xbox-linux 5.8 forward port.
 */
#include <linux/delay.h>
#include <linux/export.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/sizes.h>
#include <linux/types.h>
#include <linux/xbox.h>

#include <asm/e820/api.h>
#include <asm/e820/types.h>
#include <asm/processor.h>
#include <asm/reboot.h>
#include <asm/x86_init.h>
#include <asm/xbox.h>

/* PCI 0:0.0 host bridge: NVIDIA MCPX. */
#define XBOX_HOST_BRIDGE_ID	0x02a510de
#define XBOX_PCI_CONFIG_ADDR	0xcf8
#define XBOX_PCI_CONFIG_DATA	0xcfc

#define XBOX_SMC_RETRIES	4
#define XBOX_SMC_POLL_US	100
#define XBOX_SMC_TIMEOUT_US	100000

u64 xbox_ram_size;
EXPORT_SYMBOL_GPL(xbox_ram_size);

u64 xbox_fb_start;
EXPORT_SYMBOL_GPL(xbox_fb_start);

/*
 * Set by the sr driver when CDROM_LOCKDOOR is used.  The eject-button
 * handler (if enabled) consults this before forwarding the SMC eject
 * request, so a software door lock really blocks the physical button.
 */
bool xbox_simulate_drive_locked;
EXPORT_SYMBOL_GPL(xbox_simulate_drive_locked);

static int xbox_detected = -1;

/*
 * The MCPX hides several non-existent PCI functions.  Probe the host
 * bridge with bare I/O, not with read_pci_config(): the early PCI
 * blacklist calls machine_is_xbox(), and read_pci_config() would call
 * back into it.
 */
void xbox_detect(void)
{
	if (xbox_detected >= 0)
		return;

	outl(0x80000000, XBOX_PCI_CONFIG_ADDR);
	xbox_detected = (inl(XBOX_PCI_CONFIG_DATA) == XBOX_HOST_BRIDGE_ID);

	if (xbox_detected)
		pr_info("Xbox: original Microsoft Xbox detected\n");
}

int machine_is_xbox(void)
{
	xbox_detect();
	return xbox_detected == 1;
}
EXPORT_SYMBOL_GPL(machine_is_xbox);

/*
 * One SMC transaction.  The controller is polled rather than interrupt
 * driven because this is also used from the reboot paths.  The status
 * bits and the 0x0a global-enable value come from the original
 * xbox-linux SMC driver.
 */
static int xbox_smc_transfer(u8 address, u8 command, u8 data,
			     bool read, u8 *value)
{
	int retry;

	for (retry = 0; retry < XBOX_SMC_RETRIES; retry++) {
		u8 status = 0;
		int i;

		outb(address, XBOX_SMB_HOST_ADDRESS);
		outb(command, XBOX_SMB_HOST_COMMAND);
		if (!read)
			outb(data, XBOX_SMB_HOST_DATA);

		/* Clear the previous completion/error bits. */
		outw(0xffff, XBOX_SMB_HOST_STATUS);
		/* Host start; the SMC does the rest. */
		outb(0x0a, XBOX_SMB_GLOBAL_ENABLE);

		for (i = 0; i < XBOX_SMC_TIMEOUT_US / XBOX_SMC_POLL_US; i++) {
			status = inb(XBOX_SMB_HOST_STATUS);
			if (status & (XBOX_SMB_STATUS_DONE | XBOX_SMB_STATUS_ERROR))
				break;
			udelay(XBOX_SMC_POLL_US);
		}

		if ((status & XBOX_SMB_STATUS_DONE) &&
		    !(status & XBOX_SMB_STATUS_ERROR)) {
			if (read)
				*value = inb(XBOX_SMB_HOST_DATA);
			return 0;
		}
	}

	return -EIO;
}

void xbox_smc_write(u8 command, u8 data)
{
	if (xbox_smc_transfer(XBOX_SMC_ADDRESS << 1, command, data, false,
			      NULL))
		pr_warn("Xbox: SMC write 0x%02x/0x%02x failed\n",
			command, data);
}
EXPORT_SYMBOL_GPL(xbox_smc_write);

int xbox_smc_read(u8 command)
{
	u8 value = 0xff;

	if (xbox_smc_transfer((XBOX_SMC_ADDRESS << 1) | 1, command, 0, true,
			      &value))
		return -1;

	return value;
}
EXPORT_SYMBOL_GPL(xbox_smc_read);

/*
 * The framebuffer lives at the top of system RAM, not in a PCI BAR.
 * Four megabytes are carved out of the E820 RAM map before memblock
 * grows, so ioremap_wc() and request_mem_region() see a hole rather
 * than a busy "System RAM" resource.
 */
static char *__init xbox_memory_setup(void)
{
	char *who = e820__memory_setup_default();
	u64 top = 0;
	u64 removed;
	int i;

	for (i = 0; i < e820_table->nr_entries; i++) {
		struct e820_entry *entry = &e820_table->entries[i];

		if (entry->type == E820_TYPE_RAM &&
		    entry->addr + entry->size > top)
			top = entry->addr + entry->size;
	}

	/*
	 * Retail Xbox consoles have either 64 MiB or 128 MiB.  The
	 * bootloader's E820 map is the only reliable source here; the
	 * old xboxfb used num_physpages, which no longer exists.
	 */
	if (top > SZ_64M)
		xbox_ram_size = SZ_128M;
	else
		xbox_ram_size = SZ_64M;

	xbox_fb_start = xbox_ram_size - XBOX_FB_SIZE;

	removed = e820__range_remove(xbox_fb_start, XBOX_FB_SIZE,
				     E820_TYPE_RAM, true);
	e820__update_table_print();

	pr_info("Xbox: %llu MiB RAM, %u MiB framebuffer at 0x%08llx\n",
		(unsigned long long)xbox_ram_size >> 20,
		(unsigned int)(XBOX_FB_SIZE >> 20),
		(unsigned long long)xbox_fb_start);
	if (removed != XBOX_FB_SIZE)
		pr_warn("Xbox: framebuffer carve-out removed %llu bytes, expected %llu\n",
			removed, (u64)XBOX_FB_SIZE);

	return who;
}

void __init xbox_init_platform(void)
{
	xbox_detect();
	if (!machine_is_xbox())
		return;

	/*
	 * There is no 8042, no PNP BIOS and no EBDA.  The RTC is left at
	 * the generic default for now: the MCPX exposes a CMOS-compatible
	 * clock, and the SMC RTC protocol is a separate follow-up.
	 */
	x86_platform.legacy.i8042 = X86_LEGACY_I8042_PLATFORM_ABSENT;
	x86_platform.legacy.devices.pnpbios = 0;
	x86_platform.legacy.warm_reset = 0;
	x86_platform.legacy.reserve_bios_regions = 0;

	x86_init.resources.memory_setup = xbox_memory_setup;
}

static void xbox_restart(char *cmd)
{
	(void)cmd;
	xbox_powercycle();
	mdelay(200);
	stop_this_cpu(NULL);
}

static void xbox_emergency_restart(void)
{
	xbox_powercycle();
	mdelay(200);
	stop_this_cpu(NULL);
}

static void xbox_halt(void)
{
	xbox_poweroff();
	mdelay(200);
	stop_this_cpu(NULL);
}

static void xbox_power_off(void)
{
	xbox_poweroff();
	mdelay(200);
	stop_this_cpu(NULL);
}

static int __init xbox_reboot_init(void)
{
	if (!machine_is_xbox())
		return 0;

	machine_ops.restart = xbox_restart;
	machine_ops.halt = xbox_halt;
	machine_ops.power_off = xbox_power_off;
	machine_ops.emergency_restart = xbox_emergency_restart;

	pr_info("Xbox: SMC power/reset hooks installed\n");
	return 0;
}
arch_initcall(xbox_reboot_init);
