// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fujitsu FMR platform support.
 *
 * Bring-up only.  At this stage the FMR port provides the compile-time
 * platform selection and the real-mode boot path (arch/x86/boot/fmr.c);
 * no device driver is attached yet, so nothing is registered here.
 *
 * The I/O map the boot code sets up, as implemented by the cscp-linux
 * fmr70 machine (src/vm/fmr50/fmr50.cpp):
 *
 *	0x00/0x02, 0x10/0x12	two 8259s (vector base 0x20/0x28, slave on IR7)
 *	0x20			address mask, reset, power, text-plane window
 *	0x26/0x27		free-running counter
 *	0x30			machine and CPU id
 *	0x40/0x42/0x44/0x46	8253 #0 (ch0, ch1, ch2, control)
 *	0x50/0x52/0x54/0x56	8253 #1 (ch1 clocks the 8251 baud rate)
 *	0x60			timer interrupt gate
 *	0x70/0x80		RTC data and command
 *	0xa0-0xaf		uPD71071 DMA, four channels, 24-bit addresses
 *	0x200-0x206		MB8877 floppy controller
 *	0x208/0x20c		floppy drive control and select
 *	0x400-0x40e		video control and palette
 *	0x500/0x502		HD46505 CRT controller
 *	0x520-0x523		HD63484 ACRTC (FMR-60/70/80)
 *	0x600-0x604		keyboard
 *	0xa00/0xa02		8251 serial
 *	0xc30/0xc32		SCSI host adapter
 *	0x3000-0x3fff		battery-backed RAM window
 *	0xfd98-0xfd9f		digital palette
 *	0xfda0			video status
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>

#include <asm/fmr.h>
#include <asm/x86_init.h>

/*
 * Runs from x86_early_init_platform_quirks(), before anything looks at the
 * legacy PC devices and before timekeeping reads the persistent clock.
 */
void __init fmr_init_platform(void)
{
	/*
	 * There is no MC146818.  Port 0x70 is the MSM58321 data bus and 0x71
	 * is not decoded at all, so the generic CMOS code and rtc-cmos must
	 * both stay away; add_rtc_cmos() returns early on legacy.rtc == 0.
	 */
	x86_platform.legacy.rtc = 0;

	/*
	 * The keyboard is the FMR's own controller at 0x600, and 0x60 is
	 * the interval timer interrupt gate, not an 8042 status port.
	 */
	x86_platform.legacy.i8042 = X86_LEGACY_I8042_PLATFORM_ABSENT;

	x86_platform.get_wallclock = fmr_get_wallclock;
	x86_platform.set_wallclock = fmr_set_wallclock;
}

#if IS_ENABLED(CONFIG_RTC_DRV_FMR)
static struct platform_device fmr_rtc_device = {
	.name	= "rtc-fmr",
	.id	= -1,
};

static int __init fmr_rtc_device_init(void)
{
	return platform_device_register(&fmr_rtc_device);
}
device_initcall(fmr_rtc_device_init);
#endif

static int __init fmr_init(void)
{
	pr_info("Fujitsu FMR platform (clock, DMA, SCSI)\n");
	fmr_dma_init();

	return 0;
}
postcore_initcall(fmr_init);
