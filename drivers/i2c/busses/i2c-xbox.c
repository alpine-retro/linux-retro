// SPDX-License-Identifier: GPL-2.0
/*
 * SMBus interface of the original Microsoft Xbox.
 *
 * The MCPX SMBus controller is not an nForce2-compatible PCI SMBus
 * block: it exposes a small set of 16-bit I/O registers at 0xc000 and
 * shares them with the SMC.  This driver only registers an i2c adapter
 * with .smbus_xfer; it deliberately does not instantiate i2c clients.
 * The only in-tree consumer is the Xbox framebuffer's TV encoder.
 *
 * Copyright (c) 1999-2002 Edgar Hucek <hostmaster@ed-soft.at>
 *
 * Based on the original i2c-xbox driver in the xbox-linux 2.6.16
 * patch.
 */

#include <linux/delay.h>
#include <linux/export.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/xbox.h>

#define XBOX_SMB_IOSIZE		0x10

/* Status bits in the 16-bit global status register. */
#define GS_ABRT_STS		BIT(0)
#define GS_COL_STS		BIT(1)
#define GS_PRERR_STS		BIT(2)
#define GS_HST_STS		BIT(3)
#define GS_IRQ_ON		BIT(4)
#define GS_HCYC_STS		BIT(4)
#define GS_TO_STS		BIT(5)
#define GS_SMB_STS		BIT(11)

#define GS_CLEAR_STS		(GS_ABRT_STS | GS_COL_STS | GS_PRERR_STS | \
				 GS_HCYC_STS | GS_TO_STS)

/* Global enable register bits. */
#define SMB_GCTL_HOST_START	BIT(3)
#define SMB_GCTL_HOST_INTERRUPT	BIT(4)
#define SMB_GCTL_ABORT		BIT(5)
#define SMB_GCTL_SNOOP		BIT(8)
#define SMB_GCTL_SLAVE_INTERRUPT BIT(9)
#define SMB_GCTL_ALERT_INTERRUPT BIT(10)

#define GE_CYC_TYPE_MASK	7
#define GE_HOST_STC		BIT(3)
#define GE_ABORT		BIT(5)

#define XBOX_SMB_MAX_TIMEOUT	500

/* Protocol values written to the global enable register. */
#define XBOX_QUICK		0
#define XBOX_BYTE		1
#define XBOX_BYTE_DATA		2
#define XBOX_WORD_DATA		3

static struct i2c_adapter xbox_smbus_adap = {
	.owner		= THIS_MODULE,
	.name		= "Xbox SMC SMBus",
};

struct i2c_adapter *xbox_smbus_adapter;
EXPORT_SYMBOL_GPL(xbox_smbus_adapter);

static void xbox_smbus_abort(void)
{
	pr_debug("i2c-xbox: aborting stuck transaction\n");
	outw(inw(XBOX_SMB_GLOBAL_ENABLE) | GE_ABORT,
	     XBOX_SMB_GLOBAL_ENABLE);
	udelay(100);
	outw(GS_CLEAR_STS, XBOX_SMB_HOST_STATUS);
}

static int xbox_smbus_transaction(void)
{
	u16 status;
	int timeout = 0;

	/* Wait for a previous host transaction to leave the busy state. */
	status = inw(XBOX_SMB_HOST_STATUS);
	if (status & (GS_HST_STS | GS_SMB_STS)) {
		do {
			udelay(100);
			status = inw(XBOX_SMB_HOST_STATUS);
		} while ((status & (GS_HST_STS | GS_SMB_STS)) &&
			 timeout++ < XBOX_SMB_MAX_TIMEOUT);

		if (timeout >= XBOX_SMB_MAX_TIMEOUT) {
			pr_warn("i2c-xbox: bus busy timeout (status 0x%04x)\n",
				status);
			xbox_smbus_abort();
			return -ETIMEDOUT;
		}
		timeout = 0;
	}

	/* Start the transaction. */
	outw(inw(XBOX_SMB_GLOBAL_ENABLE) | GE_HOST_STC,
	     XBOX_SMB_GLOBAL_ENABLE);

	status = inw(XBOX_SMB_HOST_STATUS);
	while ((status & GS_HST_STS) && timeout++ < XBOX_SMB_MAX_TIMEOUT) {
		udelay(100);
		status = inw(XBOX_SMB_HOST_STATUS);
	}

	if (timeout >= XBOX_SMB_MAX_TIMEOUT) {
		pr_warn("i2c-xbox: completion timeout (status 0x%04x)\n",
			status);
		xbox_smbus_abort();
		return -ETIMEDOUT;
	}

	if (status & (GS_PRERR_STS | GS_COL_STS | GS_TO_STS)) {
		pr_debug("i2c-xbox: transaction failed (status 0x%04x)\n",
			 status);
		outw(GS_CLEAR_STS, XBOX_SMB_HOST_STATUS);
		return -EIO;
	}

	outw(GS_CLEAR_STS, XBOX_SMB_HOST_STATUS);
	return 0;
}

