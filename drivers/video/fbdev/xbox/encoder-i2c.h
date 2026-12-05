/* SPDX-License-Identifier: GPL-2.0 */
#ifndef ENCODER_I2C_H
#define ENCODER_I2C_H

int tv_i2c_init(void);
void tv_i2c_exit(void);
int conexant_i2c_read_reg(unsigned char adr);
int conexant_i2c_write_reg(unsigned char adr, unsigned char value);
int focus_i2c_read_reg(unsigned char adr);
int focus_i2c_write_reg(unsigned char adr, unsigned char value);
int xcalibur_i2c_read_reg(unsigned char adr);
int xcalibur_i2c_read_block(unsigned char adr, unsigned char *data, int len);
int xcalibur_i2c_write_block(unsigned char adr, unsigned char *data, int len);
unsigned char pic_i2c_read_reg(unsigned char adr);
unsigned char eeprom_i2c_read(unsigned char adr);

#endif
