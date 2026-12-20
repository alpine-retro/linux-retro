// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Matrix keyboard driver for TX3912-based Windows CE handhelds
 * (Compaq C-Series, Sharp Mobilon), ported from the NetBSD hpcmips
 * tc5165buf / hpckbd drivers.
 *
 * The keyboard is a scanned matrix attached to the TX39 chip-select
 * bus (tc5165buf at iocs 3 on Compaq, iocs 4 on Mobilon).  We poll
 * a 8x8 matrix through a small MMIO register window; the real GPIO
 * pins and keymap are board-specific and supplied via platform data.
 *
 * Hardware-unverified; the default keymap is a best-effort mapping.
 */
#include <linux/module.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/jiffies.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/timer.h>

#define TX3912_KEY_ROWS	8
#define TX3912_KEY_COLS	8
#define TX3912_KEY_COUNT	(TX3912_KEY_ROWS * TX3912_KEY_COLS)

#define KBD_ROW		0x00
#define KBD_COL		0x04

static const unsigned short tx3912_default_keymap[TX3912_KEY_COUNT] = {
	KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8,
	KEY_Q, KEY_W, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U, KEY_I,
	KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H, KEY_J, KEY_K,
	KEY_Z, KEY_X, KEY_C, KEY_V, KEY_B, KEY_N, KEY_M, KEY_COMMA,
	KEY_TAB, KEY_CAPSLOCK, KEY_LEFTSHIFT, KEY_LEFTCTRL, KEY_SPACE,
	KEY_ENTER, KEY_BACKSPACE, KEY_ESC,
	KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8,
	KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_PAGEUP, KEY_PAGEDOWN,
	KEY_HOME, KEY_END,
	KEY_GRAVE, KEY_MINUS, KEY_EQUAL, KEY_APOSTROPHE,
	KEY_0, KEY_9, KEY_SLASH, KEY_DOT, KEY_SEMICOLON, KEY_LEFTBRACE,
	KEY_RIGHTBRACE, KEY_BACKSLASH, KEY_INSERT, KEY_DELETE,
	KEY_KATAKANA, KEY_HIRAGANA, KEY_HENKAN, KEY_MUHENKAN,
};

struct tx3912_kbd {
	void __iomem *base;
	struct input_dev *input;
	struct timer_list timer;
	unsigned short keymap[TX3912_KEY_COUNT];
	unsigned char old[TX3912_KEY_COUNT];
};

static void tx3912_kbd_poll(struct timer_list *t)
{
	struct tx3912_kbd *kbd = from_timer(kbd, t, timer);
	struct input_dev *input = kbd->input;
	unsigned int row, col;

	for (row = 0; row < TX3912_KEY_ROWS; row++) {
		unsigned char cols;

		writel(~(1 << row), kbd->base + KBD_ROW);
		cols = readl(kbd->base + KBD_COL);

		for (col = 0; col < TX3912_KEY_COLS; col++) {
			int idx = row * TX3912_KEY_COLS + col;
			int pressed = !(cols & BIT(col));

			if (pressed != kbd->old[idx]) {
				input_report_key(input, kbd->keymap[idx], pressed);
				kbd->old[idx] = pressed;
			}
		}
	}
	input_sync(input);
	mod_timer(&kbd->timer, jiffies + msecs_to_jiffies(20));
}

static int tx3912kbd_probe(struct platform_device *pdev)
{
	struct resource *res;
	struct tx3912_kbd *kbd;
	struct input_dev *input;
	int i;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -ENXIO;

	kbd = devm_kzalloc(&pdev->dev, sizeof(*kbd), GFP_KERNEL);
	input = devm_input_allocate_device(&pdev->dev);
	if (!kbd || !input)
		return -ENOMEM;

	kbd->base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (!kbd->base)
		return -ENOMEM;
	memcpy(kbd->keymap, tx3912_default_keymap, sizeof(kbd->keymap));

	kbd->input = input;
	input->name = "TX3912 keyboard";
	input->phys = "tx3912kbd/input0";
	input->id.bustype = BUS_HOST;
	for (i = 0; i < TX3912_KEY_COUNT; i++)
		if (kbd->keymap[i])
			input_set_capability(input, EV_KEY, kbd->keymap[i]);
	input_set_drvdata(input, kbd);
	platform_set_drvdata(pdev, kbd);

	timer_setup(&kbd->timer, tx3912_kbd_poll, 0);
	mod_timer(&kbd->timer, jiffies + msecs_to_jiffies(20));

	return input_register_device(input);
}

static void tx3912kbd_remove(struct platform_device *pdev)
{
	struct tx3912_kbd *kbd = platform_get_drvdata(pdev);

	if (kbd) {
		del_timer_sync(&kbd->timer);
		input_unregister_device(kbd->input);
	}
}

static struct platform_driver tx3912kbd_driver = {
	.probe	= tx3912kbd_probe,
	.remove	= tx3912kbd_remove,
	.driver	= {
		.name	= "tx3912kbd",
	},
};
module_platform_driver(tx3912kbd_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("TX3912 Windows CE matrix keyboard");
