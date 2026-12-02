// SPDX-License-Identifier: GPL-2.0-only
/*
 * pad_probe.c -- TOWNS PAD port device probe
 *   Written by S.Nomura, NIFTY:GBB00111
 *
 *   major: 10
 *
 *   gcc -c -O2 pad_probe.c
 *
 *   mknod /dev/mouse0 c 10 79
 *
 */
#include <linux/module.h>
#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/errno.h>
#include <linux/fcntl.h>
#include <linux/padport.h>
#include <linux/timer.h>
#include <linux/delay.h>
#include <linux/miscdevice.h>
#include <linux/spinlock.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <asm/io.h>

#define N_PORT (2)
#define TRIG_ENABLE (0x03)
#define COM_ENABLE (0x04)
/* type */
#define DEV_PAD   (0)
#define DEV_MOUSE (1)
#define DEV_AJOY  (2)

static DEFINE_SPINLOCK(pad_probe_lock);

static int port_probe(int dev)
{
  u_char pad[4], strobe;
  unsigned long flags;
  int n;

  strobe = TRIG_ENABLE;
  n = 4;
  spin_lock_irqsave(&pad_probe_lock, flags);
  while (--n >= 0){
    strobe ^= COM_ENABLE;
    padport_out(dev, strobe);
    asm(""); /* for gcc-2.5.8 */
    udelay(110);
    pad[n] = padport_in(dev) & 0x3f;
  }
  udelay(300);
  spin_unlock_irqrestore(&pad_probe_lock, flags);
#ifdef DEBUG
  printk("%d: ", dev);
  n = 4;
  while (--n >= 0)
    printk("0x%02x ", pad[n]);
  printk("\n");
#endif
     /*** analyze ***/
  /* PAD ? */
  flags = 0;
  n = 4;
  while (--n >= 0)
    if (pad[n] != IS_PAD)
      flags = 1;
  if  (flags == 0)
    return (DEV_PAD);
  /* MOUSE ? */
  flags = 0;
  n = 4;
  while (--n >= 0)
    if ((pad[n] & 0x30) != 0x30)
      flags = 1;
  if (flags == 0)
    return (DEV_MOUSE);
  
  return (DEV_AJOY);
}

static int port_id;

static int port_open(struct inode * inode, struct file * file)
{
  port_id = 0;

  return (0);
}

static int port_close(struct inode * inode, struct file * file)
{
  padport_out(-1, 0xff);

  return 0;
}

static ssize_t port_read(struct file * file, char __user * buffer,
		      size_t count, loff_t *ppos)
{
  int n, device[N_PORT];
  ssize_t read=0;

  n = count / sizeof (long);
  while (--n >= 0){
    device[port_id] = port_probe(port_id);
    put_user(device[port_id], (int *)buffer);
    buffer += sizeof (long);
    read += sizeof (long);
    if (++port_id == N_PORT)
      port_id = 0;
  }
  return (read);
}

static struct file_operations port_fops = {
    .read	= port_read,
    .open	= port_open,
    .release	= port_close,
};

static struct miscdevice towns_port = {
  TOWNS_PADPROBE_MINOR, "FM-TOWNS pad-port probe", &port_fops
};

int init_module(void)
{
  if (padport_regist("probe")) {
    return (-EIO);
  }
 
  if(misc_register(&towns_port)) {
    printk("pad_probe:Can't register device\n");
    padport_unregist("probe");
    return (-EIO);
  }

  printk(KERN_INFO "TOWNS PAD Probe: installed\n");
  return 0;
}

void cleanup_module(void)
{
  misc_deregister(&towns_port);
  padport_unregist("probe");
  printk(KERN_INFO "TOWNS PAD Probe: deinstalled\n");
}

MODULE_AUTHOR("S.Nomura");
MODULE_DESCRIPTION("TOWNS PAD port device probe");
MODULE_LICENSE("GPL");
