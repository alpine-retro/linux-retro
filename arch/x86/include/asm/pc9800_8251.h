/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_PC9800_8251_H
#define _ASM_X86_PC9800_8251_H

/*
 * Raw PC-9800 uPD8251 interface.
 *
 * This is deliberately dependency-free apart from <asm/io.h> so that the
 * same register-level code can be used by the early console, before
 * udelay(), the timer interrupt, the serial core and the tty layer exist.
 * All waits below have a finite budget and use the machine's I/O wait
 * port instead of a calibrated delay.
 */

#include <linux/types.h>
#include <asm/io.h>

#define PC9800_8251_DATA		0x0030
#define PC9800_8251_STATUS_COMMAND	0x0032
#define PC9800_8251_MODEM_STATUS	0x0033
#define PC9800_8251_INTERRUPT_ENABLE2	0x0034
#define PC9800_8251_INTERRUPT_ENABLE1	0x0035
#define PC9800_8251_INTERRUPT_CONTROL	0x0037
#define PC9800_8251_PIT_CHANNEL2	0x0075
#define PC9800_8251_PIT_MODE		0x0077
#define PC9800_8251_IO_WAIT		0x005f

#define PC9800_8251_COMMAND_RESET	0x40
#define PC9800_8251_COMMAND_RTS		0x20
#define PC9800_8251_COMMAND_CLEAR_ERROR	0x10
#define PC9800_8251_COMMAND_BREAK	0x08
#define PC9800_8251_COMMAND_RX_ENABLE	0x04
#define PC9800_8251_COMMAND_DTR		0x02
#define PC9800_8251_COMMAND_TX_ENABLE	0x01

#define PC9800_8251_STATUS_TX_READY	0x01
#define PC9800_8251_STATUS_RX_READY	0x02
#define PC9800_8251_STATUS_TX_EMPTY	0x04

/* The 8251 needs a recovery time between command bytes. */
static inline void pc9800_8251_io_delay(void)
{
	outb(0, PC9800_8251_IO_WAIT);
}

static inline void pc9800_8251_write_command(u8 command)
{
	int i;

	outb(command, PC9800_8251_STATUS_COMMAND);
	for (i = 0; i < 4; i++)
		pc9800_8251_io_delay();
}

static inline void pc9800_8251_write_mode(u8 mode)
{
	pc9800_8251_write_command(mode);
}

/* Three dummy writes followed by the internal-reset command. */
static inline void pc9800_8251_reset(void)
{
	pc9800_8251_write_command(0);
	pc9800_8251_write_command(0);
	pc9800_8251_write_command(0);
	pc9800_8251_write_command(PC9800_8251_COMMAND_RESET);
}

static inline u8 pc9800_8251_read_status(void)
{
	return inb(PC9800_8251_STATUS_COMMAND);
}

/*
 * Initialise the 8251 for 8N1 at @baud and program PIT channel 2 as its
 * baud-rate generator.  PIT channel 0 is left alone: it is the counter
 * used by the PC-98 TSC calibration code.
 *
 * This must be called once, when the early console takes over.  It must
 * not be called from the putc path.
 */
static inline void pc9800_8251_init_raw(unsigned long pit_hz,
					unsigned int baud)
{
	unsigned int divisor;

	if (!baud)
		baud = 9600;
	if (!pit_hz)
		pit_hz = 2457600;

	divisor = pit_hz / (baud * 16);
	if (!divisor)
		divisor = 1;

	/* Disable the 8251 interrupt sources while reprogramming it. */
	outb(0x80, PC9800_8251_INTERRUPT_ENABLE2);
	outb(0x00, PC9800_8251_INTERRUPT_ENABLE2);
	outb(0x00, PC9800_8251_INTERRUPT_CONTROL);
	outb(0x02, PC9800_8251_INTERRUPT_CONTROL);
	outb(0x04, PC9800_8251_INTERRUPT_CONTROL);

	/* Reset the mode/command state machine. */
	pc9800_8251_reset();

	/* Asynchronous, ×16 clock, 8 data bits, no parity, 1 stop bit. */
	pc9800_8251_write_mode(0x4e);

	/* PIT channel 2, mode 3 (square wave), binary count. */
	outb(0xb6, PC9800_8251_PIT_MODE);
	outb(divisor & 0xff, PC9800_8251_PIT_CHANNEL2);
	outb((divisor >> 8) & 0xff, PC9800_8251_PIT_CHANNEL2);

	/* RTS, DTR, error reset, receiver and transmitter enable. */
	pc9800_8251_write_command(0x37);
}

/*
 * Poll the transmitter with a bounded budget.  Returns false if the
 * hardware never became ready; the caller must not retry forever.
 */
static inline bool pc9800_8251_putc_raw(u8 character)
{
	unsigned int budget = 65536;

	do {
		if (pc9800_8251_read_status() & PC9800_8251_STATUS_TX_READY) {
			outb(character, PC9800_8251_DATA);
			return true;
		}
		pc9800_8251_io_delay();
	} while (--budget);

	return false;
}

/*
 * Non-blocking receive: return the byte if the receiver has one, or -1.
 * The early console exposes this as its console .read callback so that
 * kgdboc_earlycon can talk to the debugger before the tty layer exists.
 */
static inline int pc9800_8251_getc_raw(void)
{
	if (!(pc9800_8251_read_status() & PC9800_8251_STATUS_RX_READY))
		return -1;
	return inb(PC9800_8251_DATA);
}

/* Wait for the transmitter to drain, with the same bounded-budget rule. */
static inline bool pc9800_8251_flush_raw(void)
{
	unsigned int budget = 65536;

	do {
		if (pc9800_8251_read_status() & PC9800_8251_STATUS_TX_EMPTY)
			return true;
		pc9800_8251_io_delay();
	} while (--budget);

	return false;
}

#endif /* _ASM_X86_PC9800_8251_H */
