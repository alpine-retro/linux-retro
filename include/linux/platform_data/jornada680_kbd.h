/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __PLATFORM_DATA_JORNADA680_KBD_H
#define __PLATFORM_DATA_JORNADA680_KBD_H

/* Keymap is an array of KEY_* values, one per scancode. */
struct jornada680_kbd_pdata {
	const unsigned short *keymap;
	unsigned int keymap_size;
};

#endif
