// SPDX-License-Identifier: GPL-2.0
/*
 * Serial port routines for use during early boot reporting. This code is
 * included from both the compressed kernel and the regular kernel.
 */
#include "boot.h"

#ifdef CONFIG_X86_TOWNS
#define DEFAULT_SERIAL_PORT 0xa00 /* ttyS0 */

#define XMTRDY          0x01

#define STOP1		0x40	/* 1 stop bit */
#define NOPAR		0x00	/* no parity */
#define WLEN8		0x0c	/* 8 bits */
#define DIV16		0x02	/* divide clock by 16 */

#define IRST		0x40	/*  Internal Reset */

#define MOD		2	/*  Mode register */
#define CMD		2	/*  Command register */

#define TXR             0       /*  Transmit register (WRITE) */
#define RXR             0       /*  Receive register  (READ)  */
#define IER             8       /*  Interrupt Enable          */
#define IIR             6       /*  Interrupt ID              */
#define FCR             2       /*  FIFO control              */
#define LCR             2       /*  Line control              */
#define MCR             3       /*  Modem control             */
#define LSR             2       /*  Line Status               */
#define MSR             4       /*  Modem Status              */

#define UART_MCR_RTS	0x20	/* RTS complement */
#define UART_MCR_DTR	0x02	/* DTR complement */
#define UART_MCR_RXEN	0x04	/* Receive Enable */
#define UART_MCR_TXE	0x01	/* Transmit Enable */
#define ERRRST		0x10	/* error reset */

#else /* !TOWNS */
#define DEFAULT_SERIAL_PORT 0x3f8 /* ttyS0 */

#define DLAB		0x80

#define TXR             0       /*  Transmit register (WRITE) */
#define RXR             0       /*  Receive register  (READ)  */
#define IER             1       /*  Interrupt Enable          */
#define IIR             2       /*  Interrupt ID              */
#define FCR             2       /*  FIFO control              */
#define LCR             3       /*  Line control              */
#define MCR             4       /*  Modem control             */
#define LSR             5       /*  Line Status               */
#define MSR             6       /*  Modem Status              */
#define DLL             0       /*  Divisor Latch Low         */
#define DLH             1       /*  Divisor latch High        */
#endif /* CONFIG_X86_TOWNS */

#define DEFAULT_BAUD 9600

static void early_serial_init(int port, int baud)
{
#ifdef CONFIG_X86_TOWNS
	unsigned int pit_cr, pit_cntr, pit_set;
	int i;
#else
	unsigned char c;
#endif /* CONFIG_X86_TOWNS */
	unsigned divisor;

#ifdef CONFIG_X86_TOWNS
	/* go to Command Register */
	outb(UART_MCR_DTR | UART_MCR_RTS |
	     UART_MCR_RXEN | UART_MCR_TXE, port+CMD);

	outb(0, port + IER);	/* no interrupt */

	/* internal reset */
	outb(UART_MCR_DTR | UART_MCR_RTS |
	     UART_MCR_RXEN | UART_MCR_TXE | IRST, port+CMD);
	for (i=1000; --i; );

	/* set mode register (async) */
	outb(STOP1 | NOPAR | WLEN8 | DIV16, port+MOD);
	for (i=1000; --i; );

	switch (port) {
	 case 0xC80:
	     pit_cr = 0xCA6;
	     pit_cntr = 0xCA0;
	     pit_set = 0x36;
	     break;
	 case 0xC90:
	     pit_cr = 0xCA6;
	     pit_cntr = 0xCA2;
	     pit_set = 0x76;
	     break;
	 case 0xCC0:
	     pit_cr = 0xCE6;
	     pit_cntr = 0xCE0;
	     pit_set = 0x36;
	     break;
	 case 0xCD0:
	     pit_cr = 0xCE6;
	     pit_cntr = 0xCE2;
	     pit_set = 0x76;
	     break;
	 case 0xA00:
	 default:
	     pit_cr = 0x56;
	     pit_cntr = 0x52;
	     pit_set = 0x76; /* PIT2, CH4, cont-write, mode3, binary count */
	     break;
	}
	divisor	= 76800 / baud;
	outb(pit_set, pit_cr);			/* divisor setting */
	outb(divisor & 0xff, pit_cntr);		/* LS of divisor */
	outb((divisor >> 8) & 0xff, pit_cntr);	/* MS of divisor */

	/* enable tx/rx */
	outb(UART_MCR_DTR | UART_MCR_RTS |
	     UART_MCR_RXEN | UART_MCR_TXE, port+CMD);

#else
	outb(0x3, port + LCR);	/* 8n1 */
	outb(0, port + IER);	/* no interrupt */
	outb(0, port + FCR);	/* no fifo */
	outb(0x3, port + MCR);	/* DTR + RTS */

	divisor	= 115200 / baud;
	c = inb(port + LCR);
	outb(c | DLAB, port + LCR);
	outb(divisor & 0xff, port + DLL);
	outb((divisor >> 8) & 0xff, port + DLH);
	outb(c & ~DLAB, port + LCR);
#endif /* CONFIG_X86_TOWNS */

	early_serial_base = port;
}

