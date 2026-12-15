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

static int __init fmr_init(void)
{
	pr_info("Fujitsu FMR platform (bring-up, no devices)\n");

	return 0;
}
postcore_initcall(fmr_init);
