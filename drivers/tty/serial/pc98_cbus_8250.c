// SPDX-License-Identifier: GPL-2.0
/*
 * PC-98 C-Bus 16550 serial cards: I-O DATA RSA-98III and Hayes ESP98.
 *
 * Both cards carry a 16550-compatible UART that can be driven by the
 * generic 8250 core; this driver only locates the card, verifies its
 * signature and registers the UART.
 *
 * The RSA-98III decodes a 16-port window.  Its RSA control registers
 * occupy the first eight ports and the UART itself sits in the upper
 * eight, so the card is left in its power-on 16550 compatible mode
 * (the external FIFO engine can be enabled later via the mode select
 * register, but that needs the RSA specific interrupt scheme).
 *
 * The ESP98 decodes its UART with a two-byte register stride and keeps
 * the Hayes ESP control block in a separate, fixed window.  The ESP is
 * programmed into its 16550 emulation mode with the external FIFOs and
 * automatic RTS/CTS flow control enabled, then handed to the 8250 core
 * like any other 16550A.
 *
 * The defaults match the DIP switch positions documented for these
 * boards (RSA-98III at 0x50e0, ESP98 at 0x18b0, both on IRQ 5) and can
 * be overridden with module parameters.
 */

#include <linux/init.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/serial_8250.h>
#include <linux/serial_reg.h>

/* RSA-98III: RSA control registers below the UART. */
#define RSA98_UART_OFFSET	8
#define RSA98_WINDOW_SIZE	16
#define RSA98_CLOCK		(SERIAL_RSA_BAUD_BASE * 16)

#define RSA98_MSR		0	/* mode select */
#define RSA98_FRR		2	/* FIFO reset (write) */
#define RSA98_SRR		2	/* status read */
#define RSA98_MSR_FIFO		0x04	/* enable the external FIFO */
#define RSA98_SRR_ID		0x36	/* board signature bits */

/* ESP98: UART and ESP control windows. */
#define ESP98_CLOCK		(1843200 * 4)
#define ESP98_CTRL		0xc0d0
#define ESP98_CMD1		(ESP98_CTRL + 0x400)
#define ESP98_CMD2		(ESP98_CTRL + 0x500)

#define ESP98_CMD_GETTEST	0x01
#define ESP98_CMD_GETDIPS	0x02
#define ESP98_CMD_SETFLOW	0x08
#define ESP98_CMD_SETRXFLOW	0x0a
#define ESP98_CMD_SETMODE	0x10

#define ESP98_MODE_16550	0x02	/* emulate a 16550 FIFO */
#define ESP98_MODE_RTS		0x04	/* automatic RTS/CTS */

#define ESP98_FLOW_RTS		0x04
#define ESP98_FLOW_CTS		0x10

#define ESP98_RX_HIGH		768
#define ESP98_RX_LOW		512

static unsigned int rsa98_io = 0x50e0;
static int rsa98_irq = 5;
module_param_hw(rsa98_io, uint, ioport, 0444);
module_param_hw(rsa98_irq, int, irq, 0444);

static unsigned int esp98_io = 0x18b0;
static int esp98_irq = 5;
module_param_hw(esp98_io, uint, ioport, 0444);
module_param_hw(esp98_irq, int, irq, 0444);

static struct platform_device *pc98_cbus_serial_device;
static int rsa98_line = -1;
static int esp98_line = -1;

static bool __init rsa98_scratch_ok(unsigned int base)
{
	outb(0x5a, base + RSA98_UART_OFFSET + UART_SCR);
	if (inb(base + RSA98_UART_OFFSET + UART_SCR) != 0x5a)
		return false;
	outb(0xa5, base + RSA98_UART_OFFSET + UART_SCR);
	return inb(base + RSA98_UART_OFFSET + UART_SCR) == 0xa5;
}

static int __init rsa98_prepare(struct uart_8250_port *up)
{
	unsigned int base = rsa98_io;
	bool present;

	if (!base || rsa98_irq <= 0)
		return -EINVAL;

	if (!request_region(base, RSA98_WINDOW_SIZE, "rsa98"))
		return -EBUSY;

	present = rsa98_scratch_ok(base);

	if (present) {
		/*
		 * Only an RSA board answers with the status signature in
		 * the control window once the external FIFO is on.
		 */
		outb(RSA98_MSR_FIFO, base + RSA98_MSR);
		outb(0, base + RSA98_FRR);
		present = (inb(base + RSA98_SRR) & RSA98_SRR_ID) ==
			  RSA98_SRR_ID;

		/* Back to the power-on 16550 compatible mode. */
		outb(0, base + RSA98_MSR);
	}

	release_region(base, RSA98_WINDOW_SIZE);

	if (!present)
		return -ENODEV;

	memset(up, 0, sizeof(*up));
	up->port.type = PORT_16550A;
	up->port.iotype = UPIO_PORT;
	up->port.iobase = base + RSA98_UART_OFFSET;
	up->port.uartclk = RSA98_CLOCK;
	up->port.irq = rsa98_irq;
	up->port.flags = UPF_FIXED_TYPE | UPF_FIXED_PORT | UPF_SHARE_IRQ;
	up->port.dev = &pc98_cbus_serial_device->dev;
	return 0;
}

