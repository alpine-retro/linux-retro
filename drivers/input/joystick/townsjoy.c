// SPDX-License-Identifier: GPL-2.0-only
/*
 * TOWNS PAD driver (joystick compatible)
 *
 * 1994,10.20.	 S.Nomura
 * 1995, 1.15.	 kwmt		support analog joy stick
 * 1995, 2. 1.	 kwmt		set analog joy stick to fastest mode
 * 1995, 7.21.	 kwmt		use pad_out() in TOWNS PAD-PORT driver
 * 1996, 2.19.	 S.Nomura	redirect to keyboard
 * 1996, 4. 3.	 S.Nishi	use misc device manager in misc.c
 * 1999, 8.18.	 O.Kurati	make compatible to joystick device
 *
 */

#include <linux/module.h>
#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/errno.h>
#include <linux/fcntl.h>
#include <linux/timer.h>
#include <linux/padport.h>
#include <linux/pad.h>
#include <linux/input.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/spinlock.h>

#include <asm/io.h>

#define N_PAD	     2

static int townsjoy[] = { 0, 0 };

module_param_array(townsjoy, int, NULL, 0);
MODULE_LICENSE("GPL");

struct tj {
    struct input_dev *dev[N_PAD];
    struct timer_list timer;
    int num[N_PAD];
};
struct tj *tj0;

static int townsjoy_abs[] = { ABS_X, ABS_Y, ABS_HAT0X, ABS_HAT0Y};
static int townsjoy_key[] = { BTN_A, BTN_B, BTN_START, BTN_SELECT,
			      BTN_X, BTN_Y, BTN_Z, BTN_C };

#define TOWNSJOY_NO_PAD	0
#define TOWNSJOY_TOWNS2_PAD	1
#define TOWNSJOY_TOWNS6_PAD	2
#define TOWNSJOY_MARTY_PAD	3
#define TOWNSJOY_AJOY_PAD	4
#define TOWNSJOY_AJOY_JOY	5

static struct pad_status pads[N_PAD] = {
    { 0, 0, PAD1_TRIG, PAD1_COM, 0, 0, 0, },
    { 0, 1, PAD2_TRIG, PAD2_COM, 0, 0, 0, },
};

#define AJOY_TIMEOUT 10000

#define TOWNSJOY_REFRESH_TIME	HZ/100

static const struct ajoy_param default_param = {
    { 0x20, 0x20, 0x20, 0x20, }, { 0x80, 0x80, 0x80, 0x80, },
};

static DEFINE_SPINLOCK(townsjoy_lock);

