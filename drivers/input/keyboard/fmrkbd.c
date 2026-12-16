// SPDX-License-Identifier: GPL-2.0
/*
 * Keyboard driver for the Fujitsu FMR-60/70/80.
 *
 * The keyboard controller is a small register set at 0x600-0x604:
 *
 *	0x600	data	read: the next byte, and reading it is the acknowledge
 *			(it clears the status bit and drops IRQ1)
 *	0x602	status	read: bit 0 set means a byte is waiting
 *	0x604	control	write: bit 0 enables IRQ1, read: bit 0 pending
 *
 * There is no reset, no self test and no command/argument protocol: every
 * write apart from the interrupt enable is ignored by the machine, so this
 * driver never talks to the controller and only reads from it.
 *
 * Every keystroke arrives as two bytes, one per interrupt, about one frame
 * (~18 ms) apart:
 *
 *	0xa0 | ctrl << 3 | shift << 2	make, followed by the scan code
 *	0xb0				break, followed by the scan code
 *
 * The scan code is always below 0x80, which is what separates it from a
 * prefix byte.  The modifier bits in the prefix are informational: the
 * ctrl, shift and kana keys report themselves as ordinary keys, so the VT
 * keymap tracks their state and this driver must not inject extra modifier
 * events from the prefix.  The controller repeats a key by sending the make
 * pair again, which is reported as an autorepeat event.
 *
 * The scan code table is not a PC set: only the digit row and the 'A'..'L'
 * row match PC set 1, the top letter row is one code higher and the bottom
 * row two codes lower.  The punctuation keys are the emulator's
 * approximation of a JIS layout, so a few of them (0x28, 0x52, the kana and
 * the Japanese conversion keys) can only be mapped approximately; those
 * choices are commented in the table.
 */

#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/module.h>

#define FMRKBD_DATA		0x600
#define FMRKBD_STATUS		0x602
#define FMRKBD_CONTROL		0x604

#define FMRKBD_ST_READY		0x01
#define FMRKBD_INT_ENABLE	0x01

#define FMRKBD_IRQ		1

#define FMRKBD_PREFIX		0x80
#define FMRKBD_PREFIX_BREAK	0x10
#define FMRKBD_DRAIN_LIMIT	64

static struct input_dev *fmrkbd_dev;
static DEFINE_SPINLOCK(fmrkbd_lock);

/* Set while a prefix byte is waiting for its scan code. */
static u8 fmrkbd_prefix;

/*
 * Scan code to Linux keycode.  Unmapped entries stay KEY_RESERVED: the
 * emulated controller has no key for them, and 0x6b-0x6d come from host
 * codes the emulator never defines, so their identity is unknown.
 */
static unsigned short fmrkbd_keymap[128] = {
	[0x01] = KEY_ESC,
	[0x02] = KEY_1, [0x03] = KEY_2, [0x04] = KEY_3,
	[0x05] = KEY_4, [0x06] = KEY_5, [0x07] = KEY_6,
	[0x08] = KEY_7, [0x09] = KEY_8, [0x0a] = KEY_9,
	[0x0b] = KEY_0,
	[0x0c] = KEY_MINUS,
	[0x0d] = KEY_APOSTROPHE,
	[0x0e] = KEY_BACKSLASH,
	[0x0f] = KEY_BACKSPACE,
	[0x10] = KEY_TAB,
	[0x11] = KEY_Q, [0x12] = KEY_W, [0x13] = KEY_E,
	[0x14] = KEY_R, [0x15] = KEY_T, [0x16] = KEY_Y,
	[0x17] = KEY_U, [0x18] = KEY_I, [0x19] = KEY_O,
	[0x1a] = KEY_P,
	[0x1c] = KEY_LEFTBRACE,
	[0x1d] = KEY_ENTER,
	[0x1e] = KEY_A, [0x1f] = KEY_S, [0x20] = KEY_D,
	[0x21] = KEY_F, [0x22] = KEY_G, [0x23] = KEY_H,
	[0x24] = KEY_J, [0x25] = KEY_K, [0x26] = KEY_L,
	[0x27] = KEY_EQUAL,
	[0x28] = KEY_SEMICOLON,	/* also what the emulator sends for '`' */
	[0x29] = KEY_RIGHTBRACE,
	[0x2a] = KEY_Z, [0x2b] = KEY_X, [0x2c] = KEY_C,
	[0x2d] = KEY_V, [0x2e] = KEY_B, [0x2f] = KEY_N,
	[0x30] = KEY_M,
	[0x31] = KEY_COMMA,
	[0x32] = KEY_DOT,
	[0x33] = KEY_SLASH,
	[0x34] = KEY_102ND,
	[0x35] = KEY_SPACE,
	[0x36] = KEY_KPASTERISK,
	[0x37] = KEY_KPSLASH,
	[0x38] = KEY_KPPLUS,
	[0x39] = KEY_KPMINUS,
	[0x3a] = KEY_KP7, [0x3b] = KEY_KP8, [0x3c] = KEY_KP9,
	[0x3e] = KEY_KP4, [0x3f] = KEY_KP5, [0x40] = KEY_KP6,
	[0x42] = KEY_KP1, [0x43] = KEY_KP2, [0x44] = KEY_KP3,
	[0x46] = KEY_KP0,
	[0x47] = KEY_KPDOT,
	[0x48] = KEY_INSERT,
	[0x4b] = KEY_DELETE,
	[0x4d] = KEY_UP,
	[0x4e] = KEY_HOME,
	[0x4f] = KEY_LEFT,
	[0x50] = KEY_DOWN,
	[0x51] = KEY_RIGHT,
	[0x52] = KEY_LEFTCTRL,	/* also what the emulator sends for kana */
	[0x53] = KEY_LEFTSHIFT,
	[0x55] = KEY_CAPSLOCK,
	[0x57] = KEY_MUHENKAN,
	[0x58] = KEY_HENKAN,
	[0x5d] = KEY_F1, [0x5e] = KEY_F2, [0x5f] = KEY_F3,
	[0x60] = KEY_F4, [0x61] = KEY_F5, [0x62] = KEY_F6,
	[0x63] = KEY_F7, [0x64] = KEY_F8, [0x65] = KEY_F9,
	[0x66] = KEY_F10,
	[0x6e] = KEY_PAGEUP,	/* labelled the previous line */
	[0x70] = KEY_PAGEDOWN,	/* labelled the next line */
	[0x71] = KEY_KATAKANA,
	[0x72] = KEY_F11,	/* labelled the previous page */
	[0x73] = KEY_F12,	/* labelled the next page */
	[0x7c] = KEY_PAUSE,
	[0x7d] = KEY_SCROLLLOCK,
};

