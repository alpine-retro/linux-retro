// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Serial driver for the Toshiba TMPR3912/05 and Philips PR31700
 * on-chip UARTs, as used by the NetBSD hpcmips handhelds.
 *
 * Register definitions derive from the historical include/asm-mips/
 * tx3912.h by Steven J. Hill (v2.6.22), and from NetBSD hpcmips
 * sys/arch/hpcmips/tx/tx39uart.c.
 *
 * The console is polled at boot (NetBSD USE_POLL); the secondary
 * interrupt controller is not needed for the console.
 */
#include <linux/console.h>
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/serial_core.h>
#include <linux/tty.h>
#include <linux/io.h>

/* Offsets from the UART register window (32-bit registers). */
#define TX3912_UARTA_CTRL1	0x00b0
#define TX3912_UARTA_CTRL2	0x00b4
#define TX3912_UARTA_DATA	0x00c4
#define TX3912_UARTB_CTRL1	0x00c8
#define TX3912_UARTB_CTRL2	0x00cc
#define TX3912_UARTB_DATA	0x00dc

#define TX3912_UART_CTRL1_UARTON	0x80000000
#define TX3912_UART_CTRL1_EMPTY		0x40000000
#define TX3912_UART_CTRL1_PRXHOLDFULL	0x20000000
#define TX3912_UART_CTRL1_RXHOLDFULL	0x10000000
#define TX3912_UART_CTRL1_ENUART		0x00000001

#define TX3912_UART_CTRL2_B115200	0x0001
#define TX3912_UART_CTRL2_B19200	0x000b
#define TX3912_UART_CTRL2_B9600		0x0016

#define TX3912_CLK_CTRL		0x01c0
#define TX3912_CLK_CTRL_ENUARTACLK	0x00000002
#define TX3912_CLK_CTRL_ENUARTBCLK	0x00000001

#define TX3912_PORTS		2
#define TX3912_BAUD_BASE	1152000

struct tx3912_port {
	struct uart_port port;
	void __iomem *clk_base;
};

static struct tx3912_port tx3912_ports[TX3912_PORTS];

static u32 tx3912_read(struct uart_port *port, unsigned int off)
{
	return readl(port->membase + off);
}

static void tx3912_write(struct uart_port *port, unsigned int off, u32 val)
{
	writel(val, port->membase + off);
}

static unsigned int tx3912_tx_empty(struct uart_port *port)
{
	return tx3912_read(port, TX3912_UARTA_CTRL1) & TX3912_UART_CTRL1_EMPTY
		? TIOCSER_TEMT : 0;
}

static void tx3912_stop_tx(struct uart_port *port)
{
	/* No TX interrupt in polled mode. */
}

static void tx3912_start_tx(struct uart_port *port)
{
	/* No TX interrupt in polled mode. */
}

static void tx3912_stop_rx(struct uart_port *port)
{
}

static void tx3912_enable_ms(struct uart_port *port)
{
}

static void tx3912_break_ctl(struct uart_port *port, int ctl)
{
}

static int tx3912_startup(struct uart_port *port)
{
	u32 ctrl1 = tx3912_read(port, TX3912_UARTA_CTRL1);

	ctrl1 |= TX3912_UART_CTRL1_UARTON | TX3912_UART_CTRL1_ENUART;
	tx3912_write(port, TX3912_UARTA_CTRL1, ctrl1);
	return 0;
}

static void tx3912_shutdown(struct uart_port *port)
{
	tx3912_write(port, TX3912_UARTA_CTRL1, 0);
}

static void tx3912_set_termios(struct uart_port *port, struct ktermios *new,
			       const struct ktermios *old)
{
	unsigned int baud = uart_get_baud_rate(port, new, old, 300, 230400);
	u32 ctrl2 = TX3912_UART_CTRL2_B9600;

	switch (baud) {
	case 115200:
		ctrl2 = TX3912_UART_CTRL2_B115200;
		break;
	case 19200:
		ctrl2 = TX3912_UART_CTRL2_B19200;
		break;
	case 9600:
		ctrl2 = TX3912_UART_CTRL2_B9600;
		break;
	default:
		break;
	}
	tx3912_write(port, TX3912_UARTA_CTRL2, ctrl2);
	uart_update_timeout(port, new->c_cflag, baud);
}

static const char *tx3912_type(struct uart_port *port)
{
	return "TX3912 UART";
}

static void tx3912_release_port(struct uart_port *port)
{
}

static int tx3912_request_port(struct uart_port *port)
{
	return 0;
}

static void tx3912_config_port(struct uart_port *port, int flags)
{
}

static int tx3912_verify_port(struct uart_port *port, struct serial_struct *ser)
{
	return 0;
}

