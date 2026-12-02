// SPDX-License-Identifier: GPL-2.0-only
/*
 * FM-TOWNS serial driver.
 *
 * The UART built into the Fujitsu FM-TOWNS is not register compatible
 * with the PC/AT 8250: the registers live at different offsets and the
 * bit assignments differ.  Keep it in its own driver instead of overloading
 * the generic 8250 driver with CONFIG_X86_TOWNS conditionals.
 */

#include <linux/module.h>
#include <linux/ioport.h>
#include <linux/interrupt.h>
#include <linux/serial_core.h>
#include <linux/tty.h>
#include <linux/tty_flip.h>
#include <linux/io.h>
#include <linux/console.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/kfifo.h>

/* Register offsets (FM-TOWNS mapping) */
#define TU_RBR		0x00	/* Receive buffer (read) */
#define TU_THR		0x00	/* Transmit holding (write) */
#define TU_DLL		0x00	/* Divisor latch low */
#define TU_DLM		0x01	/* Divisor latch high */
#define TU_LCR		0x02	/* Line control */
#define TU_MCR		0x03	/* Modem control */
#define TU_MSR		0x04	/* Modem status */
#define TU_IIR		0x06	/* Interrupt identification */
#define TU_IER		0x08	/* Interrupt enable */
#define TU_LSR		0x02	/* Line status (read) */

/* LCR */
#define TU_LCR_WLEN8	0x0c
#define TU_LCR_STOP1	0x40
#define TU_LCR_NOPAR	0x00
#define TU_LCR_DIV16	0x02
#define TU_LCR_IRST	0x40

/* MCR */
#define TU_MCR_TXE	0x01
#define TU_MCR_DTR	0x02
#define TU_MCR_RXEN	0x04
#define TU_MCR_SBRK	0x08
#define TU_MCR_ERST	0x10
#define TU_MCR_RTS	0x20
#define TU_MCR_IRST	0x40

/* IER */
#define TU_IER_THRI	0x01
#define TU_IER_RDI	0x02
#define TU_IER_RLSI	0x04

/* IIR */
#define TU_IIR_RSINT	0x01	/* interrupt pending */

/* LSR bits (read at offset 2 on TOWNS, same offset as LCR write) */
#define TU_LSR_THRE	0x01
#define TU_LSR_DR	0x02
#define TU_LSR_TEMT	0x04

struct towns_port {
	struct uart_port	port;
	unsigned char		mcr;	/* MCR is write-only: keep a shadow */
	unsigned char		ier;	/* likewise for IER */
};

#define to_towns_port(p)	container_of((p), struct towns_port, port)

static inline unsigned char towns_in(struct uart_port *p, int off)
{
	return readb(p->membase + off);
}

static inline void towns_out(struct uart_port *p, int off, unsigned char val)
{
	writeb(val, p->membase + off);
}

static void towns_set_mctrl(struct uart_port *port, unsigned int mctrl)
{
	struct towns_port *t = to_towns_port(port);

	t->mcr &= ~(TU_MCR_DTR | TU_MCR_RTS);
	if (mctrl & TIOCM_DTR)
		t->mcr |= TU_MCR_DTR;
	if (mctrl & TIOCM_RTS)
		t->mcr |= TU_MCR_RTS;
	towns_out(port, TU_MCR, t->mcr);
}

static unsigned int towns_get_mctrl(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);
	unsigned int ret = 0;

	if (t->mcr & TU_MCR_DTR)
		ret |= TIOCM_DTR;
	if (t->mcr & TU_MCR_RTS)
		ret |= TIOCM_RTS;
	return ret;
}

static unsigned int towns_tx_empty(struct uart_port *port)
{
	return (towns_in(port, TU_LSR) & TU_LSR_TEMT) ? TIOCSER_TEMT : 0;
}

static void towns_enable_irqs(struct towns_port *t)
{
	towns_out(&t->port, TU_IER, t->ier | TU_IER_RDI | TU_IER_RLSI);
}

static void towns_disable_irqs(struct towns_port *t)
{
	t->ier = 0;
	towns_out(&t->port, TU_IER, 0);
}

static void towns_stop_tx(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);

	t->ier &= ~TU_IER_THRI;
	towns_out(port, TU_IER, t->ier);
}

static void towns_start_tx(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);

	t->ier |= TU_IER_THRI;
	towns_out(port, TU_IER, t->ier);
}

static void towns_stop_rx(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);

	t->ier &= ~TU_IER_RDI;
	towns_out(port, TU_IER, t->ier);
}

