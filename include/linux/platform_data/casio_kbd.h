/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __PLATFORM_DATA_CASIO_KBD_H
#define __PLATFORM_DATA_CASIO_KBD_H

struct casio_kbd_pdata {
	const unsigned short *keymap;	/* 72 entries, KEY_* codes */
	unsigned int keymap_size;
};

#endif
