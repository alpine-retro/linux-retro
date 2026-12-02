// SPDX-License-Identifier: GPL-2.0-only
/*
 * TOWNS PAD driver
 *
 * 1994,10.20.	 S.Nomura
 * 1995, 1.15.	 kwmt		support analog joy stick
 * 1995, 2. 1.	 kwmt		set analog joy stick to fastest mode
 * 1995, 7.21.	 kwmt		use pad_out() in TOWNS PAD-PORT driver
 * 1996, 2.19.	 S.Nomura	redirect to keyboard
 * 1996, 4. 3.	 S.Nishi	use misc device manager in misc.c
 *
#if 0
 * mknod /dev/pad c 11 0
 *   minor:  bit  7..6	 5..3	2..0
 *		    |	   |	  0:LEFT port, 1:RIGHT port, 2-7:reserved
 *		    |	   0:2 button pad, 1:marty pad, 2:6 button pad,
 *		    |	   3:analog joy stick, 3-7:reserved
 *		    0:struct pad_event, 1:struct ajoy_event, 2-3:reserved
#endif
 *
 */

#include <linux/module.h>
#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/errno.h>
#include <linux/fcntl.h>
#include <linux/timer.h>
#include <linux/miscdevice.h>
#include <linux/poll.h>
#include <linux/spinlock.h>
#include <linux/fs.h>
#include <linux/padport.h>
#include <linux/pad.h>
#include <linux/townskbd.h>
#include <asm/io.h>
#include <asm/ptrace.h>

#define N_PAD	     2
static struct pad_status pads[N_PAD] = {
  { 0, 0, PAD1_TRIG, PAD1_COM, 0, 0, 0, },
  { 0, 1, PAD2_TRIG, PAD2_COM, 0, 0, 0, },
};

static DEFINE_SPINLOCK(pad_lock);

static wait_queue_head_t pad_i_wait[N_PAD];

static inline int padminor(struct inode *inode)
{
  switch(iminor(inode)) {
  case TOWNS_PAD00_MINOR:
    return 0;
  case TOWNS_PAD01_MINOR:
    return 8;
  case TOWNS_PAD02_MINOR:
    return 16;
  case TOWNS_PAD03_MINOR:
    return 24;
  case TOWNS_PAD10_MINOR:
    return 1;
  case TOWNS_PAD11_MINOR:
    return 9;
  case TOWNS_PAD12_MINOR:
    return 17;
  case TOWNS_PAD13_MINOR:
    return 25;
  case TOWNS_AJOY0_MINOR:
    return 88;
  case TOWNS_AJOY1_MINOR:
    return 89;
  default:
    printk("TOWNS PAD:illegal major number.");
    return -1;
  }
}

static int n_clients = 0;

#define EXPIRE	 2
static void pad_polling(struct timer_list *unused);
static DEFINE_TIMER(polling_timer, pad_polling);
static unsigned long rate = EXPIRE;

#define AJOY_TIMEOUT 10000

static void pad_enqueue(struct pad_status *, struct ajoy_event *);

