// SPDX-License-Identifier: GPL-2.0-only
/*
 * FM-TOWNS serial driver.
 *
 * The UART built into the Fujitsu FM-TOWNS is an Intel 8251-style
 * device, not register compatible with the PC/AT 8250: the command and
 * status words share an offset, the line settings are latched as a mode
 * word after a reset, and the baud rate is derived from PIT channel 4.
 * Keep it in its own driver instead of overloading the generic 8250
 * driver with CONFIG_X86_TOWNS conditionals.
 */

#include <linux/module.h>
#include <linux/ioport.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/serial_core.h>
#include <linux/tty.h>
#include <linux/tty_flip.h>
#include <linux/io.h>
#include <linux/console.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/kfifo.h>
#include <linux/processor.h>

/* Register offsets (FM-TOWNS mapping) */
#define TU_DATA		0x00	/* Receive/transmit data */
#define TU_MODE		0x02	/* Mode word, first write after reset */
#define TU_CMD		0x02	/* Command word, later writes */
#define TU_STATUS	0x02	/* Status word (read) */
#define TU_IRQ_REASON	0x06	/* bit 0: interrupt pending */
#define TU_IRQ_ENABLE	0x08	/* Interrupt source enables */

/* Mode word */
#define TU_MODE_ASYNC_16	0x02	/* Baud rate factor x16 */
#define TU_MODE_STOP1		0x40
#define TU_MODE_STOP2		0xc0
#define TU_MODE_PARITY_EVEN	0x20
#define TU_MODE_PARITY		0x10
#define TU_MODE_LEN8		0x0c
#define TU_MODE_LEN7		0x08
#define TU_MODE_LEN6		0x04
#define TU_MODE_LEN5		0x00

/* Command word */
#define TU_CMD_TXEN	0x01
#define TU_CMD_DTR	0x02
#define TU_CMD_RXEN	0x04
#define TU_CMD_SBRK	0x08
#define TU_CMD_ERST	0x10
#define TU_CMD_RTS	0x20
#define TU_CMD_IRST	0x40	/* Internal reset */

/* Status word */
#define TU_ST_TXRDY	0x01
#define TU_ST_RXRDY	0x02
#define TU_ST_TXEMPTY	0x04
#define TU_ST_PE	0x08
#define TU_ST_OE	0x10
#define TU_ST_FE	0x20
#define TU_ST_DSR	0x80

/* Interrupt enables (TU_IRQ_ENABLE) */
#define TU_IE_TXRDY	0x01
#define TU_IE_RXRDY	0x02
#define TU_IE_SYNDET	0x04

#define TU_CMD_DEFAULT	(TU_CMD_TXEN | TU_CMD_DTR | TU_CMD_RXEN | TU_CMD_RTS)

struct towns_port {
	struct uart_port	port;
	unsigned char		cmd;	/* Command word shadow */
	unsigned char		ier;	/* Interrupt enable shadow */
};

#define to_towns_port(p)	container_of((p), struct towns_port, port)

static inline unsigned char towns_in(struct uart_port *p, int off)
{
	return inb(p->iobase + off);
}

static inline void towns_out(struct uart_port *p, int off, unsigned char val)
{
	outb(val, p->iobase + off);
}

/*
 * Get the chip back into the "expecting a mode word" state without
 * knowing whether it currently expects a mode or a command word: three
 * null writes settle either state machine, then the internal reset.
 */
static void towns_8251_reset(struct uart_port *port)
{
	towns_out(port, TU_CMD, 0);
	udelay(2);
	towns_out(port, TU_CMD, 0);
	udelay(2);
	towns_out(port, TU_CMD, 0);
	udelay(2);
	towns_out(port, TU_CMD, TU_CMD_IRST);
	udelay(2);
}

static void towns_8251_setup(struct uart_port *port, unsigned char mode)
{
	towns_8251_reset(port);
	towns_out(port, TU_MODE, mode);
	udelay(2);
}

static void towns_set_mctrl(struct uart_port *port, unsigned int mctrl)
{
	struct towns_port *t = to_towns_port(port);

	t->cmd &= ~(TU_CMD_DTR | TU_CMD_RTS);
	if (mctrl & TIOCM_DTR)
		t->cmd |= TU_CMD_DTR;
	if (mctrl & TIOCM_RTS)
		t->cmd |= TU_CMD_RTS;
	towns_out(port, TU_CMD, t->cmd);
}

