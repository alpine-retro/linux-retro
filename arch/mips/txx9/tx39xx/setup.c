// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * setup.c, Board setup for the TX39xx Windows CE handhelds.
 *
 * These machines share the restored TX39xx platform (SIU/UART, ICU,
 * BCU, CMU, GIU) and the generic txx9 board-vector dispatch.  Each
 * board supplies its I/O window base and registers the serial,
 * framebuffer and keyboard platform devices.
 *
 * Hardware references: NetBSD hpcmips conf/TX3912 and conf/TX3922,
 * and the supported-machines table.  I/O bases, RAM sizes and LCD
 * geometries are best-effort and need real hardware confirmation.
 */
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/platform_device.h>

#include <linux/platform_data/tx3912fb.h>

#include <asm/io.h>
#include <asm/txx9/generic.h>
#include <asm/txx9/tx3927.h>

/*
 * The TX3912 internal function registers (video at +0x28, UARTA at
 * +0xb0) live in one MMIO window.  Resources below start at the window
 * base and the drivers apply the register offsets; starting a resource
 * at a register and then adding the offset again would access the
 * wrong address.
 */
#define HPC_REG_BASE	0x0f000000
#define HPC_REG_SIZE	0x00000100

#if defined(CONFIG_TX39XX_CSERIES)
#define HPC_IO_BASE	0x14000000
#define HPC_SYSTEM	"Compaq C-Series 2010c"
#define HPC_FB_XRES	640
#define HPC_FB_YRES	480
#define HPC_FB_BPP	8
#define HPC_CPU_CLK	75000000
#elif defined(CONFIG_TX39XX_C810)
#define HPC_IO_BASE	0x14000000
#define HPC_SYSTEM	"Compaq C-Series 810"
#define HPC_FB_XRES	640
#define HPC_FB_YRES	480
#define HPC_FB_BPP	1
#define HPC_CPU_CLK	75000000
#elif defined(CONFIG_TX39XX_MOBILON)
#define HPC_IO_BASE	0x14000000
#define HPC_SYSTEM	"Sharp Mobilon HC-4100/4500"
#define HPC_FB_XRES	640
#define HPC_FB_YRES	240
#define HPC_FB_BPP	1
#define HPC_CPU_CLK	74000000
#elif defined(CONFIG_TX39XX_TELIOS)
#define HPC_IO_BASE	0x15000000
#define HPC_SYSTEM	"Sharp Telios HC-AJ1/AJ2"
#define HPC_FB_XRES	800
#define HPC_FB_YRES	600
/* NetBSD lists 64K colours, but the TX3912 LCD controller only does
 * 1/2/4/8bpp; use 8bpp as a best-effort value for this Tier-2 board. */
#define HPC_FB_BPP	8
#define HPC_CPU_CLK	129000000
#elif defined(CONFIG_TX39XX_PENCENTRA)
#define HPC_IO_BASE	0x15000000
#define HPC_SYSTEM	"Fujitsu PenCentra 200"
#define HPC_FB_XRES	640
#define HPC_FB_YRES	480
#define HPC_FB_BPP	8
#define HPC_CPU_CLK	129000000
#else
#define HPC_IO_BASE	0x14000000
#define HPC_SYSTEM	"TX39xx handheld"
#define HPC_FB_XRES	640
#define HPC_FB_YRES	480
#define HPC_FB_BPP	8
#define HPC_CPU_CLK	75000000
#endif

#define HPC_IO_SIZE	0x04000000
#define HPC_FB_BASE	0x08000000
#define HPC_FB_SIZE	(HPC_FB_XRES * HPC_FB_YRES * HPC_FB_BPP / 8)

static void __init tx39xx_hpc_prom_init(void)
{
	/* prom_init_cmdline()/select_board() already run in generic setup. */
}

static void __init tx39xx_hpc_mem_setup(void)
{
	set_io_port_base(KSEG1ADDR(HPC_IO_BASE));
	ioport_resource.start = 0;
	ioport_resource.end = HPC_IO_SIZE - 1;

	/* Per-model clocks from the NetBSD hpcmips supported-machines table. */
	txx9_cpu_clock = HPC_CPU_CLK;
}

static void __init tx39xx_hpc_irq_setup(void)
{
	/* Console and keyboard are polled; secondary IRQ controller deferred. */
}

static void __init tx39xx_hpc_time_init(void)
{
	/* Reuse the TX3927 timer block as a best-effort clocksource. */
	tx3927_time_init(0, 1);
}

static void __init tx39xx_hpc_device_init(void)
{
	static struct resource serial_res[] = {
		{ .start = HPC_REG_BASE, .end = HPC_REG_BASE + HPC_REG_SIZE - 1,
		  .flags = IORESOURCE_MEM },
	};
	static struct resource fb_res[] = {
		{ .start = HPC_REG_BASE, .end = HPC_REG_BASE + HPC_REG_SIZE - 1,
		  .flags = IORESOURCE_MEM },
		{ .start = HPC_FB_BASE, .end = HPC_FB_BASE + HPC_FB_SIZE - 1,
		  .flags = IORESOURCE_MEM },
	};
	static struct tx3912fb_pdata fb_pdata = {
		.xres = HPC_FB_XRES,
		.yres = HPC_FB_YRES,
		.bpp = HPC_FB_BPP,
		.smem_start = HPC_FB_BASE,
		.smem_len = HPC_FB_SIZE,
	};
	struct platform_device *pdev;

	platform_device_register_simple("tx3912-serial", -1,
					serial_res, ARRAY_SIZE(serial_res));
#ifdef CONFIG_FB_TX3912
	pdev = platform_device_alloc("tx3912fb", -1);
	if (pdev) {
		platform_device_add_resources(pdev, fb_res, ARRAY_SIZE(fb_res));
		platform_device_add_data(pdev, &fb_pdata, sizeof(fb_pdata));
		platform_device_add(pdev);
	}
#endif
#ifdef CONFIG_KEYBOARD_TX3912
	static struct resource kbd_res[] = {
		{ .start = 0x0f0000e4, .end = 0x0f0000e4 + 0x04,
		  .flags = IORESOURCE_MEM },
	};
	platform_device_register_simple("tx3912kbd", -1,
					kbd_res, ARRAY_SIZE(kbd_res));
#endif
}

#define TX39XX_BOARD_VEC(name, description)			\
struct txx9_board_vec name __initdata = {			\
	.system = description,					\
	.prom_init = tx39xx_hpc_prom_init,			\
	.mem_setup = tx39xx_hpc_mem_setup,			\
	.irq_setup = tx39xx_hpc_irq_setup,			\
	.time_init = tx39xx_hpc_time_init,			\
	.device_init = tx39xx_hpc_device_init,			\
}

#ifdef CONFIG_TX39XX_CSERIES
TX39XX_BOARD_VEC(tx39xx_cseries_vec, HPC_SYSTEM);
#endif
#ifdef CONFIG_TX39XX_C810
TX39XX_BOARD_VEC(tx39xx_c810_vec, HPC_SYSTEM);
#endif
#ifdef CONFIG_TX39XX_MOBILON
TX39XX_BOARD_VEC(tx39xx_mobilon_vec, HPC_SYSTEM);
#endif
#ifdef CONFIG_TX39XX_TELIOS
TX39XX_BOARD_VEC(tx39xx_telios_vec, HPC_SYSTEM);
#endif
#ifdef CONFIG_TX39XX_PENCENTRA
TX39XX_BOARD_VEC(tx39xx_pencentra_vec, HPC_SYSTEM);
#endif