/*
 * Feed one byte to the state machine.  Returns true when a key event was
 * reported, so the caller knows whether input_sync() is needed.
 */
static bool fmrkbd_byte(u8 byte)
{
	unsigned short key;

	if (byte & FMRKBD_PREFIX) {
		fmrkbd_prefix = byte;
		return false;
	}

	key = fmrkbd_keymap[byte & 0x7f];
	if (!key) {
		fmrkbd_prefix = 0;
		return false;
	}

	if (fmrkbd_prefix & FMRKBD_PREFIX_BREAK) {
		input_report_key(fmrkbd_dev, key, 0);
	} else if (test_bit(key, fmrkbd_dev->key)) {
		/* A repeated make pair is the keyboard's hardware repeat. */
		input_event(fmrkbd_dev, EV_KEY, key, 2);
	} else {
		input_report_key(fmrkbd_dev, key, 1);
	}

	fmrkbd_prefix = 0;

	return true;
}

static irqreturn_t fmrkbd_interrupt(int irq, void *dev_id)
{
	bool reported = false;
	bool consumed = false;
	unsigned long flags;
	int count;

	/*
	 * Reading the data port acknowledges the byte and drops the interrupt
	 * line, so the loop has to stop as soon as the status bit clears: the
	 * next byte of the pair only shows up on the next frame.
	 */
	spin_lock_irqsave(&fmrkbd_lock, flags);
	for (count = 0; count < FMRKBD_DRAIN_LIMIT; count++) {
		if (!(inb(FMRKBD_STATUS) & FMRKBD_ST_READY))
			break;
		consumed = true;
		if (fmrkbd_byte(inb(FMRKBD_DATA)))
			reported = true;
	}
	if (reported)
		input_sync(fmrkbd_dev);
	spin_unlock_irqrestore(&fmrkbd_lock, flags);

	return consumed ? IRQ_HANDLED : IRQ_NONE;
}

static int __init fmrkbd_init(void)
{
	unsigned short key;
	int error;

	if (!request_region(FMRKBD_DATA, 1, "fmrkbd") ||
	    !request_region(FMRKBD_STATUS, 1, "fmrkbd") ||
	    !request_region(FMRKBD_CONTROL, 1, "fmrkbd")) {
		error = -EBUSY;
		goto err_region;
	}

	fmrkbd_dev = input_allocate_device();
	if (!fmrkbd_dev) {
		error = -ENOMEM;
		goto err_region;
	}

	fmrkbd_dev->name = "Fujitsu FMR keyboard";
	fmrkbd_dev->phys = "fmrkbd/input0";
	fmrkbd_dev->id.bustype = BUS_HOST;
	fmrkbd_dev->keycode = fmrkbd_keymap;
	fmrkbd_dev->keycodesize = sizeof(fmrkbd_keymap[0]);
	fmrkbd_dev->keycodemax = ARRAY_SIZE(fmrkbd_keymap);

	__set_bit(EV_KEY, fmrkbd_dev->evbit);
	__set_bit(EV_REP, fmrkbd_dev->evbit);
	for (key = 0; key < ARRAY_SIZE(fmrkbd_keymap); key++) {
		if (fmrkbd_keymap[key])
			__set_bit(fmrkbd_keymap[key], fmrkbd_dev->keybit);
	}
	__clear_bit(KEY_RESERVED, fmrkbd_dev->keybit);

	error = input_register_device(fmrkbd_dev);
	if (error)
		goto err_free_input;

	error = request_irq(FMRKBD_IRQ, fmrkbd_interrupt, 0, "fmrkbd", NULL);
	if (error)
		goto err_unregister_input;

	/* Last: from here on the controller can interrupt at any time. */
	outb(FMRKBD_INT_ENABLE, FMRKBD_CONTROL);

	return 0;

err_unregister_input:
	input_unregister_device(fmrkbd_dev);
	return error;

err_free_input:
	input_free_device(fmrkbd_dev);
err_region:
	release_region(FMRKBD_CONTROL, 1);
	release_region(FMRKBD_STATUS, 1);
	release_region(FMRKBD_DATA, 1);
	return error;
}

static void __exit fmrkbd_exit(void)
{
	outb(0, FMRKBD_CONTROL);
	free_irq(FMRKBD_IRQ, NULL);
	input_unregister_device(fmrkbd_dev);
	release_region(FMRKBD_CONTROL, 1);
	release_region(FMRKBD_STATUS, 1);
	release_region(FMRKBD_DATA, 1);
}

module_init(fmrkbd_init);
module_exit(fmrkbd_exit);

MODULE_DESCRIPTION("Fujitsu FMR keyboard driver");
MODULE_LICENSE("GPL");
