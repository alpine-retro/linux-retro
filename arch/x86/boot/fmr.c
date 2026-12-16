// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fujitsu FMR: real-mode boot-time hardware setup.
 *
 * This is the FMR counterpart of arch/x86/boot/pm.c:towns_prepare_reset().
 * It is deliberately *not* shared with the FM-TOWNS code: the two machines
 * agree on the interrupt controllers, the timer gate and the address mask
 * register, but they disagree on how the upper memory window is mapped,
 * and the FM-TOWNS routine also writes the coprocessor ports and the
 * 0x480 window register, neither of which the FMR has.
 *
 * The register numbers below come from the cscp-linux fmr70 machine
 * (src/vm/fmr50/fmr50.cpp and src/vm/fmr50/memory.cpp).  They have not
 * been checked against FMR hardware documentation, which is not available
 * here; the places where that matters are marked "unconfirmed".
 */

#include "boot.h"

/*
 * Port 0x20: address mask, reset, power and the text-plane window.
 *
 *	bit 0	reset the CPU
 *	bit 5	map main RAM over 0x0f8000-0x0fffff instead of the
 *		character planes and the IPL ROM
 *	bit 6	power off
 *	bits 4-5 0 = 20-bit, 2 = 24-bit, 3 = 32-bit address mask
 *
 * Writing 0x30 selects the 32-bit address mask and maps RAM over the
 * upper window.  Both are needed: the real-mode setup is entered below
 * 1 MiB but the compressed kernel is loaded at 0x100000, and the CPU
 * starts with a 20-bit mask.
 *
 * Unconfirmed: whether real FMR hardware uses the same bit assignment for
 * the mask.  The FM-TOWNS port reaches the same state with a write to
 * 0x480, which this machine does not decode.
 */
#define FMR_PORT_CTRL		0x20
#define FMR_CTRL_ADDR32_RAM	0x30

/* The timer interrupt gate: bit 7 clears the latch, bits 0-2 enable. */
#define FMR_PORT_TIMER		0x60
#define FMR_TIMER_OFF		0x80

/* Two 8259s: master at 0x00/0x02, slave at 0x10/0x12, cascade on IR7. */
#define FMR_PIC0_CMD		0x00
#define FMR_PIC0_DATA		0x02
#define FMR_PIC1_CMD		0x10
#define FMR_PIC1_DATA		0x12

static void outb_wait(u8 value, u16 port)
{
	outb(value, port);
	io_delay();
}

static void fmr_init_pic(void)
{
	/* ICW1: edge triggered, ICW4 needed, not a single controller. */
	outb_wait(0x19, FMR_PIC0_CMD);
	outb_wait(0x19, FMR_PIC1_CMD);

	/* ICW2: vector base.  This must match ISA_IRQ_VECTOR(). */
	outb_wait(0x20, FMR_PIC0_DATA);
	outb_wait(0x28, FMR_PIC1_DATA);

	/* ICW3: slave on master IR7, slave identity 7. */
	outb_wait(0x80, FMR_PIC0_DATA);
	outb_wait(0x07, FMR_PIC1_DATA);

	/*
	 * ICW4: 8086 mode, normal EOI, not buffered.  This used to write
	 * 0x0d/0x09, which also sets special fully nested mode and buffered
	 * mode - neither is something this port can verify without a real
	 * IPL ROM, and the emulated 8259 ignores both bits.
	 */
	outb_wait(0x01, FMR_PIC0_DATA);
	outb_wait(0x01, FMR_PIC1_DATA);

	/* OCW1: mask everything but the cascade line. */
	outb_wait(0xff, FMR_PIC1_DATA);
	outb_wait(0x7f, FMR_PIC0_DATA);
}

/*
 * Called from main() before the console is set up.  main() has already
 * run init_default_io_ops(), so outb() and inb() dispatch through pio_ops.
 */
void fmr_prepare_boot(void)
{
	/*
	 * Open the address mask first: every later access above 1 MiB, and
	 * the stack and heap once they move, depends on it.
	 */
	outb_wait(FMR_CTRL_ADDR32_RAM, FMR_PORT_CTRL);

	/*
	 * Program the interrupt controllers ourselves.  The on-board
	 * firmware leaves them with vector base 0x40/0x48, and the generic
	 * PC/AT code in pm.c would write the master's IMR at 0x21 and the
	 * slave's at 0xa1 - both of which are other devices here (0x21 is a
	 * read-only CPU register and 0xa1 is the DMA channel select).
	 */
	fmr_init_pic();

	/* Keep the interval timer from raising IRQ0 until a driver asks. */
	outb_wait(FMR_TIMER_OFF, FMR_PORT_TIMER);
}
