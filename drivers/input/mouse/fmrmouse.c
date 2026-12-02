// SPDX-License-Identifier: GPL-2.0-only
/*
 * fmrmouse.c
 *
 * FMR-Mouse Driver for Linux
 * written by Shinagawa Takahiro(GFD04031@niftyserve.or.jp)(1996/12)
 *
 * rewriten based on busmouse.c
 * by Shouhei Nishi (nishi@ise.eng.osaka-u.ac.jp)(1999/3)
 *
 * rewritten for input/mouse interface
 * by Osamu KURATI(2004/7)
 *
 */

#include <linux/module.h>
#include <linux/random.h>
#include <linux/delay.h>
#include <linux/ioport.h>
#include <linux/init.h>
#include <linux/input.h>
#include <linux/fmkyb_extdev.h>

#include <asm/io.h>
#include <asm/irq.h>

struct mouse_status {
    char active;
    int present;
    int buttons;
};

static struct mouse_status mouse;

static struct input_dev *rmouse_dev;

/*
 * close access to the mouse
 */

static void rmouse_close(struct input_dev *dev)
{
	if (--mouse.active)
		return;
	fmkyb_del_driver(RMOUSE_ID);
}

static void rmouse_interrupt(char *, int);

/*
 * open access to the mouse
 */

static int rmouse_open(struct input_dev *dev)
{
	if (!mouse.present)
		return -EINVAL;
	if (mouse.active++)
		return 0;
	if (fmkyb_add_driver(RMOUSE_ID, rmouse_interrupt) != 0) {
		mouse.active--;
		return -EBUSY;
	}

	return 0;
}

static void rmouse_interrupt(char *buf, int count)
{
	register int flag;
	int dx, dy;
	unsigned char buttons;

	flag = buf[0];
	dx = buf[1] | ((flag & 0x01) << 7);
	dy = buf[2] | ((flag & 0x02) << 6);

	if (dx > 127) {
	    dx -= 256;
	}
	if (dy > 127) {
	    dy -= 256;
	}

	if(flag & 0x04)
	{
		buttons = (~buf[3] & 0x07);
		if((buttons & 0x02) != ((buttons & 0x04) >> 1))
			buttons ^= 0x06;
	}
	else
	    buttons = mouse.buttons;

	if (dx != 0 || dy != 0 || buttons != mouse.buttons) {
	  input_report_rel(rmouse_dev, REL_X, dx);
	  input_report_rel(rmouse_dev, REL_Y, dy);
	  input_report_key(rmouse_dev, BTN_LEFT,   !(buttons & 0x04));
	  input_report_key(rmouse_dev, BTN_RIGHT,  !(buttons & 0x01));
	  input_report_key(rmouse_dev, BTN_MIDDLE,  0);
	  input_sync(rmouse_dev);

	  mouse.buttons = buttons;
	}
}

static int __init rmouse_init(void)
{
    int err;

    mouse.present = 1;
    mouse.active = 0;
    mouse.buttons = 0x87;

    rmouse_dev = input_allocate_device();
    rmouse_dev->name = "FM-R mouse";
    rmouse_dev->phys = "rmouse/input0";
    rmouse_dev->evbit[0] = BIT_MASK(EV_KEY) | BIT_MASK(EV_REL);
    rmouse_dev->keybit[BIT_WORD(BTN_LEFT)] = BIT_MASK(BTN_LEFT) | BIT_MASK(BTN_RIGHT);
    rmouse_dev->relbit[0] = BIT_MASK(REL_X) | BIT_MASK(REL_Y);
    rmouse_dev->open = rmouse_open;
    rmouse_dev->close = rmouse_close;

    err = input_register_device(rmouse_dev);
    if (err) {
	printk(KERN_ERR "input: Unable to register FMR Mouse\n");
	input_free_device(rmouse_dev);
	return err;
    }

    printk(KERN_INFO "input: FMR Mouse: installed\n");
    return 0;
}

static void __exit rmouse_exit(void)
{
	input_unregister_device(rmouse_dev);
}

module_init(rmouse_init);
module_exit(rmouse_exit);

MODULE_AUTHOR("Shinagawa Takahiro, Shouhei Nishi, Osamu KURATI");
MODULE_DESCRIPTION("FM-R mouse driver");
MODULE_LICENSE("GPL");
