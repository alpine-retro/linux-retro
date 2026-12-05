// SPDX-License-Identifier: GPL-2.0
/*
 * Xbox TV encoder SMBus helpers.
 *
 * The original xbox-linux driver attached i2c_clients to the i2c-xbox
 * adapter.  Modern kernels have no attach_adapter; xboxfb owns the
 * adapter and talks to the encoder directly with SMBus transactions.
 *
 * Copyright (c) 2003-2005 Oliver Schwartz <Oliver.Schwartz@gmx.de>
 */

#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/xbox.h>

#include "encoder-i2c.h"

#define CONEXANT_ADDRESS	0x45
#define FOCUS_ADDRESS		0x6a
#define XCALIBUR_ADDRESS	0x70
#define EEPROM_ADDRESS		0x54
#define PIC_ADDRESS		0x10

#define XBOX_TV_I2C_DELAY_US	500

static struct i2c_adapter *tv_adapter(void)
{
	return xbox_smbus_adapter;
}

static int tv_smbus_xfer(u8 addr, char read_write, u8 command, int size,
			 union i2c_smbus_data *data)
{
	if (!tv_adapter())
		return -ENODEV;

	udelay(XBOX_TV_I2C_DELAY_US);
	return i2c_smbus_xfer(tv_adapter(), addr, 0, read_write, command,
			      size, data);
}

static int tv_read_byte(u8 addr, u8 command)
{
	union i2c_smbus_data data;
	int ret;

	ret = tv_smbus_xfer(addr, I2C_SMBUS_READ, command,
			    I2C_SMBUS_BYTE_DATA, &data);
	return ret < 0 ? ret : data.byte;
}

static int tv_write_byte(u8 addr, u8 command, u8 value)
{
	union i2c_smbus_data data;

	data.byte = value;
	return tv_smbus_xfer(addr, I2C_SMBUS_WRITE, command,
			     I2C_SMBUS_BYTE_DATA, &data);
}

int tv_i2c_init(void)
{
	if (!tv_adapter()) {
		pr_err("xboxfb: i2c-xbox adapter is not registered\n");
		return -ENODEV;
	}
	return 0;
}

void tv_i2c_exit(void)
{
}

int conexant_i2c_read_reg(unsigned char adr)
{
	return tv_read_byte(CONEXANT_ADDRESS, adr);
}

int conexant_i2c_write_reg(unsigned char adr, unsigned char value)
{
	return tv_write_byte(CONEXANT_ADDRESS, adr, value);
}

int focus_i2c_read_reg(unsigned char adr)
{
	return tv_read_byte(FOCUS_ADDRESS, adr);
}

int focus_i2c_write_reg(unsigned char adr, unsigned char value)
{
	return tv_write_byte(FOCUS_ADDRESS, adr, value);
}

int xcalibur_i2c_read_reg(unsigned char adr)
{
	return tv_read_byte(XCALIBUR_ADDRESS, adr);
}

int xcalibur_i2c_read_block(unsigned char adr, unsigned char *data, int len)
{
	union i2c_smbus_data block;
	int ret;

	if (len < 0 || len > I2C_SMBUS_BLOCK_MAX)
		return -EINVAL;
	ret = tv_smbus_xfer(XCALIBUR_ADDRESS, I2C_SMBUS_READ, adr,
			    I2C_SMBUS_I2C_BLOCK_DATA, &block);
	if (ret < 0)
		return ret;
	if (block.block[0] < len)
		return -EIO;
	memcpy(data, &block.block[1], len);
	return 0;
}

int xcalibur_i2c_write_block(unsigned char adr, unsigned char *data, int len)
{
	union i2c_smbus_data block;

	if (len < 0 || len > I2C_SMBUS_BLOCK_MAX)
		return -EINVAL;
	block.block[0] = len;
	memcpy(&block.block[1], data, len);
	return tv_smbus_xfer(XCALIBUR_ADDRESS, I2C_SMBUS_WRITE, adr,
			     I2C_SMBUS_I2C_BLOCK_DATA, &block);
}

unsigned char pic_i2c_read_reg(unsigned char adr)
{
	int ret = tv_read_byte(PIC_ADDRESS, adr);

	return ret < 0 ? 0 : ret;
}

unsigned char eeprom_i2c_read(unsigned char adr)
{
	int ret = tv_read_byte(EEPROM_ADDRESS, adr);

	return ret < 0 ? 0 : ret;
}
