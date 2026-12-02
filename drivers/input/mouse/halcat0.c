// SPDX-License-Identifier: GPL-2.0-only
/*
 * HAL CAT driver(left)
 *  based on TOWNS PAD driver
 *
 * 1999. 6.28.  O.Kurati	initial version
 * 2002. 7.23.	O.Kurati	device/input version
 *
 */
#undef NORMAL_SPEED
#undef SQUARE_SPEED
#define CUBE_SPEED

#include <linux/module.h>
#include <linux/ioport.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/timer.h>
#include <linux/random.h>
#include <linux/padport.h>
#include <linux/pad.h>
#include <linux/spinlock.h>
#include <linux/slab.h>

#include <asm/io.h>
#include <asm/irq.h>

MODULE_AUTHOR("Osamu KURATI <kurati@bigfoot.com>");
MODULE_DESCRIPTION("FM-TOWNS HAL CAT driver");
MODULE_LICENSE("GPL");

#ifndef CAT_RIGHT
#define CAT_LEFT
#define STROBE PAD1_COM
#define TRIG   PAD1_TRIG
#define PORT   0
#define PORTNAMES "left"
#define PORTNAMEL "Left"
#define CATNAME(x) halcat_left_ ## x
#else
#define STROBE PAD2_COM
#define TRIG   PAD2_TRIG
#define PORT   1
#define PORTNAMES "right"
#define PORTNAMEL "Right"
#define CATNAME(x) halcat_right_ ## x
#endif

static struct input_dev *halcat_dev;
static char *halcat_name = "HAL CAT " PORTNAMES;
static char *halcat_phys = "halcat" PORTNAMES "/input0";

static DEFINE_SPINLOCK(halcat_lock);

static int halcat_used = 0;
static int rate = 2;

static int halcat_buttons = 0;

static void CATNAME(polling)(struct timer_list *t);

struct halcat_timer_data {
    struct timer_list timer;
};
static struct halcat_timer_data *halcat_timer;

static int CATNAME(open)(struct input_dev *dev)
{
    unsigned long flags;

    if (halcat_used)
	return 0;
    halcat_used=1;

    spin_lock_irqsave(&halcat_lock, flags);
    padport_out(PORT|0x20, TRIG);
    spin_unlock_irqrestore(&halcat_lock, flags);

    timer_setup(&halcat_timer->timer, CATNAME(polling), 0);

    mod_timer(&halcat_timer->timer, jiffies + rate);

    return 0;
}

static void CATNAME(close)(struct input_dev *dev)
{
    if (!halcat_used)
	return;
    halcat_used = 0;

    del_timer(&halcat_timer->timer);

    padport_out(PORT|0x20, 0x07);
}

static void CATNAME(polling)(struct timer_list *t)
{
    struct halcat_timer_data *ttm = from_timer(ttm,t,timer);
    int data;
    int dx, dy, buttons;
    int dx2, dy2;

    data = (~padport_in(PORT)) & 0xf;
    if (data <= 2) {
	dx = 3 - data;
    } else if (data >=8) {
	dx = 7 - data;
    } else {
	dx = 0;
    }

    /* additional status */

    padport_out(PORT|0x20, TRIG|STROBE);
    padport_in(PORT);

    data = ~padport_in(PORT);
    dy = data & 0xf;
    if (dy <= 2) {
	dy = 3 - dy;
    } else if (dy >=8) {
	dy = 7 - dy;
    } else {
	dy = 0;
    }
    buttons = (data >> 4) & 0x03;

    padport_out(PORT|0x20, TRIG);

    if (dx != 0 || dy != 0 || buttons != halcat_buttons) {
	  halcat_buttons = buttons;

#ifdef NORMAL_SPEED
	  dx2 = dx;
	  dy2 = -dy;
#endif
#ifdef SQUARE_SPEED
	  if (dx > 0) {
	      dx2 = dx*dx;
	  } else {
	      dx2 = -dx*dx;
	  }
	  if (dy > 0) {
	      dy2 = -dy*dy;
	  } else {
	      dy2 = dy*dy;
	  }
#endif
#ifdef CUBE_SPEED
	  dx2 = dx*dx*dx;
	  dy2 = -dy*dy*dy;
#endif

	  input_report_rel(halcat_dev, REL_X, dx2);
	  input_report_rel(halcat_dev, REL_Y, dy2);
	  input_report_key(halcat_dev, BTN_LEFT,   (buttons & 0x02));
	  input_report_key(halcat_dev, BTN_RIGHT,  (buttons & 0x01));
	  input_report_key(halcat_dev, BTN_MIDDLE,  0);
	  input_sync(halcat_dev);
    }

    mod_timer(&ttm->timer, jiffies + rate);
}

static int __init halcat_init(void)
{
    int err;

    if (padport_regist("halcat " PORTNAMES)) {
	return -EIO;
    }

    if (!(halcat_timer = kzalloc(sizeof(*halcat_timer),
				 GFP_KERNEL)))
	return -ENOMEM;

    halcat_dev = input_allocate_device();
    halcat_dev->name = halcat_name;
    halcat_dev->phys = halcat_phys;
    halcat_dev->evbit[0] = BIT_MASK(EV_KEY) | BIT_MASK(EV_REL);
    halcat_dev->keybit[BIT_WORD(BTN_LEFT)] = BIT_MASK(BTN_LEFT) | BIT_MASK(BTN_RIGHT);
    halcat_dev->relbit[0] = BIT_MASK(REL_X) | BIT_MASK(REL_Y);
    halcat_dev->open = CATNAME(open);
    halcat_dev->close = CATNAME(close);

    err = input_register_device(halcat_dev);
    if (err) {
	printk(KERN_ERR "input: Unable to register HAL CAT %s\n", PORTNAMES);
	input_free_device(halcat_dev);
	return err;
    }

    printk(KERN_INFO "input: HAL CAT %s\n", PORTNAMES);

    return 0;
}

static void __exit halcat_exit(void)
{
	input_unregister_device(halcat_dev);
	padport_unregist("halcat " PORTNAMES);

	kfree(halcat_timer);
}

module_init(halcat_init);
module_exit(halcat_exit);

MODULE_AUTHOR("Osamu KURATI");
MODULE_DESCRIPTION("HAL CAT trackball driver");
MODULE_LICENSE("GPL");