static int xbox_smbus_xfer(struct i2c_adapter *adap, u16 addr,
			   unsigned short flags, char read_write,
			   u8 command, int size,
			   union i2c_smbus_data *data)
{
	int protocol;
	int ret;

	(void)adap;

	if (flags & I2C_M_TEN)
		return -EOPNOTSUPP;

	switch (size) {
	case I2C_SMBUS_QUICK:
		protocol = XBOX_QUICK;
		break;
	case I2C_SMBUS_BYTE:
		protocol = XBOX_BYTE;
		if (read_write == I2C_SMBUS_WRITE)
			outb(command, XBOX_SMB_HOST_COMMAND);
		break;
	case I2C_SMBUS_BYTE_DATA:
		protocol = XBOX_BYTE_DATA;
		outb(command, XBOX_SMB_HOST_COMMAND);
		if (read_write == I2C_SMBUS_WRITE)
			outw(data->byte, XBOX_SMB_HOST_DATA);
		break;
	case I2C_SMBUS_WORD_DATA:
		protocol = XBOX_WORD_DATA;
		outb(command, XBOX_SMB_HOST_COMMAND);
		if (read_write == I2C_SMBUS_WRITE)
			outw(data->word, XBOX_SMB_HOST_DATA);
		break;
	default:
		return -EOPNOTSUPP;
	}

	outw((addr & 0x7f) << 1 | (read_write == I2C_SMBUS_READ ? 1 : 0),
	     XBOX_SMB_HOST_ADDRESS);

	outw(protocol & GE_CYC_TYPE_MASK, XBOX_SMB_GLOBAL_ENABLE);

	ret = xbox_smbus_transaction();
	if (ret)
		return ret;

	if (read_write == I2C_SMBUS_WRITE || size == I2C_SMBUS_QUICK)
		return 0;

	switch (size) {
	case I2C_SMBUS_BYTE:
	case I2C_SMBUS_BYTE_DATA:
		data->byte = inw(XBOX_SMB_HOST_DATA);
		break;
	case I2C_SMBUS_WORD_DATA:
		data->word = inw(XBOX_SMB_HOST_DATA);
		break;
	default:
		return -EOPNOTSUPP;
	}

	return 0;
}

static u32 xbox_smbus_func(struct i2c_adapter *adap)
{
	(void)adap;
	return I2C_FUNC_SMBUS_QUICK | I2C_FUNC_SMBUS_BYTE |
	       I2C_FUNC_SMBUS_BYTE_DATA | I2C_FUNC_SMBUS_WORD_DATA;
}

static const struct i2c_algorithm xbox_smbus_algorithm = {
	.smbus_xfer	= xbox_smbus_xfer,
	.functionality	= xbox_smbus_func,
};

static int __init xbox_smbus_init(void)
{
	int ret;

	if (!machine_is_xbox())
		return 0;

	if (!request_region(XBOX_SMB_IO_BASE, XBOX_SMB_IOSIZE, "i2c-xbox")) {
		pr_err("i2c-xbox: I/O region 0x%x is busy\n",
		       XBOX_SMB_IO_BASE);
		return -EBUSY;
	}

	xbox_smbus_adap.algo = &xbox_smbus_algorithm;
	ret = i2c_add_adapter(&xbox_smbus_adap);
	if (ret) {
		pr_err("i2c-xbox: failed to register adapter: %d\n", ret);
		release_region(XBOX_SMB_IO_BASE, XBOX_SMB_IOSIZE);
		return ret;
	}

	xbox_smbus_adapter = &xbox_smbus_adap;
	pr_info("i2c-xbox: SMBus adapter registered\n");
	return 0;
}
/*
 * Register before PCI drivers probe: xboxfb looks up xbox_smbus_adapter
 * from its probe path and must not see a NULL pointer because of initcall
 * ordering.
 */
subsys_initcall(xbox_smbus_init);

MODULE_AUTHOR("Edgar Hucek <hostmaster@ed-soft.at>");
MODULE_DESCRIPTION("Xbox MCPX SMBus interface");
MODULE_LICENSE("GPL");
