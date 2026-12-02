// SPDX-License-Identifier: GPL-2.0-only
/*
 * padport.c -- TOWNS padport driver 
 *   Written by S.Nomura, NIFTY:GBB00111
 *
 *  1995,3.  separate device I/F --> module
 *  1996,4.  modulize by S.Nishi
 *           pad_xxx -> padport_xxx
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/padport.h>
#include <linux/ioport.h>
#include <asm/io.h>

EXPORT_SYMBOL(padport_out);
EXPORT_SYMBOL(padport_regist);
EXPORT_SYMBOL(padport_unregist);
EXPORT_SYMBOL(padport_open);
EXPORT_SYMBOL(padport_close);

#define PAD1_MASK  (PAD1_COM | 0x03)
#define PAD2_MASK  (PAD2_COM | 0x0c)

static int usecount[2];

/*
 * PAD port output function
 *   port       0: LEFT port, 1: RIGHT port
 *   value      bit 2: COM, bit1: TRIG2, bit0: TRIG1
 */
int padport_out(int port, int value)
{
  static int cur_val = 0x00;

  switch (port){
  case 0x00:
    cur_val = ((value & 0x4) << 2) | (value & 0x03) | (cur_val & ~PAD1_MASK);
    break;
  case 0x01:
    cur_val = ((value & 0x4) << 3) | ((value & 0x03) << 2) | (cur_val & ~PAD2_MASK);
    break;
  case 0x10:
    cur_val = (value & PAD1_MASK) | (cur_val & ~PAD1_MASK);
    break;
  case 0x11:
    cur_val = (value & PAD2_MASK) | (cur_val & ~PAD2_MASK);
    break;
  case 0x20:
    cur_val = value | (cur_val & ~PAD1_MASK);
    break;
  case 0x21:
    cur_val = value | (cur_val & ~PAD2_MASK);
    break;
  case -1:
    cur_val = value;
    break;
  }
  outb(cur_val, PADPORT_CTRL_PORT);
  return (cur_val);
}

int padport_open(int port)
{
  if(usecount[port]>0) {
    return -EBUSY;
  }
  usecount[port]++;
  return 0;
}

int padport_close(int port)
{
  if(usecount[port]<=0) {
    return -EINVAL;
  }
  usecount[port]--;
  return 0;
}

int padport_regist(const char *name)
{
  return 0;
}

int padport_unregist(const char *name)
{
  return 0;
}

static void __exit towns_padport_exit(void)
{
    release_region(PADPORT1_PORT,8);
    printk(KERN_INFO "TOWNS PAD-PORT driver: unregistered.\n");
}

static int __init towns_padport_init(void)
{
    if(!request_region(PADPORT1_PORT,8,"padport")) {
	return -EIO;
    }

    padport_out(-1, 0xff);
    printk(KERN_INFO "TOWNS PAD-PORT driver.\n");

    return 0;
}

MODULE_AUTHOR("S.Nomura, S.Nishi");
MODULE_DESCRIPTION("TOWNS padport driver");
MODULE_LICENSE("GPL");

module_init(towns_padport_init);
module_exit(towns_padport_exit);