static void pad_polling(struct timer_list *unused)
{
  struct pad_status *p;
  struct ajoy_event ev;
  int data, dev;

  mod_timer(&polling_timer, jiffies+rate);
  for (dev = 0, p = pads; dev < N_PAD; dev++, p++) {
    if (!p->active)
      continue;
    if (p->mode == PAD_AJOY) {
      int i, xhl, timeout;
      unsigned char buf[12];
      static const unsigned long
	low[4] = { PAD_FWD, PAD_LEFT, PAD_XFWD, PAD_XLO, },
      high[4] = { PAD_BACK, PAD_RIGHT, PAD_XBACK, PAD_XHI, };

      padport_out(dev|0x20, p->trig);
      timeout = AJOY_TIMEOUT;
      xhl = 0;
      for (i = 0; i < 12; i++) {
	while (((data = padport_in(p->port)) & (_AJOY_XACK|_AJOY_XHL)) != xhl)
	  if (--timeout <= 0) {
	    p->n_timeout++;
	    padport_out(dev|0x20, p->trig|p->com);
	    goto NEXT_PORT;
	  }
	padport_out(dev|0x20, p->trig|p->com);
	buf[i] = data;
	xhl ^= _AJOY_XHL;
      }
      ev.buttons = (((~buf[_OFFSET_AABB] & _PAD_MASK) << _AJOY_AABB_SHIFT) |
		    ((~buf[_OFFSET_HIJK] & _PAD_MASK) << _AJOY_HIJK_SHIFT));
      data = ~buf[_OFFSET_ABCD];
      if (data & _AJOY_A)   ev.buttons |= PAD_A;
      if (data & _AJOY_B)   ev.buttons |= PAD_B;
      if (data & _AJOY_C)   ev.buttons |= PAD_C;
      if (data & _AJOY_D)   ev.buttons |= PAD_D;
      data = ~buf[_OFFSET_E12RUNSEL];
      if (data & _AJOY_E1)  ev.buttons |= PAD_E1;
      if (data & _AJOY_E2)  ev.buttons |= PAD_E2;
      if (data & _AJOY_RUN) ev.buttons |= PAD_RUN;
      if (data & _AJOY_SEL) ev.buttons |= PAD_SEL;
      for (i = 0; i < 4; i++) {
	ev.sticks[i] = (((buf[_OFFSET_HI + i] & _PAD_MASK) << _AJOY_HI_SHIFT) |
			((buf[_OFFSET_LO + i] & _PAD_MASK)));
	if (ev.sticks[i] < (int)p->param.center[i] - (int)p->param.nosens[i])
	  ev.buttons |= low[i];
	else if (p->param.center[i] + p->param.nosens[i] <= ev.sticks[i])
	  ev.buttons |= high[i];
      }
      goto ENQUEUE;
    }
    data = ~padport_in(p->port);
    ev.buttons = 0;
    if ((data & (_PAD_LEFT|_PAD_RIGHT)) == (_PAD_LEFT|_PAD_RIGHT)){
      ev.buttons |= PAD_RUN;
      data &= ~(_PAD_LEFT|_PAD_RIGHT);
    }
    if ((data & (_PAD_FWD|_PAD_BACK)) == (_PAD_FWD|_PAD_BACK)){
      ev.buttons |= PAD_SEL;
      data &= ~(_PAD_FWD|_PAD_BACK);
    }
    ev.buttons |= data & (_PAD_FWD|_PAD_BACK|_PAD_LEFT|_PAD_RIGHT);
    if (data & _PAD_A)
      ev.buttons |= PAD_A;
    if (data & _PAD_B)
      ev.buttons |= PAD_B;
    switch (p->mode){
    case PAD_MARTY:
      if (!(data & _PAD_COM))
	ev.buttons |= PAD_ZOOM;
      break;
    case PAD_6BUTTON:
      padport_out(dev|0x20, p->trig|p->com);
      padport_in(p->port);
      data = ~padport_in(p->port);
      padport_out(dev|0x20, p->trig);
      ev.buttons |= ((data & _PAD_MASK) << _PAD_CXYZ_SHIFT);
      break;
    }
  ENQUEUE:
    pad_enqueue(p, &ev);
  NEXT_PORT:
    ;
  }
}

static void pad_enqueue(struct pad_status *pad, struct ajoy_event *ev)
{
  struct ajoy_event *p;
  u_long b, changes;
  u_char upflag;
  int i, n, mask, stick_change;
  struct pad_command *s;

  changes = ev->buttons ^ pad->last_button;
  stick_change = (*(long *)ev->sticks != pad->last_sticks);
  if (changes == 0 && (pad->mode != PAD_AJOY || !stick_change))
    return;
  /* redirect check */
  b = ev->buttons;
  for (i=0, mask=0x000001, s=pad->redirect; i < 24; i++, mask<<=1, s++){
    if (changes & mask){
      if (s->len){ /* redirect ? */
	upflag = (b & mask) ? 0x00 : 0x10;
	for (n = 0; n < s->len; n++)
	    kbd_keycode(s->cmd[n*2+1], upflag?0:1, 0);
	changes &= ~mask;
      }
    }
  }

  pad->last_button = ev->buttons;
  pad->last_sticks = *(long *)ev->sticks;
  if (changes == 0 && (pad->mode != PAD_AJOY || !stick_change))
    return;

  if (pad->count == PAD_QUE_SIZE){ /* over flow */
    pad->ovf++;
    return;
  }
  p = pad->put;
  *p++ = *ev;
  if (p == pad->limit)
    p = pad->ev;
  pad->put = p;
  pad->count++;

  if (pad->inode) {
      int dev = padminor(pad->inode) & PAD_DEV_MASK;
      wake_up_interruptible(&pad_i_wait[dev]);
  }
  if (waitqueue_active(&pad->proc))
    wake_up_interruptible(&pad->proc);
}