static void parse_earlyprintk(void)
{
	int baud = DEFAULT_BAUD;
	char arg[32];
	int pos = 0;
	int port = 0;

	if (cmdline_find_option("earlyprintk", arg, sizeof(arg)) > 0) {
		char *e;

		if (!strncmp(arg, "serial", 6)) {
			port = DEFAULT_SERIAL_PORT;
			pos += 6;
		}

		if (arg[pos] == ',')
			pos++;

		/*
		 * make sure we have
		 *	"serial,0x3f8,115200"
		 *	"serial,ttyS0,115200"
		 *	"ttyS0,115200"
		 */
		if (pos == 7 && !strncmp(arg + pos, "0x", 2)) {
			port = simple_strtoull(arg + pos, &e, 16);
			if (port == 0 || arg + pos == e)
				port = DEFAULT_SERIAL_PORT;
			else
				pos = e - arg;
		} else if (!strncmp(arg + pos, "ttyS", 4)) {
#ifdef CONFIG_X86_TOWNS
			static const int bases[] = { 0xa00, 0xc80 };
#else
			static const int bases[] = { 0x3f8, 0x2f8 };
#endif /* CONFIG_X86_TOWNS */
			int idx = 0;

			/* += strlen("ttyS"); */
			pos += 4;

			if (arg[pos++] == '1')
				idx = 1;

			port = bases[idx];
		}

		if (arg[pos] == ',')
			pos++;

		baud = simple_strtoull(arg + pos, &e, 0);
		if (baud == 0 || arg + pos == e)
			baud = DEFAULT_BAUD;
	}

	if (port)
		early_serial_init(port, baud);
}

#ifdef CONFIG_X86_TOWNS
#define BASE_BAUD ( 1228800 / 16 )
static unsigned int probe_baud(int port)
{
#if 0
	unsigned int pit_cr, pit_cntr, pit_set;
	unsigned char dll, dlh;
	unsigned int quot;

	switch (port) {
	 case 0xC80:
	     pit_cr = 0xCA6;
	     pit_cntr = 0xCA0;
	     pit_set = 0x36;
	     break;
	 case 0xC90:
	     pit_cr = 0xCA6;
	     pit_cntr = 0xCA2;
	     pit_set = 0x76;
	     break;
	 case 0xCC0:
	     pit_cr = 0xCE6;
	     pit_cntr = 0xCE0;
	     pit_set = 0x36;
	     break;
	 case 0xCD0:
	     pit_cr = 0xCE6;
	     pit_cntr = 0xCE2;
	     pit_set = 0x76;
	     break;
	 case 0xA00:
	 default:
	     pit_cr = 0x56;
	     pit_cntr = 0x52;
	     pit_set = 0x76; /* PIT2, CH4, cont-write, mode3, binary count */
	     break;
	}

	outb(pit_set, pit_cr);	/* divisor setting mode */
	dll = inb(pit_cntr);	/* LS of divisor */
	dlh = inb(pit_cntr);	/* MS of divisor */
	quot = (dlh << 8) | dll;

	return BASE_BAUD / quot;
#endif
	return DEFAULT_BAUD;
}
#else /* !TOWNS */
#define BASE_BAUD (1843200/16)
static unsigned int probe_baud(int port)
{
	unsigned char lcr, dll, dlh;
	unsigned int quot;

	lcr = inb(port + LCR);
	outb(lcr | DLAB, port + LCR);
	dll = inb(port + DLL);
	dlh = inb(port + DLH);
	outb(lcr, port + LCR);
	quot = (dlh << 8) | dll;

	return BASE_BAUD / quot;
}
#endif /* CONFIG_X86_TOWNS */

static void parse_console_uart8250(void)
{
	char optstr[64], *options;
	int baud = DEFAULT_BAUD;
	int port = 0;

	/*
	 * console=uart8250,io,0x3f8,115200n8
	 * need to make sure it is last one console !
	 */
	if (cmdline_find_option("console", optstr, sizeof(optstr)) <= 0)
		return;

	options = optstr;

	if (!strncmp(options, "uart8250,io,", 12))
		port = simple_strtoull(options + 12, &options, 0);
	else if (!strncmp(options, "uart,io,", 8))
		port = simple_strtoull(options + 8, &options, 0);
	else
		return;

	if (options && (options[0] == ','))
		baud = simple_strtoull(options + 1, &options, 0);
	else
		baud = probe_baud(port);

	if (port)
		early_serial_init(port, baud);
}

void console_init(void)
{
	parse_earlyprintk();

	if (!early_serial_base)
		parse_console_uart8250();
}
