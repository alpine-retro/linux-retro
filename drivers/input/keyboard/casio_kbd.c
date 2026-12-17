// SPDX-License-Identifier: GPL-2.0+
/*
 * Matrix keyboard driver for Casio Cassiopeia A-50/A-51/A-55V (FM-7403 ASIC).
 *
 * Based on the sh3-emu A-51 board documentation: the ASIC's register file
 * is at 0x10000000, keys are a 9x8 matrix with rows selected at 0xE4 and
 * active-low columns read at 0xE6.  Polling is used initially to avoid an
 * ASIC IRQ domain; the KEY interrupt (ASIC 0x028/0x02A/0x02C/0x02E,
 * mask bit 0x0004, vector 2) is a later optimization.
 *
 * Hardware-unverified; the default keymap is a best-effort mapping.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/platform_data/casio_kbd.h>

#define ASIC_ROWS	0xe4
#define ASIC_COLS	0xe6
#define ASIC_LOCK_STATUS 0xc2
#define ASIC_LOCK_LOW	0xc4
#define ASIC_LOCK_HIGH	0xc6
#define ASIC_LOCK_LOW_KEY  0x5467
#define ASIC_LOCK_HIGH_KEY 0x6946
#define ASIC_LOCK_OPEN	0x0006

#define CASIO_KEY_ROWS	9
#define CASIO_KEY_COLS	8
#define CASIO_KEY_COUNT	(CASIO_KEY_ROWS * CASIO_KEY_COLS)

/* Best-effort layout; override via platform data once real HW is measured. */
static const unsigned short casio_default_keymap[CASIO_KEY_COUNT] = {
	KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8,
	KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I,
	KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K,
	KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M, KEY_COMMA,
	KEY_TAB, KEY_CAPSLOCK, KEY_LEFTSHIFT, KEY_LEFTCTRL, KEY_SPACE,
	KEY_ENTER, KEY_BACKSPACE, KEY_ESC,
	KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8,
	KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_PAGEUP, KEY_PAGEDOWN,
	KEY_HOME, KEY_END,
	KEY_KATAKANA, KEY_HIRAGANA, KEY_HENKAN, KEY_MUHENKAN,
	KEY_GRAVE, KEY_MINUS, KEY_EQUAL, KEY_APOSTROPHE,
	KEY_0, KEY_9, KEY_SLASH, KEY_DOT, KEY_SEMICOLON, KEY_LEFTBRACE,
	KEY_RIGHTBRACE, KEY_BACKSLASH, KEY_INSERT, KEY_DELETE,
};

struct casio_kbd {
	void __iomem *asic;
	struct input_dev *input;
	unsigned short keymap[CASIO_KEY_COUNT];
	unsigned char old[CASIO_KEY_COUNT];
};

static void casio_kbd_poll(struct input_dev *input)
{
	struct casio_kbd *kbd = input_get_drvdata(input);
	unsigned int row, col;

	for (row = 0; row < CASIO_KEY_ROWS; row++) {
		unsigned short cols;

		/* Select one row (active low), then read the columns. */
		writew(~(1 << row), kbd->asic + ASIC_ROWS);
		cols = readw(kbd->asic + ASIC_COLS);

		for (col = 0; col < CASIO_KEY_COLS; col++) {
			int idx = row * CASIO_KEY_COLS + col;
			int pressed = !(cols & BIT(col));

			if (pressed != kbd->old[idx]) {
				input_report_key(input, kbd->keymap[idx], pressed);
				kbd->old[idx] = pressed;
			}
		}
	}

	/* Deselect all rows */
	writew(0xffff, kbd->asic + ASIC_ROWS);
	input_sync(input);
}

static int casio_kbd_probe(struct platform_device *pdev)
{
	struct casio_kbd_pdata *pdata = dev_get_platdata(&pdev->dev);
	struct resource *res;
	struct casio_kbd *kbd;
	struct input_dev *input;
	int i, ret;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -ENXIO;

	kbd = devm_kzalloc(&pdev->dev, sizeof(*kbd), GFP_KERNEL);
	input = devm_input_allocate_device(&pdev->dev);
	if (!kbd || !input)
		return -ENOMEM;

	kbd->asic = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (!kbd->asic)
		return -ENOMEM;

	if (pdata && pdata->keymap)
		memcpy(kbd->keymap, pdata->keymap,
		       min_t(int, pdata->keymap_size, CASIO_KEY_COUNT) *
		       sizeof(unsigned short));
	else
		memcpy(kbd->keymap, casio_default_keymap,
		       sizeof(kbd->keymap));

	/* Unlock the ASIC register file */
	writew(ASIC_LOCK_LOW_KEY, kbd->asic + ASIC_LOCK_LOW);
	writew(ASIC_LOCK_HIGH_KEY, kbd->asic + ASIC_LOCK_HIGH);

	kbd->input = input;
	input->name = "Cassiopeia keyboard";
	input->phys = "casiokbd/input0";
	input->id.bustype = BUS_HOST;
	input->keycode = kbd->keymap;
	input->keycodesize = sizeof(unsigned short);
	input->keycodemax = CASIO_KEY_COUNT;

	for (i = 0; i < CASIO_KEY_COUNT; i++)
		__set_bit(kbd->keymap[i], input->keybit);

	ret = input_setup_polling(input, casio_kbd_poll);
	if (ret)
		return ret;
	input_set_poll_interval(input, 20);
	input_set_drvdata(input, kbd);

	return input_register_device(input);
}

static struct platform_driver casio_kbd_driver = {
	.driver		= { .name = "casio-kbd" },
	.probe		= casio_kbd_probe,
};
module_platform_driver(casio_kbd_driver);

MODULE_AUTHOR("sh3-emu hardware docs; port by CodeBuddy");
MODULE_DESCRIPTION("Casio Cassiopeia A-50/A-51/A-55V matrix keyboard");
MODULE_LICENSE("GPL");