static const struct ajoy_param default_param = {
  { 0x20, 0x20, 0x20, 0x20, }, { 0x80, 0x80, 0x80, 0x80, },
};

static const size_t sizeofevent[] = {
  sizeof (struct pad_event),
  sizeof (struct ajoy_event),
};

static int pad_open(struct inode * inode, struct file * file)
{
    int dev, mode;
    int type, i;
    unsigned long flags;

    dev = padminor(inode);
    mode = (dev & PAD_MODE_MASK) >> PAD_MODE_SHIFT;
    type = (dev & PAD_TYPE_MASK) >> PAD_TYPE_SHIFT;
    dev &= PAD_DEV_MASK;

    if (type >= sizeof sizeofevent / sizeof sizeofevent[0])
	return -ENODEV;
    if (dev >= N_PAD)
	return -ENODEV;
    if (n_clients == INT_MAX)
	return -EBUSY;
    if (++pads[dev].active == 1){	/* trigger on	0-->1 transition */
	spin_lock_irqsave(&pad_lock, flags);
	if (mode == PAD_MARTY || mode == PAD_AJOY)
	    padport_out(dev|0x20, pads[dev].trig|pads[dev].com);
	else
	    padport_out(dev|0x20, pads[dev].trig);

	spin_unlock_irqrestore(&pad_lock, flags);
	pads[dev].inode = inode;
	init_waitqueue_head(&pads[dev].proc);
	pads[dev].button = pads[dev].last_button = 0;
	pads[dev].last_sticks = 0;
	pads[dev].param = default_param;
	/* initialize redirect */
	for (i = 0; i < 24; i++)
	    pads[dev].redirect[i].len = 0;
	/* initialize event queue */
	pads[dev].put = pads[dev].get = pads[dev].ev;
	pads[dev].limit = pads[dev].ev + PAD_QUE_SIZE;
	pads[dev].count = 0;
	pads[dev].ovf = 0;
	pads[dev].n_timeout = 0;
    }
    else if (mode != pads[dev].mode) {
	--pads[dev].active;
	return -EBUSY;
    }
    pads[dev].mode = mode;
    if (++n_clients == 1){	/* trigger on	 0-->1 transition */
	/* polling timer start */
	polling_timer.expires = jiffies+rate;
	add_timer(&polling_timer);
    }

    return 0;
}

static int pad_close(struct inode * inode, struct file * file)
{
  int dev;

  dev = padminor(inode) & PAD_DEV_MASK;
  if (pads[dev].active == 0)
    return -1;
  if (--pads[dev].active == 0){	/* trigger on	1-->0 transition */
    pads[dev].inode = NULL;
  }
  if (--n_clients == 0){	/* trigger on	 1-->0 transition */
    timer_delete(&polling_timer);
  }

  return(0);
}

