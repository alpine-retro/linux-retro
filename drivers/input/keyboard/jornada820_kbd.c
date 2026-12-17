// SPDX-License-Identifier: GPL-2.0+
/*
 * HP Jornada 820 SSP keyboard driver.
 *
 * Based on drivers/input/keyboard/jornada720_kbd.c and the 2.4
 * drivers/char/j820_keyb.c (keymap corrected by the patch authors).
 */

#include <linux/device.h>
#include <linux/errno.h>
#include <linux/interrupt.h>
#include <linux/input.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#include <asm/hardware/ssp.h>

static unsigned short jornada820_keymap[128] = {
/* 00-07 */ KEY_RESERVED, KEY_F1, KEY_1, KEY_Q,
	   KEY_A, KEY_Z, KEY_TAB, KEY_RESERVED,
/* 08-0F */ KEY_RESERVED, KEY_F2, KEY_2, KEY_W,
	   KEY_S, KEY_X, KEY_LEFTSHIFT, KEY_RESERVED,
/* 10-17 */ KEY_RESERVED, KEY_F3, KEY_3, KEY_E,
	   KEY_D, KEY_C, KEY_RESERVED, KEY_LEFTALT,
/* 18-1F */ KEY_LEFTMETA, KEY_F4, KEY_4, KEY_R,
	   KEY_F, KEY_V, KEY_RESERVED, KEY_GRAVE,
/* 20-27 */ KEY_RESERVED, KEY_F5, KEY_5, KEY_T,
	   KEY_G, KEY_B, KEY_RESERVED, KEY_RESERVED,
/* 28-2F */ KEY_SPACE, KEY_F6, KEY_6, KEY_Y,
	   KEY_H, KEY_N, KEY_RESERVED, KEY_RESERVED,
/* 30-37 */ KEY_RIGHTALT, KEY_F7, KEY_7, KEY_U,
	   KEY_J, KEY_M, KEY_COMMA, KEY_RESERVED,
/* 38-3F */ KEY_DELETE, KEY_F8, KEY_8, KEY_I,
	   KEY_K, KEY_SEMICOLON, KEY_DOT, KEY_RESERVED,
/* 40-47 */ KEY_RESERVED, KEY_F9, KEY_9, KEY_O,
	   KEY_L, KEY_APOSTROPHE, KEY_SLASH, KEY_UP,
/* 48-4F */ KEY_DOWN, KEY_F10, KEY_0, KEY_P,
	   KEY_LEFTBRACE, KEY_RIGHTBRACE, KEY_ENTER, KEY_LEFT,
/* 50-57 */ KEY_RIGHT, KEY_SYSRQ, KEY_MINUS, KEY_EQUAL,
	   KEY_BACKSPACE, KEY_BACKSLASH, KEY_RIGHTSHIFT, KEY_RESERVED,
/* 58-5F */ KEY_RESERVED, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
	   KEY_RESERVED, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
/* 60-67 */ KEY_ESC, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
	   KEY_RESERVED, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
/* 68-6F */ KEY_LEFTCTRL, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
	   KEY_RESERVED, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
/* 70-77 */ KEY_POWER, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
	   KEY_RESERVED, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
/* 78-7F */ KEY_RESERVED, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
	   KEY_RESERVED, KEY_RESERVED, KEY_RESERVED, KEY_RESERVED,
};

struct jornada820_kbd {
	unsigned short keymap[ARRAY_SIZE(jornada820_keymap)];
	struct input_dev *input;
};

static irqreturn_t jornada820_kbd_interrupt(int irq, void *dev_id)
{
	struct platform_device *pdev = dev_id;
	struct jornada820_kbd *kbd = platform_get_drvdata(pdev);
	u16 scancode;

	ssp_write_word(0x8200);
	if (ssp_read_word(&scancode))
		return IRQ_NONE;

	input_event(kbd->input, EV_MSC, MSC_SCAN, scancode & 0x7f);
	input_report_key(kbd->input, kbd->keymap[scancode & 0x7f],
			 !(scancode & 0x80));
	input_sync(kbd->input);

	return IRQ_HANDLED;
}

static int jornada820_kbd_probe(struct platform_device *pdev)
{
	struct jornada820_kbd *kbd;
	struct input_dev *input;
	int i, err, irq;

	irq = platform_get_irq(pdev, 0);
	if (irq <= 0)
		return irq < 0 ? irq : -EINVAL;

	kbd = devm_kzalloc(&pdev->dev, sizeof(*kbd), GFP_KERNEL);
	input = devm_input_allocate_device(&pdev->dev);
	if (!kbd || !input)
		return -ENOMEM;

	platform_set_drvdata(pdev, kbd);
	memcpy(kbd->keymap, jornada820_keymap, sizeof(jornada820_keymap));
	kbd->input = input;

	input->name = "HP Jornada 820 keyboard";
	input->phys = "jornada820kbd/input0";
	input->id.bustype = BUS_HOST;
	input->dev.parent = &pdev->dev;
	input->keycode = kbd->keymap;
	input->keycodesize = sizeof(unsigned short);
	input->keycodemax = ARRAY_SIZE(jornada820_keymap);

	for (i = 0; i < ARRAY_SIZE(kbd->keymap); i++)
		__set_bit(kbd->keymap[i], input->keybit);
	__clear_bit(KEY_RESERVED, input->keybit);
	input_set_capability(input, EV_MSC, MSC_SCAN);

	err = devm_request_irq(&pdev->dev, irq, jornada820_kbd_interrupt,
			       IRQF_TRIGGER_FALLING, "jornada820_kbd", pdev);
	if (err)
		return err;

	return input_register_device(input);
}

static struct platform_driver jornada820_kbd_driver = {
	.driver = { .name = "jornada820_kbd" },
	.probe  = jornada820_kbd_probe,
};
module_platform_driver(jornada820_kbd_driver);

MODULE_AUTHOR("George Almasi (2.4 original); port by CodeBuddy");
MODULE_DESCRIPTION("HP Jornada 820 SSP keyboard driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:jornada820_kbd");
