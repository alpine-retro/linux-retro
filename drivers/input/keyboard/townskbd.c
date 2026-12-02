// SPDX-License-Identifier: GPL-2.0-only
/*
 * FM-Towns keyboard driver
 */

#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/input.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>

#include <asm/io.h>

MODULE_AUTHOR("Osamu KURATI <kurati@bigfoot.com>");
MODULE_DESCRIPTION("FM-Towns keyboard driver");
MODULE_LICENSE("GPL");

#define KEYBOARD_IRQ			1
#define KBD_DATA_REG		0x600	/* Keyboard data register (R/W) */

#ifdef	CONFIG_TOWNS_KB_EXTDEV
extern int fmkyb_extdev(unsigned char);
#endif

unsigned char towns_shiftcode; /* for use in drivers/tty/vt/keyboard.c */

struct townskbd_struct {
    struct input_dev *dev;
    spinlock_t lock;
};

static unsigned char townskbd_keycode[512];

static irqreturn_t townskbd_interrupt(int irq, void *data)
{
    struct townskbd_struct *townskbd = data;
    unsigned int scancode;
    int down;
    unsigned long flags;

    spin_lock_irqsave(&townskbd->lock, flags);
    scancode = inb(KBD_DATA_REG);
    spin_unlock_irqrestore(&townskbd->lock, flags);

    if (scancode & 0x80){
	towns_shiftcode = scancode;
	goto out;
    }
    if ((towns_shiftcode & 0xf0) != 0xf0) {
	down = !(towns_shiftcode & 0x10);
    } else {
	down = 1;
    }

    input_report_key(townskbd->dev, scancode, down);
    input_sync(townskbd->dev);

#ifdef	CONFIG_TOWNS_KB_EXTDEV
    (void) fmkyb_extdev(scancode);
#endif
 out:

    return IRQ_HANDLED;
}	

static int townskbd_probe(struct platform_device *pdev)
{
    struct townskbd_struct *townskbd;
    int i;
    int err;
    struct input_dev *dev;

    townskbd = kzalloc(sizeof(*townskbd), GFP_KERNEL);
    dev = input_allocate_device();
    if (!townskbd || !dev)
	return -ENOMEM;

    townskbd->dev = dev;
    towns_shiftcode = 0;
    spin_lock_init(&townskbd->lock);

    dev->evbit[0] = BIT(EV_KEY) | BIT(EV_REP);
    for(i=0; i<ARRAY_SIZE(townskbd_keycode); i++){
	if (i<256){
	    townskbd_keycode[i] = i;
	} else {
	    townskbd_keycode[i] = i-256;
	}
    }
    dev->keycode = townskbd_keycode;
    dev->keycodesize = sizeof(unsigned char);
    dev->keycodemax = ARRAY_SIZE(townskbd_keycode);

    for (i = 0; i < dev->keycodemax; i++)
	if (townskbd_keycode[i])
	    set_bit(townskbd_keycode[i], dev->keybit);

    err = request_irq(KEYBOARD_IRQ, townskbd_interrupt, 0,
		      "townskbd", townskbd);
    if (err) {
	printk(KERN_ERR "townskbd: Can't get IRQ\n");
	goto err1;
    }

    outb(1,0x604);

    dev->name = "FM-TOWNS keyboard";
    dev->phys = "townskbd/input0";
    dev->id.bustype = BUS_TOWNS;
    dev->id.vendor = 0x0001;
    dev->id.product = 0x0001;
    dev->id.version = 0x0100;

    input_set_drvdata(dev, townskbd);

    err = input_register_device(dev);
    if (err) {
	printk(KERN_ERR "townskbd: Can't register device\n");
	goto err2;
    }

    printk(KERN_INFO "input: %s\n", dev->name);

    platform_set_drvdata(pdev, townskbd);

    return 0;

err2:
    disable_irq(KEYBOARD_IRQ);
    free_irq(KEYBOARD_IRQ, dev);
err1:
    input_free_device(dev);
    townskbd->dev = dev = NULL;
    kfree(townskbd);

    return err;
}

static void townskbd_remove(struct platform_device *pdev)
{
    struct townskbd_struct *townskbd = platform_get_drvdata(pdev);

    free_irq(KEYBOARD_IRQ, townskbd->dev);
    input_unregister_device(townskbd->dev);
    kfree(townskbd);
}

struct platform_driver townskbd_driver = {
	.driver = {
		.name = "townskbd",
		.owner  = THIS_MODULE,
	},
	.probe = townskbd_probe,
	.remove = townskbd_remove,
};

static int __init townskbd_init(void)
{
	return platform_driver_probe(&townskbd_driver, townskbd_probe);
}

static void __exit townskbd_exit(void)
{
	platform_driver_unregister(&townskbd_driver);
}


module_init(townskbd_init);
module_exit(townskbd_exit);