static ssize_t pad_write(struct file * file, const char __user * buffer, size_t count,
			 loff_t *ppos)
{
    struct inode *inode = file_inode(file);
    int dev, n;
    int evsize;
    struct pad_status *pad;
    struct ajoy_event ev;
    unsigned long flags;

    dev = padminor(inode);
    evsize = sizeofevent[(dev & PAD_TYPE_MASK) >> PAD_TYPE_SHIFT];
    dev &= PAD_DEV_MASK;
    pad = pads + dev;
    if (count < evsize)
	return -EINVAL;
    count /= evsize;
    n = count;
    while (--n >= 0){
	get_user(((u_long *)&ev)[0], (u_long __user *)buffer);
	get_user(((u_long *)&ev)[1], ((u_long __user *)buffer) + 1);
	if (evsize >= sizeof (u_long) * 3)
	    get_user(((u_long *)&ev)[2], ((u_long __user *)buffer) + 2);
	buffer += evsize;
	spin_lock_irqsave(&pad_lock, flags);
	if (pad->count == PAD_QUE_SIZE){
	    if (file->f_flags & O_NONBLOCK){
		spin_unlock_irqrestore(&pad_lock, flags);
		return (count - n - 1) * evsize;
	    }
	    wait_event_interruptible_timeout(pad->proc,
		   ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
		    (current->pending.signal.sig[1] & ~current->blocked.sig[1]))
					     && pad->count == PAD_QUE_SIZE,
					     MAX_SCHEDULE_TIMEOUT);
	    if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
		(current->pending.signal.sig[1] & ~current->blocked.sig[1])) {
		spin_unlock_irqrestore(&pad_lock, flags);
		return -EINTR;
	    }
	}
	pad_enqueue(pad, &ev);
	spin_unlock_irqrestore(&pad_lock, flags);
    }
    return (count - n - 1) * evsize;
}

static ssize_t pad_read(struct file * file, char __user * buffer, size_t count, 
			loff_t *ppos)
{
    struct inode *inode = file_inode(file);
    int dev, n;
    int evsize;
    struct pad_status *pad;
    struct ajoy_event *p;
    unsigned long flags;

    dev = padminor(inode);
    evsize = sizeofevent[(dev & PAD_TYPE_MASK) >> PAD_TYPE_SHIFT];
    dev &= PAD_DEV_MASK;
    pad = pads + dev;
    if (count < evsize) 
	return -EINVAL;
    if (file->f_flags & O_NONBLOCK){
	if (pad->count == 0)
	    return -EAGAIN;
    } else {
	spin_lock_irqsave(&pad_lock, flags);
	wait_event_interruptible_timeout(pad->proc,
	       ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
		(current->pending.signal.sig[1] & ~current->blocked.sig[1]))
					 && pad->count == 0,
					 MAX_SCHEDULE_TIMEOUT);
	spin_unlock_irqrestore(&pad_lock, flags);
	if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	    (current->pending.signal.sig[1] & ~current->blocked.sig[1]))
	    return -EINTR;
    }
    count /= evsize;
    if (count > pad->count)
	count = pad->count;
    n = count;
    p = pad->get;
    while (--n >= 0){
	put_user(((u_long *)p)[0], ((u_long __user *)buffer));
	put_user(((u_long *)p)[1], ((u_long __user *)buffer) + 1);
	if (evsize >= sizeof (u_long) * 3)
	    put_user(((u_long *)p)[2], ((u_long __user *)buffer) + 2);
	buffer += evsize;
	if (++p == pad->limit)
	    p = pad->ev;
    }
    pad->count -= count;
    pad->get = p;
    return (count * evsize);
}

static unsigned int pad_select(struct file * file, poll_table * wait)
{
    struct inode *inode = file_inode(file);
    int dev;

    dev = padminor(inode) & PAD_DEV_MASK;
    poll_wait(file, &pad_i_wait[dev], wait);
    if (pads[dev].count > 0)
	return POLLIN | POLLRDNORM;
    return 0;
}