static unsigned int towns_get_mctrl(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);
	unsigned int ret = 0;

	if (t->cmd & TU_CMD_DTR)
		ret |= TIOCM_DTR;
	if (t->cmd & TU_CMD_RTS)
		ret |= TIOCM_RTS;
	return ret;
}

static unsigned int towns_tx_empty(struct uart_port *port)
{
	return (towns_in(port, TU_STATUS) & TU_ST_TXEMPTY) ? TIOCSER_TEMT : 0;
}

static void towns_enable_irqs(struct towns_port *t)
{
	t->ier |= TU_IE_RXRDY;
	towns_out(&t->port, TU_IRQ_ENABLE, t->ier);
}

static void towns_disable_irqs(struct towns_port *t)
{
	t->ier = 0;
	towns_out(&t->port, TU_IRQ_ENABLE, 0);
}

static void towns_stop_tx(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);

	t->ier &= ~TU_IE_TXRDY;
	towns_out(port, TU_IRQ_ENABLE, t->ier);
}

static void towns_start_tx(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);

	t->ier |= TU_IE_TXRDY;
	towns_out(port, TU_IRQ_ENABLE, t->ier);
}

static void towns_stop_rx(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);

	t->ier &= ~TU_IE_RXRDY;
	towns_out(port, TU_IRQ_ENABLE, t->ier);
}

static void towns_break_ctl(struct uart_port *port, int break_state)
{
	struct towns_port *t = to_towns_port(port);

	if (break_state)
		t->cmd |= TU_CMD_SBRK;
	else
		t->cmd &= ~TU_CMD_SBRK;
	towns_out(port, TU_CMD, t->cmd);
}

static void towns_receive_chars(struct uart_port *port)
{
	struct tty_port *tport = &port->state->port;
	unsigned int max_count = 256;
	unsigned char status, ch;

	do {
		status = towns_in(port, TU_STATUS);
		if (!(status & TU_ST_RXRDY))
			break;
		ch = towns_in(port, TU_DATA);
		tty_insert_flip_char(tport, ch, TTY_NORMAL);
	} while (--max_count);

	tty_flip_buffer_push(tport);
}

