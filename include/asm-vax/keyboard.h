/*
 *  linux/include/asm-vax/keyboard.h
 *
 *  Created 3 Nov 1996 by Geert Uytterhoeven
 *  mods atp July 1999 for vax.
 */

/*
 *  This file contains the VAX architecture specific keyboard definitions
 */

#ifndef _VAX_KEYBOARD_H
#define _VAX_KEYBOARD_H

/* FIXME: LK201 defs */
#ifdef __KERNEL__

#define KEYBOARD_IRQ			1
#define DISABLE_KBD_DURING_INTERRUPTS	0

extern int pckbd_setkeycode(unsigned int scancode, unsigned int keycode);
extern int pckbd_getkeycode(unsigned int scancode);
extern int pckbd_translate(unsigned char scancode, unsigned char *keycode,
			   char raw_mode);
extern char pckbd_unexpected_up(unsigned char keycode);
extern void pckbd_leds(unsigned char leds);
extern void pckbd_init_hw(void);
extern unsigned char pckbd_sysrq_xlate[128];

#define kbd_setkeycode		pckbd_setkeycode
#define kbd_getkeycode		pckbd_getkeycode
#define kbd_translate		pckbd_translate
#define kbd_unexpected_up	pckbd_unexpected_up
#define kbd_leds		pckbd_leds
#define kbd_init_hw		pckbd_init_hw
#define kbd_sysrq_xlate		pckbd_sysrq_xlate

#define INIT_KBD

#define SYSRQ_KEY 0x54

#endif /* __KERNEL__ */

#endif 