static long pad_ioctl(struct file *file,
		     unsigned int cmd, unsigned long arg)
{
    struct pad_status *p;
    struct pad_redirect param;
    struct inode *inode = file_inode(file);

    p = pads + (padminor(inode) & PAD_DEV_MASK);
    switch (cmd){
     case PADIOCGETRATE:
	 put_user(rate, (u_long __user *)arg);
	 break;
     case PADIOCSETRATE:
	 rate = arg;
	 polling_timer.expires = rate;
	 break;
     case PADIOCGETOVF:
	 put_user(p->ovf, (int __user *)arg);
	 break;
     case PADIOCSETOVF:
	 p->ovf = arg;
	 break;
     case PADIOCGETAJPAR:
	 put_user(((u_long *)&p->param)[0], ((u_long __user *)arg));
	 put_user(((u_long *)&p->param)[1], ((u_long __user *)arg) + 1);
	 break;
     case PADIOCSETAJPAR:
	 get_user(((u_long *)&p->param)[0],(u_long __user *)arg);
	 get_user(((u_long *)&p->param)[1],((u_long __user *)arg) + 1);
	 break;
     case PADIOCGETAJTMOT:
	 put_user(p->n_timeout, (int __user *)arg);
	 break;
     case PADIOCSETAJTMOT:
	 p->n_timeout = arg;
	 break;
     case PADIOCLASTBTN:
	 put_user(p->last_button, (u_long __user *)arg);
	 break;
     case PADIOCLASTSTICK:
	 put_user(p->last_sticks, (long __user *)arg);
	 break;
     case PADIOCGETCMD:
	 if (copy_from_user(&param, (u_long __user *)arg, sizeof param))
	     return -EFAULT;
	 if (param.key < 0  ||  23 < param.key)
	     return -EINVAL;
	 param.cmd = p->redirect[param.key];
	 if (copy_to_user((u_long __user *)arg, &param, sizeof param))
	     return -EFAULT;
	 break;
     case PADIOCSETCMD:
	 if (copy_from_user(&param, (u_long __user *)arg, sizeof param))
	     return -EFAULT;
	 if (param.key < 0  ||  23 < param.key)
	     return -EINVAL;
	 p->redirect[param.key] = param.cmd;
	 break;
     default:
	 return -EINVAL;
    }
    return 0;
}

static struct file_operations pad_fops = {
    .read		= pad_read,
    .write		= pad_write,
    .poll		= pad_select,
    .unlocked_ioctl	= pad_ioctl,
    .open		= pad_open,
    .release		= pad_close,
};

#define NPADDEVS 10

static struct miscdevice towns_pad[NPADDEVS] = {
    {TOWNS_PAD00_MINOR, "pad00", &pad_fops}, /* FM-TOWNS pad 2 button left */
    {TOWNS_PAD01_MINOR, "pad01", &pad_fops}, /* FM-TOWNS pad Marty left */
    {TOWNS_PAD02_MINOR, "pad02", &pad_fops}, /* FM-TOWNS pad 6 button left */
    {TOWNS_PAD03_MINOR, "pad03", &pad_fops}, /* FM-TOWNS pad analog joystick left */
    {TOWNS_PAD10_MINOR, "pad10", &pad_fops}, /* FM-TOWNS pad 2 button right */
    {TOWNS_PAD11_MINOR, "pad11", &pad_fops}, /* FM-TOWNS pad Marty right */
    {TOWNS_PAD12_MINOR, "pad12", &pad_fops}, /* FM-TOWNS pad 6 button right */
    {TOWNS_PAD13_MINOR, "pad13", &pad_fops}, /* FM-TOWNS pad analog joystick right */
    {TOWNS_AJOY0_MINOR, "ajoy0", &pad_fops}, /* FM-TOWNS analog joystick left */
    {TOWNS_AJOY1_MINOR, "ajoy1", &pad_fops} /* FM-TOWNS analog joystick right */
};

static int __init towns_pad_init(void)
{
    int i;

    if (padport_regist("pad")) {
	return (-EIO);
    }

    for(i=0;i<NPADDEVS;i++) {
	if(misc_register(&towns_pad[i])) {
	    printk("towns pad:Can't register device\n");
	    for(i--;i>=0;i--) {
		misc_deregister(&towns_pad[i]);
	    }
	    padport_unregist("pad");
	    return (-EIO);
	}
    }
    printk(KERN_INFO "TOWNS PAD: installed\n");
    return 0;
}

static void __exit towns_pad_exit(void)
{
    int i;

    for(i=NPADDEVS-1;i>=0;i--) {
	misc_deregister(&towns_pad[i]);
    }
    padport_unregist("pad");
    printk(KERN_INFO "TOWNS PAD: deinstalled\n");
}

MODULE_AUTHOR("S.Nomura, kwmt, S.Nishi");
MODULE_DESCRIPTION("TOWNS PAD driver");
MODULE_LICENSE("GPL");

module_init(towns_pad_init);
module_exit(towns_pad_exit);
