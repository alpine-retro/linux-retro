# SPDX-License-Identifier: GPL-2.0
obj-$(CONFIG_FB_XBOX) += xboxfb.o

xboxfb-y := fbdev.o nv_driver.o riva_hw.o encoder.o encoder-i2c.o \
	    conexant.o focus.o xcalibur.o

# The TV encoder math uses x87; these files run inside kernel_fpu_begin().
CFLAGS_conexant.o := -mhard-float
CFLAGS_focus.o := -mhard-float
