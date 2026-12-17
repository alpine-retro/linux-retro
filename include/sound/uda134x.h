/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __SOUND_UDA134X_H
#define __SOUND_UDA134X_H

/* GPIO bit-banged L3 interface, used on the iPAQ H3600. */
struct uda134x_platdata {
	int gpio_data;
	int gpio_clock;
	int gpio_mode;
};

#endif /* __SOUND_UDA134X_H */
