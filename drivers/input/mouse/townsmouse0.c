// SPDX-License-Identifier: GPL-2.0-only
/*
 * TOWNS mouse Driver for Linux
 * by Osamu KURATI
 *
 * based on
 * Logitech Bus Mouse Driver for Linux
 * by James Banks
 *
 * and
 * tmouse0.c
 * by Shouhei Nishi
 */
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/ioport.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/timer.h>
#include <linux/padport.h>
#include <linux/random.h>
#include <linux/slab.h>

#include <asm/io.h>
#include <asm/irq.h>

MODULE_AUTHOR("Osamu KURATI");
MODULE_DESCRIPTION("FM-TOWNS mouse driver");
MODULE_LICENSE("GPL");

#ifndef PORTNO
#define PORTNO 0
#define PORTNAMES "left"
#define PORTNAMEL "Left"
#define TMNAME(x) tmouse_left_ ## x
#define STROBE PAD1_COM
#endif

static unsigned char tmouse_buttons;

static int debug = 0;
static int rate = 2;
/*
static int wait[4] = { 80, 30, 30, 30 };
*/
static int wait[4] = { 100, 40, 40, 40 };
static int tmouse_used = 0;

static struct input_dev *tmouse_dev;
static char *tmouse_name = "TOWNS mouse " PORTNAMES;
static char *tmouse_phys = "townsmouse" PORTNAMES "/input0";

module_param(debug, int, 0);
module_param(rate, int, 0);
module_param_array(wait, int, NULL, 0);

static void TMNAME(polling)(struct timer_list *t);

struct tmouse_timer_data {
    struct timer_list timer;
};
static struct tmouse_timer_data *tmouse_timer;

static int TMNAME(open)(struct input_dev *dev)
{
	if (tmouse_used)
		return 0;
	tmouse_used=1;
	padport_out(PORTNO, 0x03);

	timer_setup(&tmouse_timer->timer, TMNAME(polling), 0);

	mod_timer(&tmouse_timer->timer, jiffies + rate);

	return 0;
}

static void TMNAME(close)(struct input_dev *dev)
{
	if (!tmouse_used)
		return;
	tmouse_used = 0;

	timer_delete(&tmouse_timer->timer);

	padport_out(PORTNO, 0x07);
}

static void TMNAME(polling)(struct timer_list *t)
{
    struct tmouse_timer_data *ttm = timer_container_of(ttm,t,timer);
    char a,b,c,d;
    int dx, dy;
    unsigned char buttons;

    padport_out(PORTNO | 0x10, PAD_ENABLE ^ STROBE);
    __udelay(wait[0]);
    a = padport_in(PORTNO) & 0xf;
    padport_out(PORTNO | 0x10, PAD_ENABLE);
    __udelay(wait[1]);
    b = padport_in(PORTNO) & 0xf;
    dx = (a << 4) | b;
    if (dx > 127) {
	dx -= 256;
    }

    padport_out(PORTNO | 0x10, PAD_ENABLE ^ STROBE);
    __udelay(wait[2]);
    c = padport_in(PORTNO) & 0xf;
    padport_out(PORTNO | 0x10, PAD_ENABLE);
    __udelay(wait[3]);
    buttons = padport_in(PORTNO);
    d = padport_in(PORTNO) & 0xf;
    dy = (c << 4) | d;
    if (dy > 127) {
	dy -= 256;
    }

    buttons = ((buttons & LEFT_BTN) ? 0x04 : 0)
	| ((buttons & RIGHT_BTN) ? 0x01 : 0);

    if (dx != 0 || dy != 0 || buttons != tmouse_buttons) {
	if (debug) {
	    printk(KERN_INFO "tmouse:dxdy=%d,%d ab=%02x,%02x cd=%02x,%02x\n",
		   dx,dy,a,b,c,d);
	}

	tmouse_buttons = buttons;

	input_report_rel(tmouse_dev, REL_X, -dx);
	input_report_rel(tmouse_dev, REL_Y, -dy);
	input_report_key(tmouse_dev, BTN_LEFT,   !(buttons & 0x04));
	input_report_key(tmouse_dev, BTN_RIGHT,  !(buttons & 0x01));
	input_report_key(tmouse_dev, BTN_MIDDLE,  0);
	input_sync(tmouse_dev);
    }

    mod_timer(&ttm->timer, jiffies + rate);
}

static int __init tmouse_init(void)
{
    int err;

    if (padport_regist("tmouse " PORTNAMES)) {
	return -EIO;
    }

    if (!(tmouse_timer = kzalloc(sizeof(*tmouse_timer),
				 GFP_KERNEL)))
	return -ENOMEM;

    tmouse_dev = input_allocate_device();
    tmouse_dev->name = tmouse_name;
    tmouse_dev->phys = tmouse_phys;
    tmouse_dev->evbit[0] = BIT_MASK(EV_KEY) | BIT_MASK(EV_REL);
    tmouse_dev->keybit[BIT_WORD(BTN_LEFT)] = BIT_MASK(BTN_LEFT) | BIT_MASK(BTN_RIGHT);
    tmouse_dev->relbit[0] = BIT_MASK(REL_X) | BIT_MASK(REL_Y);
    tmouse_dev->open = TMNAME(open);
    tmouse_dev->close = TMNAME(close);

    err = input_register_device(tmouse_dev);
    if (err) {
	printk(KERN_ERR "input: Unable to register TOWNS mouse %s\n", PORTNAMES);
	input_free_device(tmouse_dev);
	return err;
    }

    printk(KERN_INFO "input: TOWNS mouse %s\n", PORTNAMES);

    return 0;
}

static void __exit tmouse_exit(void)
{
	input_unregister_device(tmouse_dev);
	padport_unregist("tmouse " PORTNAMES);

	kfree(tmouse_timer);
}

module_init(tmouse_init);
module_exit(tmouse_exit);

MODULE_AUTHOR("Shouhei Nishi, Osamu KURATI");
MODULE_DESCRIPTION("TOWNS mouse Driver");
MODULE_LICENSE("GPL");