static bool __init esp98_scratch_ok(unsigned int base)
{
	unsigned int scr = base + (UART_SCR << 1);

	outb(0x5a, scr);
	if (inb(scr) != 0x5a)
		return false;
	outb(0xa5, scr);
	return inb(scr) == 0xa5;
}

static int __init esp98_prepare(struct uart_8250_port *up)
{
	static const u8 com_port[4] = { 0x00, 0xb0, 0xb1, 0x00 };
	unsigned int base = esp98_io;
	int ret = -EBUSY;
	u8 dips, val;

	if (!base || esp98_irq <= 0)
		return -EINVAL;

	if (!request_region(base, 16, "esp98"))
		return -EBUSY;
	if (!request_region(ESP98_CTRL, 1, "esp98"))
		goto out_uart;
	if (!request_region(ESP98_CMD1, 1, "esp98"))
		goto out_ctrl;
	if (!request_region(ESP98_CMD2, 1, "esp98"))
		goto out_cmd1;

	ret = -ENODEV;
	if ((inb(ESP98_CTRL) & 0xf3) == 0)
		goto out;

	/* The DIP switches say which serial port the ESP serves. */
	outb(ESP98_CMD_GETDIPS, ESP98_CMD1);
	dips = inb(ESP98_CMD1);
	if ((base & 0xff) != com_port[dips & 0x03])
		goto out;

	/* Only revision 2.0 and later understands the commands below. */
	outb(ESP98_CMD_GETTEST, ESP98_CMD1);
	(void)inb(ESP98_CMD1);
	val = inb(ESP98_CMD2);
	if ((val & 0x70) < 0x20)
		goto out;

	/* And the board must be strapped to emulate a 16550. */
	if (!(dips & 0x80))
		goto out;

	if (!esp98_scratch_ok(base))
		goto out;

	/* 16550 emulation with the external FIFOs and automatic flow. */
	outb(ESP98_CMD_SETMODE, ESP98_CMD1);
	outb(ESP98_MODE_16550 | ESP98_MODE_RTS, ESP98_CMD2);
	outb(ESP98_CMD_SETFLOW, ESP98_CMD1);
	outb(ESP98_FLOW_RTS, ESP98_CMD2);
	outb(ESP98_FLOW_CTS, ESP98_CMD2);
	outb(ESP98_CMD_SETRXFLOW, ESP98_CMD1);
	outb(ESP98_RX_HIGH >> 8, ESP98_CMD2);
	outb(ESP98_RX_HIGH & 0xff, ESP98_CMD2);
	outb(ESP98_RX_LOW >> 8, ESP98_CMD2);
	outb(ESP98_RX_LOW & 0xff, ESP98_CMD2);

	ret = 0;
out:
	release_region(ESP98_CMD2, 1);
out_cmd1:
	release_region(ESP98_CMD1, 1);
out_ctrl:
	release_region(ESP98_CTRL, 1);
out_uart:
	release_region(base, 16);
	if (ret)
		return ret;

	memset(up, 0, sizeof(*up));
	up->port.type = PORT_16550A;
	up->port.iotype = UPIO_PORT;
	up->port.iobase = base;
	up->port.regshift = 1;
	up->port.uartclk = ESP98_CLOCK;
	up->port.irq = esp98_irq;
	up->port.flags = UPF_FIXED_TYPE | UPF_FIXED_PORT | UPF_SHARE_IRQ;
	up->port.dev = &pc98_cbus_serial_device->dev;
	return 0;
}

static int __init pc98_cbus_serial_init(void)
{
	struct uart_8250_port up;
	int found = 0;

	pc98_cbus_serial_device =
		platform_device_register_simple("pc98-cbus-serial", -1,
						NULL, 0);
	if (IS_ERR(pc98_cbus_serial_device))
		return PTR_ERR(pc98_cbus_serial_device);

	if (!rsa98_prepare(&up)) {
		rsa98_line = serial8250_register_8250_port(&up);
		if (rsa98_line < 0) {
			rsa98_line = -1;
			pr_warn("rsa98: failed to register the port\n");
		} else {
			found++;
		}
	}

	if (!esp98_prepare(&up)) {
		esp98_line = serial8250_register_8250_port(&up);
		if (esp98_line < 0) {
			esp98_line = -1;
			pr_warn("esp98: failed to register the port\n");
		} else {
			found++;
		}
	}

	if (!found) {
		platform_device_unregister(pc98_cbus_serial_device);
		pc98_cbus_serial_device = NULL;
		return -ENODEV;
	}

	return 0;
}

static void __exit pc98_cbus_serial_exit(void)
{
	if (esp98_line >= 0)
		serial8250_unregister_port(esp98_line);
	if (rsa98_line >= 0)
		serial8250_unregister_port(rsa98_line);

	platform_device_unregister(pc98_cbus_serial_device);
}

module_init(pc98_cbus_serial_init);
module_exit(pc98_cbus_serial_exit);

MODULE_DESCRIPTION("PC-98 C-Bus 16550 serial cards (RSA-98III, ESP98)");
MODULE_LICENSE("GPL");
