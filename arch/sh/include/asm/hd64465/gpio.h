/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * HD64465 GPIO support — from the historical linux-hpc tree:
 * Copyright (C) 2000 PocketPenguins Inc.
 * Author: Greg Banks <gbanks@pocketpenguins.com>
 */

#ifndef _ASM_SH_HD64465_GPIO_H
#define _ASM_SH_HD64465_GPIO_H

/* Port/pin number, e.g. HD64465_GPIO_PORTPIN('A', 5) */
#define HD64465_GPIO_PORTPIN(port, pin)	((((port) - 'A') << 3) | (pin))

#define HD64465_GPIO_FUNCTION2	0
#define HD64465_GPIO_OUT	1
#define HD64465_GPIO_IN_PULLUP	2
#define HD64465_GPIO_IN		3

void hd64465_gpio_configure(int portpin, int direction);
void hd64465_gpio_set_pin(int portpin, unsigned int value);
unsigned int hd64465_gpio_get_pin(int portpin);
void hd64465_gpio_set_port(int port, unsigned int value);
unsigned int hd64465_gpio_get_port(int port);

#define HD64465_GPIO_FALLING	0
#define HD64465_GPIO_RISING	1

void hd64465_gpio_register_irq(int portpin, int mode,
			       void (*handler)(int portpin, void *dev), void *dev);
void hd64465_gpio_unregister_irq(int portpin);

#endif /* _ASM_SH_HD64465_GPIO_H */