static void towns_transmit_chars(struct uart_port *port)
{
	struct tty_port *tport = &port->state->port;
	unsigned char ch;

	if (port->x_char) {
		towns_out(port, TU_DATA, port->x_char);
		port->x_char = 0;
		port->icount.tx++;
		return;
	}

	if (kfifo_is_empty(&tport->xmit_fifo) || uart_tx_stopped(port)) {
		towns_stop_tx(port);
		return;
	}

	if (kfifo_out(&tport->xmit_fifo, &ch, 1)) {
		towns_out(port, TU_DATA, ch);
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

	if (!(towns_in(port, TU_IRQ_REASON) & 0x01))
		return IRQ_NONE;

	uart_port_lock_irqsave(port, &flags);
	towns_receive_chars(port);
	if ((t->ier & TU_IE_TXRDY) &&
	    (towns_in(port, TU_STATUS) & TU_ST_TXRDY))
		towns_transmit_chars(port);
	uart_port_unlock_irqrestore(port, flags);

	return IRQ_HANDLED;
}

static void towns_set_termios(struct uart_port *port, struct ktermios *termios,
			      const struct ktermios *old)
{
	struct towns_port *t = to_towns_port(port);
	unsigned int baud, quot;
	unsigned char mode = TU_MODE_ASYNC_16 | TU_MODE_LEN8 | TU_MODE_STOP1;

	switch (termios->c_cflag & CSIZE) {
	case CS5:
		mode &= ~TU_MODE_LEN8;
		mode |= TU_MODE_LEN5;
		break;
	case CS6:
		mode &= ~TU_MODE_LEN8;
		mode |= TU_MODE_LEN6;
		break;
	case CS7:
		mode &= ~TU_MODE_LEN8;
		mode |= TU_MODE_LEN7;
		break;
	default:
		break;
	}

	if (termios->c_cflag & PARENB) {
		mode |= TU_MODE_PARITY;
		if (!(termios->c_cflag & PARODD))
			mode |= TU_MODE_PARITY_EVEN;
	}

	if (termios->c_cflag & CSTOPB)
		mode = (mode & ~TU_MODE_STOP1) | TU_MODE_STOP2;

	baud = uart_get_baud_rate(port, termios, old, 50, 76800);
	quot = uart_get_divisor(port, baud);
	if (!quot)
		quot = 1;

	uart_update_timeout(port, termios->c_cflag, baud);

	/* PIT channel 4 is the baud rate generator for the 8251. */
	outb(0x76, 0x56);		/* Mode 3, binary, LSB then MSB */
	outb(quot & 0xff, 0x52);
	outb((quot >> 8) & 0xff, 0x52);

	towns_8251_setup(port, mode);
	towns_out(port, TU_CMD, t->cmd);
}

static int towns_startup(struct uart_port *port)
{
	struct towns_port *t = to_towns_port(port);
	int ret;

	towns_out(port, TU_IRQ_ENABLE, 0);
	towns_8251_setup(port, TU_MODE_ASYNC_16 | TU_MODE_LEN8 | TU_MODE_STOP1);
	towns_out(port, TU_CMD, t->cmd);

	while (towns_in(port, TU_STATUS) & TU_ST_RXRDY)
		towns_in(port, TU_DATA);

	ret = request_irq(port->irq, towns_uart_irq, IRQF_SHARED,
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
	unsigned int timeout = 0xffff;

	while (!(towns_in(port, TU_STATUS) & TU_ST_TXRDY) && --timeout)
		cpu_relax();
	if (timeout)
		towns_out(port, TU_DATA, ch);
}

#define TOWNS_UART_NR	4
static struct towns_port towns_ports[TOWNS_UART_NR];

static void towns_console_write(struct console *co, const char *s, unsigned int count)
{
	struct towns_port *t = &towns_ports[co->index];
	unsigned long flags;

	uart_port_lock_irqsave(&t->port, &flags);
	uart_console_write(&t->port, s, count, towns_console_putchar);
	uart_port_unlock_irqrestore(&t->port, flags);
}

static int towns_console_setup(struct console *co, char *options)
{
	struct uart_port *port;
	int baud = 9600;
	int bits = 8;
	int parity = 'n';
	int flow = 'n';

	if (co->index < 0 || co->index >= TOWNS_UART_NR)
		co->index = 0;
	port = &towns_ports[co->index].port;

	if (options)
		uart_parse_options(options, &baud, &parity, &bits, &flow);

	return uart_set_options(port, co, baud, parity, bits, flow);
}

static struct console towns_console = {
	.name		= "ttyS",
	.write		= towns_console_write,
	.device		= uart_console_device,
	.setup		= towns_console_setup,
	.flags		= CON_PRINTBUFFER | CON_ANYTIME,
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
	static const int irqs[TOWNS_UART_NR] = { 2, 3, 3, 3 };
	struct platform_device *pdev;
	int i, ret;

	pdev = platform_device_register_simple("towns-uart", -1, NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);

	for (i = 0; i < TOWNS_UART_NR; i++) {
		struct towns_port *t = &towns_ports[i];

		t->port.iobase = ports[i];
		t->port.irq = irqs[i];
		t->port.iotype = UPIO_PORT;
		t->port.uartclk = 76800 * 16;
		t->port.fifosize = 1;
		t->port.flags = UPF_BOOT_AUTOCONF | UPF_FIXED_TYPE;
		t->port.type = PORT_16550A;
		t->port.ops = &towns_uart_ops;
		t->port.dev = &pdev->dev;
		t->port.port_id = i;
		t->cmd = TU_CMD_DEFAULT;
	}

	ret = uart_register_driver(&towns_uart_driver);
	if (ret)
		return ret;

	/*
	 * uart_add_one_port() registers the console as soon as the port
	 * matching the console line is added, so ->data must be valid
	 * before the first port is registered.
	 */
	towns_console.data = &towns_uart_driver;
	for (i = 0; i < TOWNS_UART_NR; i++)
		uart_add_one_port(&towns_uart_driver, &towns_ports[i].port);

	return 0;
}

static void __exit towns_uart_exit(void)
{
	int i;

	unregister_console(&towns_console);
	for (i = 0; i < TOWNS_UART_NR; i++)
		uart_remove_one_port(&towns_uart_driver, &towns_ports[i].port);
	uart_unregister_driver(&towns_uart_driver);
}

module_init(towns_uart_init);
module_exit(towns_uart_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("FM-TOWNS serial driver");