static void townsjoy_timer(struct timer_list *t)
{
    struct tj *tj = from_timer(tj,t,timer);
    int i;
    struct pad_status *p;
    int data;
    int button2;
    int button = 0;

    for(i=0, p = &pads[i]; i<N_PAD; i++, p++){
	struct input_dev *input_dev = tj->dev[i];

	switch(townsjoy[i]) {
	 case TOWNSJOY_AJOY_PAD:
	 case TOWNSJOY_AJOY_JOY:
	     {
		 int j, xhl, timeout;
		 unsigned char buf[12];
		 static const unsigned long
		     low[4] = { PAD_FWD, PAD_LEFT, PAD_XFWD, PAD_XLO, },
		     high[4] = { PAD_BACK, PAD_RIGHT, PAD_XBACK, PAD_XHI, };

		     padport_out(i|0x20, p->trig);
		     timeout = AJOY_TIMEOUT;
		     xhl = 0;
		     for (j = 0; j < 12; j++) {
			 while (((data = padport_in(p->port))
				 & (_AJOY_XACK|_AJOY_XHL)) != xhl)
			     if (--timeout <= 0) {
				 p->n_timeout++;
				 padport_out(i|0x20, p->trig|p->com);
				 goto BREAK;
			     }
			 padport_out(i|0x20, p->trig|p->com);
			 buf[j] = data;
			 xhl ^= _AJOY_XHL;
		     }

		     data = ~buf[_OFFSET_ABCD];
		     button =
			 ((data & _AJOY_A)?0x01:0) |
			 ((data & _AJOY_B)?0x02:0) |
			 ((data & _AJOY_C)?0x04:0) |
			 ((data & _AJOY_D)?0x08:0);

		     data = ~buf[_OFFSET_E12RUNSEL];
		     button |=
			 ((data & _AJOY_E1)?0x10:0) |
			 ((data & _AJOY_E2)?0x20:0) |
			 ((data & _AJOY_RUN)?0x40:0) |
			 ((data & _AJOY_SEL)?0x80:0);

		     input_report_key(input_dev, BTN_TRIGGER, button);

		     switch(townsjoy[i]) {
		      case TOWNSJOY_AJOY_JOY:
			  for (j = 0; j < 4; j++) {
			      int axes[] = {ABS_X, ABS_Y, ABS_HAT0X, ABS_HAT0Y};
			      int sticks  = (((buf[_OFFSET_HI + i] & _PAD_MASK)
					      << _AJOY_HI_SHIFT) |
					     ((buf[_OFFSET_LO + i] & _PAD_MASK)));
			      input_report_abs(input_dev,
					       axes[j],
					       sticks - (int)p->param.center[j]);
			  }
			  break;

		      case TOWNSJOY_AJOY_PAD:
			  data = 0;
			  for (j = 0; j < 2; j++) {
			      int sticks  = (((buf[_OFFSET_HI + i] & _PAD_MASK)
					      << _AJOY_HI_SHIFT) |
					     ((buf[_OFFSET_LO + i] & _PAD_MASK)));
			      if (sticks < (int)p->param.center[j] -
				  (int)p->param.nosens[j])
				  data |= low[j];
			      else if (p->param.center[j] + p->param.nosens[j]
				       <= sticks)
				  data |= high[j];
			  }
			  input_report_abs(input_dev,
					   ABS_X,
					   (data & PAD_RIGHT?1:0) - (data & PAD_LEFT?1:0));

			  input_report_abs(input_dev,
					   ABS_Y,
					   (data & PAD_BACK?1:0) - (data & PAD_FWD?1:0));
			  break;
		     }
	     }
	BREAK:
	     break;

	 case TOWNSJOY_MARTY_PAD:
	 case TOWNSJOY_TOWNS2_PAD:
	 case TOWNSJOY_TOWNS6_PAD:
	     data = ~padport_in(p->port);
	     button2 = 0;
	     if ((data & (_PAD_LEFT|_PAD_RIGHT)) == (_PAD_LEFT|_PAD_RIGHT)){
		 button2 |= PAD_RUN;
		 data &= ~(_PAD_LEFT|_PAD_RIGHT);
	     }
	     if ((data & (_PAD_FWD|_PAD_BACK)) == (_PAD_FWD|_PAD_BACK)){
		 button2 |= PAD_SEL;
		 data &= ~(_PAD_FWD|_PAD_BACK);
	     }
	     button2 |= data & (_PAD_FWD|_PAD_BACK|_PAD_LEFT|_PAD_RIGHT);
	     if (data & _PAD_A)
		 button2 |= PAD_A;
	     if (data & _PAD_B)
		 button2 |= PAD_B;

	     input_report_abs(input_dev,
			      ABS_X,
			      (button2 & PAD_RIGHT?1:0) - (button2 & PAD_LEFT?1:0));

	     input_report_abs(input_dev,
			      ABS_Y,
			      (button2 & PAD_BACK?1:0) - (button2 & PAD_FWD?1:0));

	     input_report_key(input_dev, BTN_A, button2 & PAD_A);
	     input_report_key(input_dev, BTN_B, button2 & PAD_B);

	     switch(townsjoy[i]) {
	      case TOWNSJOY_TOWNS2_PAD:
		  input_report_key(input_dev, BTN_START,  button2 & PAD_RUN);
		  input_report_key(input_dev, BTN_SELECT, button2 & PAD_SEL);
		  break;

	      case TOWNSJOY_MARTY_PAD:
		  input_report_key(input_dev, BTN_X, !(data & _PAD_COM));
		  input_report_key(input_dev, BTN_START,  button2 & PAD_RUN);
		  input_report_key(input_dev, BTN_SELECT, button2 & PAD_SEL);
		  break;
	      case TOWNSJOY_TOWNS6_PAD:
		  padport_out(i|0x20, p->trig|p->com);
		  padport_in(p->port);
		  data = ~padport_in(p->port);
		  padport_out(i|0x20, p->trig);
		  button2 |= ((data & _PAD_MASK) << _PAD_CXYZ_SHIFT);

		  input_report_key(input_dev, BTN_X, button2 & PAD_X);
		  input_report_key(input_dev, BTN_Y, button2 & PAD_Y);
		  input_report_key(input_dev, BTN_Z, button2 & PAD_Z);
		  input_report_key(input_dev, BTN_C, button2 & PAD_C);
		  input_report_key(input_dev, BTN_START,  button2 & PAD_RUN);
		  input_report_key(input_dev, BTN_SELECT, button2 & PAD_SEL);
		  break;
	     }
	     break;
	}
    }

    mod_timer(&tj->timer, jiffies + TOWNSJOY_REFRESH_TIME);
}

int townsjoy_open(struct input_dev *dev)
{
    int i = *((int *) input_get_drvdata(dev));
    unsigned long flags;

    if (townsjoy[i]<=0) {
	return -ENODEV;
    }

    spin_lock_irqsave(&townsjoy_lock, flags);
    switch(townsjoy[i]) {
     case TOWNSJOY_MARTY_PAD:
     case TOWNSJOY_AJOY_PAD:
     case TOWNSJOY_AJOY_JOY:
	 padport_out(i|0x20, pads[i].trig|pads[i].com);
	 pads[i].n_timeout = 0;
	 pads[i].param = default_param;
	 break;
     case TOWNSJOY_TOWNS2_PAD:
     case TOWNSJOY_TOWNS6_PAD:
	 padport_out(i|0x20, pads[i].trig);
	 break;
     case TOWNSJOY_NO_PAD:
     default:
	 break;
    }
    spin_unlock_irqrestore(&townsjoy_lock, flags);

    mod_timer(&tj0->timer, jiffies + TOWNSJOY_REFRESH_TIME);
    return 0;
}