static void towns_break_ctl(struct uart_port *port, int break_state)
{
	struct towns_port *t = to_towns_port(port);

	if (break_state)
		t->mcr |= TU_MCR_SBRK;
	else
		t->mcr &= ~TU_MCR_SBRK;
	towns_out(port, TU_MCR, t->mcr);
}

static void towns_receive_chars(struct uart_port *port)
{
	struct tty_port *tport = &port->state->port;
	unsigned char lsr, ch;
	unsigned int max_count = 256;

	do {
		lsr = towns_in(port, TU_LSR);
		if (!(lsr & TU_LSR_DR))
			break;
		ch = towns_in(port, TU_RBR);
		tty_insert_flip_char(tport, ch, TTY_NORMAL);
	} while (--max_count);

	tty_flip_buffer_push(tport);
}

static void towns_transmit_chars(struct uart_port *port)
{
	struct tty_port *tport = &port->state->port;
	unsigned char ch;

	if (port->x_char) {
		towns_out(port, TU_THR, port->x_char);
		port->x_char = 0;
		port->icount.tx++;
		return;
	}

	if (kfifo_is_empty(&tport->xmit_fifo) || uart_tx_stopped(port)) {
		towns_stop_tx(port);
		return;
	}

	while (!(towns_in(port, TU_LSR) & TU_LSR_THRE))
		barrier();

	if (kfifo_out(&tport->xmit_fifo, &ch, 1)) {
		towns_out(port, TU_THR, ch);
		port->icount.tx++;
	}

	if (kfifo_len(&tport->xmit_fifo) < WAKEUP_CHARS)
		uart_write_wakeup(port);

	if (kfifo_is_empty(&tport->xmit_fifo))
		towns_stop_tx(port);
}

static irqreturn_t towns_uart_irq(int irq, void *dev_id)
{
	struct uart_port *port = dev_id;
	struct towns_port *t = to_towns_port(port);
	unsigned long flags;

	if (!(towns_in(port, TU_IIR) & TU_IIR_RSINT))
		return IRQ_NONE;

	uart_port_lock_irqsave(port, &flags);
	towns_receive_chars(port);
	if (t->ier & TU_IER_THRI)
		towns_transmit_chars(port);
	uart_port_unlock_irqrestore(port, flags);

	return IRQ_HANDLED;
}

static void towns_set_termios(struct uart_port *port, struct ktermios *termios,
			      const struct ktermios *old)
{
	struct towns_port *t = to_towns_port(port);
	unsigned int baud, quot;
	unsigned char lcr = TU_LCR_WLEN8 | TU_LCR_STOP1 | TU_LCR_NOPAR;

	switch (termios->c_cflag & CSIZE) {
	case CS5:
		lcr &= ~TU_LCR_WLEN8;
		break;
	case CS6:
		lcr = (lcr & ~TU_LCR_WLEN8) | 0x04;
		break;
	case CS7:
		lcr = (lcr & ~TU_LCR_WLEN8) | 0x08;
		break;
	default:
		break;
	}

	if (termios->c_cflag & PARENB)
		lcr |= 0x10;
	if (termios->c_cflag & CSTOPB)
		lcr |= TU_LCR_STOP1;

	baud = uart_get_baud_rate(port, termios, old, 50, 115200);
	quot = uart_get_divisor(port, baud);

	uart_update_timeout(port, termios->c_cflag, baud);

	towns_out(port, TU_LCR, TU_LCR_IRST);
	udelay(2);
	towns_out(port, TU_LCR, lcr | TU_LCR_DIV16);
	udelay(2);
	towns_out(port, TU_DLL, quot & 0xff);
	towns_out(port, TU_DLM, (quot >> 8) & 0xff);
	towns_out(port, TU_LCR, lcr);

	/* Re-assert the modem bits and enable the receiver/transmitter. */
	towns_out(port, TU_MCR, t->mcr | TU_MCR_RXEN | TU_MCR_TXE | TU_MCR_DTR | TU_MCR_RTS);
}

static int towns_startup(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);
	int ret;

	t->mcr = TU_MCR_IRST | TU_MCR_ERST;
	towns_out(port, TU_MCR, t->mcr);
	udelay(2);
	t->mcr = TU_MCR_RXEN | TU_MCR_TXE | TU_MCR_DTR | TU_MCR_RTS;
	towns_out(port, TU_MCR, t->mcr);

	towns_out(port, TU_IER, 0);
	while (towns_in(port, TU_IIR) & TU_IIR_RSINT)
		towns_in(port, TU_RBR);

	ret = request_irq(port->irq, towns_uart_irq, 0,
			  dev_name(port->dev), port);
	if (ret)
		return ret;

	towns_enable_irqs(t);
	return 0;
}