static const struct uart_ops tx3912_uart_ops = {
	.tx_empty	= tx3912_tx_empty,
	.stop_tx	= tx3912_stop_tx,
	.start_tx	= tx3912_start_tx,
	.stop_rx	= tx3912_stop_rx,
	.enable_ms	= tx3912_enable_ms,
	.break_ctl	= tx3912_break_ctl,
	.startup	= tx3912_startup,
	.shutdown	= tx3912_shutdown,
	.set_termios	= tx3912_set_termios,
	.type		= tx3912_type,
	.release_port	= tx3912_release_port,
	.request_port	= tx3912_request_port,
	.config_port	= tx3912_config_port,
	.verify_port	= tx3912_verify_port,
};

static struct uart_driver tx3912_uart_driver = {
	.owner		= THIS_MODULE,
	.driver_name	= "tx3912-uart",
	.dev_name	= "ttyTX",
	.nr		= TX3912_PORTS,
};

#ifdef CONFIG_SERIAL_TX3912_CONSOLE
static void tx3912_console_putchar(struct uart_port *port, unsigned char ch)
{
	unsigned int timeout = 100000;

	while (!(tx3912_read(port, TX3912_UARTA_CTRL1) &
		 TX3912_UART_CTRL1_EMPTY) && timeout--)
		cpu_relax();
	tx3912_write(port, TX3912_UARTA_DATA, ch);
}

static void tx3912_console_write(struct console *co, const char *s,
				 unsigned int count)
{
	struct uart_port *port = &tx3912_ports[co->index].port;

	uart_console_write(port, s, count, tx3912_console_putchar);
}

static int __init tx3912_console_setup(struct console *co, char *options)
{
	struct uart_port *port;
	int baud = 19200;

	if (co->index < 0 || co->index >= TX3912_PORTS)
		co->index = 0;
	port = &tx3912_ports[co->index].port;
	if (options)
		uart_parse_options(options, &baud, NULL, NULL, NULL);

	port->uartclk = TX3912_BAUD_BASE * 16;
	tx3912_write(port, TX3912_UARTA_CTRL2, TX3912_UART_CTRL2_B19200);
	tx3912_write(port, TX3912_UARTA_CTRL1,
		     TX3912_UART_CTRL1_UARTON | TX3912_UART_CTRL1_ENUART);
	return uart_set_options(port, co, baud, 'n', 8, 'n');
}

static struct console tx3912_console = {
	.name	= "ttyTX",
	.write	= tx3912_console_write,
	.device	= uart_console_device,
	.setup	= tx3912_console_setup,
	.flags	= CON_PRINTBUFFER,
	.index	= -1,
	.data	= &tx3912_uart_driver,
};
#define TX3912_CONSOLE	(&tx3912_console)
#else
#define TX3912_CONSOLE	NULL
#endif

static int tx3912_probe(struct platform_device *pdev)
{
	struct resource *res;
	int i, ret;

	for (i = 0; i < TX3912_PORTS; i++) {
		struct uart_port *port = &tx3912_ports[i].port;

		res = platform_get_resource(pdev, IORESOURCE_MEM, i);
		if (!res)
			break;
		port->mapbase = res->start;
		port->membase = ioremap(res->start, resource_size(res));
		if (!port->membase)
			return -ENOMEM;
		port->iotype = UPIO_MEM32;
		/* The historical header defines byte offsets (0xb0, 0xc4...),
		 * so the serial core must not shift them. */
		port->regshift = 0;
		port->uartclk = TX3912_BAUD_BASE * 16;
		port->fifosize = 16;
		port->flags = UPF_BOOT_AUTOCONF;
		port->line = i;
		port->dev = &pdev->dev;
		port->ops = &tx3912_uart_ops;
	}

	tx3912_uart_driver.nr = i;
	ret = uart_register_driver(&tx3912_uart_driver);
	if (ret)
		return ret;
	for (i = 0; i < tx3912_uart_driver.nr; i++)
		uart_add_one_port(&tx3912_uart_driver, &tx3912_ports[i].port);
	return 0;
}

static void tx3912_remove(struct platform_device *pdev)
{
	int i;

	for (i = 0; i < tx3912_uart_driver.nr; i++)
		uart_remove_one_port(&tx3912_uart_driver, &tx3912_ports[i].port);
	uart_unregister_driver(&tx3912_uart_driver);
}

static struct platform_driver tx3912_platform_driver = {
	.probe	= tx3912_probe,
	.remove	= tx3912_remove,
	.driver	= {
		.name	= "tx3912-serial",
	},
};

static int __init tx3912_init(void)
{
	tx3912_uart_driver.cons = TX3912_CONSOLE;
	return platform_driver_register(&tx3912_platform_driver);
}
module_init(tx3912_init);

static void __exit tx3912_exit(void)
{
	platform_driver_unregister(&tx3912_platform_driver);
}
module_exit(tx3912_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("TX3912/PR31700 on-chip UART");