void townsjoy_close(struct input_dev *dev)
{
    del_timer(&tj0->timer);
}

static void __exit townsjoy_exit(void)
{
    int i;

    padport_unregist("pad");

    for (i = 0; i < N_PAD; i++)
	if (townsjoy[i])
	    input_unregister_device(tj0->dev[i]);

    kfree(tj0);

    printk(KERN_INFO "townsjoy: deinstalled\n");
}

static int __init townsjoy_init(void)
{
    int i, j;
    int error;
    char *name[N_PAD];
    int axes[N_PAD], buttons[N_PAD];

    if (townsjoy[0] < 0) return -ENODEV;

    if (padport_regist("pad")) {
	return (-EIO);
    }

    if (!(tj0 = kzalloc(sizeof(*tj0), GFP_KERNEL)))
	return 0;

    j = 0;
    for (i = 0; i < N_PAD; i++) {
	switch(townsjoy[i]) {
	 case TOWNSJOY_TOWNS2_PAD:
	     axes[j]    = 2;
	     buttons[j] = 4;
	     name[j]    = "TOWNS 2 buttons PAD";
	     j++;
	     break;
	 case TOWNSJOY_TOWNS6_PAD:
	     axes[j]    = 2;
	     buttons[j] = 8;
	     name[j]    = "TOWNS 6 buttons PAD";
	     j++;
	     break;
	 case TOWNSJOY_MARTY_PAD:
	     axes[j]    = 2;
	     buttons[j] = 5;
	     name[j]    = "MARTY PAD";
	     j++;
	     break;
	 case TOWNSJOY_AJOY_PAD:
	     axes[j]    = 2;
	     buttons[j] = 8;
	     name[j]    = "TOWNS ANALOG JOYSTICK (PAD mode)";
	     j++;
	     break;
	 case TOWNSJOY_AJOY_JOY:
	     axes[j]    = 4;
	     buttons[j] = 8;
	     name[j]    = "TOWNS ANALOG JOYSTICK (ANALOG mode)";
	     j++;
	     break;
	 case TOWNSJOY_NO_PAD:
	 default:
	     break;
	}
    }

    if (j == 0) return -ENODEV;

    timer_setup(&tj0->timer, townsjoy_timer, 0);

    for (i = 0; i < N_PAD; i++) {
	if (townsjoy[i]) {
	    struct input_dev *input_dev = input_allocate_device();
	    input_dev->open = townsjoy_open;
	    input_dev->close = townsjoy_close;
	    input_dev->evbit[0] = BIT(EV_KEY) | BIT(EV_ABS);

	    for(j=0; j<axes[i]; j++){
		set_bit(townsjoy_abs[j], input_dev->absbit);
	    }
	    for(j=0; j<buttons[i]; j++){
		set_bit(townsjoy_key[j], input_dev->keybit);
	    }

	    if (axes[i] == 2) {
		for (j = 0; j < 2; j++) {
		    input_set_abs_params(input_dev, ABS_X + j,
					 -1, 1, 0, 0);
		}
	    } else {
		for (j = 0; j < 2; j++) {
		    input_set_abs_params(input_dev, ABS_X + j,
					 -127, 126, 0, 0);
		}
	    }

	    input_dev->name = name[i];
	    input_dev->id.bustype = BUS_PADPORT;
	    input_dev->id.vendor = 0x0001;
	    input_dev->id.product = townsjoy[i];
	    input_dev->id.version = 0x0100;

	    tj0->num[i] = i;
	    input_set_drvdata(input_dev, &(tj0->num[i]));

	    tj0->dev[i] = input_dev;

	    error = input_register_device(tj0->dev[i]);
	    if (error) {
		input_free_device(tj0->dev[i]);
 		printk(KERN_ERR "Unable to register %s at padport %s\n",
		   name[i], i?"right":"left");
		townsjoy[i] = 0;
	    } else {
		printk(KERN_INFO "input : %s at padport %s\n",
		   name[i], i?"right":"left");
	    }
	}
    }

    return 0;
}

module_init(townsjoy_init);
module_exit(townsjoy_exit);

#ifndef MODULE
static int __init townsjoy_setup(char *str)
{
	int i;
	int ints[4];
        str = get_options(str, ARRAY_SIZE(ints), ints);
	for (i = 0; i <= ints[0] && i < 2; i++) townsjoy[i] = ints[i+1];
	return 1;
}
__setup("townsjoy=", townsjoy_setup);
#endif

MODULE_AUTHOR("S.Nomura, kwmt, S.Nishi, O.Kurati");
MODULE_DESCRIPTION("TOWNS PAD driver (joystick compatible)");
MODULE_LICENSE("GPL");