static void towns_shutdown(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);

	towns_disable_irqs(t);
	free_irq(port->irq, port);
	t->mcr = 0;
	towns_out(port, TU_MCR, 0);
}

static int towns_request_port(struct uart_port *port)
{
	if (!request_region(port->iobase, 16, "towns-uart"))
		return -EBUSY;
	return 0;
}

static void towns_release_port(struct uart_port *port)
{
	release_region(port->iobase, 16);
}

static void towns_config_port(struct uart_port *port, int flags)
{
	if (flags & UART_CONFIG_TYPE)
		port->type = PORT_16550A;
}

static int towns_verify_port(struct uart_port *port, struct serial_struct *ser)
{
	if (ser->type != PORT_UNKNOWN && ser->type != PORT_16550A)
		return -EINVAL;
	return 0;
}

static const char *towns_type(struct uart_port *port)
{
	return "FM-TOWNS UART";
}

static void towns_console_putchar(struct uart_port *port, unsigned char ch)
{
	while (!(towns_in(port, TU_LSR) & TU_LSR_THRE))
		barrier();
	towns_out(port, TU_THR, ch);
}

static void towns_console_write(struct console *co, const char *s, unsigned int count)
{
	struct towns_port *t = co->data;
	unsigned long flags;

	uart_port_lock_irqsave(&t->port, &flags);
	uart_console_write(&t->port, s, count, towns_console_putchar);
	uart_port_unlock_irqrestore(&t->port, flags);
}

static struct console towns_console = {
	.name		= "ttyS",
	.write		= towns_console_write,
	.flags		= CON_PRINTBUFFER | CON_ENABLED,
	.index		= -1,
};

static const struct uart_ops towns_uart_ops = {
	.tx_empty	= towns_tx_empty,
	.set_mctrl	= towns_set_mctrl,
	.get_mctrl	= towns_get_mctrl,
	.stop_tx	= towns_stop_tx,
	.start_tx	= towns_start_tx,
	.stop_rx	= towns_stop_rx,
	.break_ctl	= towns_break_ctl,
	.startup	= towns_startup,
	.shutdown	= towns_shutdown,
	.set_termios	= towns_set_termios,
	.request_port	= towns_request_port,
	.release_port	= towns_release_port,
	.config_port	= towns_config_port,
	.verify_port	= towns_verify_port,
	.type		= towns_type,
};

#define TOWNS_UART_NR	4
static struct towns_port towns_ports[TOWNS_UART_NR];

static struct uart_driver towns_uart_driver = {
	.owner			= THIS_MODULE,
	.driver_name		= "towns-uart",
	.dev_name		= "ttyS",
	.major			= TTY_MAJOR,
	.minor			= 64,
	.nr			= TOWNS_UART_NR,
	.cons			= &towns_console,
};

static int __init towns_uart_init(void)
{
	static const unsigned short ports[TOWNS_UART_NR] = { 0xa00, 0xc80, 0xc90, 0xcc0 };
	static const int irqs[TOWNS_UART_NR] = { 4, 5, 6, 7 };
	int i, ret;

	for (i = 0; i < TOWNS_UART_NR; i++) {
		struct towns_port *t = &towns_ports[i];

		t->port.iobase = ports[i];
		t->port.irq = irqs[i];
		t->port.iotype = UPIO_PORT;
		t->port.uartclk = 115200 * 16;
		t->port.fifosize = 1;
		t->port.flags = UPF_BOOT_AUTOCONF | UPF_FIXED_TYPE;
		t->port.type = PORT_16550A;
		t->port.ops = &towns_uart_ops;
		t->port.dev = NULL;
	}

	ret = uart_register_driver(&towns_uart_driver);
	if (ret)
		return ret;

	for (i = 0; i < TOWNS_UART_NR; i++)
		uart_add_one_port(&towns_uart_driver, &towns_ports[i].port);

	towns_console.data = &towns_ports[0];
	register_console(&towns_console);
	return 0;
}

static void __exit towns_uart_exit(void)
{
	int i;

	for (i = 0; i < TOWNS_UART_NR; i++)
		uart_remove_one_port(&towns_uart_driver, &towns_ports[i].port);
	unregister_console(&towns_console);
uart_unregister_driver(&towns_uart_driver);
}

module_init(towns_uart_init);
module_exit(towns_uart_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("FM-TOWNS serial driver");
