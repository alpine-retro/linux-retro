// SPDX-License-Identifier: GPL-2.0-only
/*
 *   KANJI-ROM driver
 *
 *   Written by T.MATSUBARA
 *   1994.12.25
 *   Fixed for misc.c by S.Nishi
 *   1996.4.3
 *   Modulized by T.MATSUBARA
 *   1996.10.16
 */

#include <linux/module.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/sched.h>
#include <linux/mm.h>
#include <linux/kernel.h>
#include <linux/krom.h>
#include <linux/ioport.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <asm/io.h>

struct KanjiRom kanjiRom;

static char *krommap;
#define K16FONT_BASE	krommap
#define ANKFONT_BASE	(K16FONT_BASE + 0x3d800)

static ssize_t krom_read(struct file * file, char __user * buf, size_t count,
			loff_t *ppos)
{
	unsigned long p = file->f_pos;

	if (count < 0)
		return -EINVAL;
	if (p >= kanjiRom.size)
		return 0;
	if (count > kanjiRom.size - p)
		count = kanjiRom.size - p;
	if (copy_to_user(buf, (void *)(K16FONT_BASE + p), count))
	    return -EINVAL;
	*ppos += count;
	return count;
}

static long long krom_llseek(struct file * file,
                            loff_t offset, int orig)
{
	switch (orig) {
		case 0:
			file->f_pos = offset;
			return file->f_pos;
		case 1:
			file->f_pos += offset;
			return file->f_pos;
		default:
			return -EINVAL;
	}
	if (file->f_pos < 0)
		return 0;
	return file->f_pos;
}

static int krom_mmap(struct file *file, struct vm_area_struct *vma)
{
    if (vma->vm_pgoff)
	return -ENXIO;
    if (remap_pfn_range(vma, vma->vm_start,
			(kanjiRom.base>>PAGE_SHIFT)+vma->vm_pgoff,
			vma->vm_end - vma->vm_start, vma->vm_page_prot))
	return -EAGAIN;
    return (0);
}

static long krom_ioctl(struct file * file,
		       unsigned int cmd, unsigned long arg)
{
  unsigned char code;
  unsigned char *bits_h, *bits_l;
  int i, *p = (int __user *)arg;
  unsigned long l;

  switch(cmd) {
  case KROMIOCANK:
    if (!access_ok(p, sizeof(u_long))) return -EFAULT;
    get_user(code, p++);
    if (!access_ok(p, sizeof(u_long))) return -EFAULT;
    get_user(arg,p);
    if (!access_ok((char*)arg, 16)) return -EFAULT;
    if (copy_to_user((char __user *)arg, (char*)(ANKFONT_BASE+(code<<4)), 16))
	return -EFAULT;
    break;
  case KROMIOCK16:
    if (!access_ok(p, sizeof(u_long)*4)) return -EFAULT;
    get_user(l, &p[2]);
    if (!access_ok((char*)l, 16))
      return -EFAULT;
    get_user(l, &p[3]);
    if (!access_ok((char*)l, 16))
      return -EFAULT;
    get_user(l, p++);
    outb(l,KANJI_CODE1);
    get_user(l, p++);
    outb(l,KANJI_CODE2);
    get_user(l, p++);
    bits_h = (u_char*)l;
    get_user(l, p++);
    bits_l = (u_char*)l;
    for(i=0;i<16;i++,bits_h++,bits_l++) {
	put_user(inb(KANJI_DATA1), (unsigned char __user *) bits_l);
	put_user(inb(KANJI_DATA2), (unsigned char __user *) bits_h);
    }
    break;
  }
  return 0;
}

static int krom_open(struct inode * inode, struct file * file)
{
  if (iminor(inode) != TOWNS_KROM_MINOR)
    return (-ENODEV);

  return (0);
}

static int krom_close(struct inode * inode, struct file * file)
{
  return 0;
}

static struct file_operations krom_fops = {
    .llseek		= krom_llseek,
    .read		= krom_read,
    .unlocked_ioctl	= krom_ioctl,
    .mmap		= krom_mmap,
    .open		= krom_open,
    .release		= krom_close,
};

static struct miscdevice towns_krom = {
  TOWNS_KROM_MINOR, "krom", &krom_fops
};

static int __init krom_init(void)
{
  kanjiRom.base = 0xffffffff;
  kanjiRom.size= 0;
  if ((inb(0x30) & 0xf8) == 0x00){ /* TOWNS */
    kanjiRom.size = KROM_SIZE;
    if ((inb(0x30) & 0x07) == 0x03) /* TOWNS2(386SX) */
      kanjiRom.base = KROM_BASE2;
    else
      kanjiRom.base = KROM_BASE;
  }
  krommap = NULL;
  if(kanjiRom.size != 0) {
    krommap = ioremap(kanjiRom.base, kanjiRom.size);
  }

  if(!request_region(KANJI_CODE1,4,"krom")) {
    return -EIO;
  }

  if(misc_register(&towns_krom)) {
    printk("towns krom:Can't register device\n");
    release_region(KANJI_CODE1,4);
  }

  printk(KERN_INFO "TOWNS KANJI-ROM driver.\n");

  return 0;
}

static void __exit krom_exit(void)
{
  if(krommap != NULL) {
      iounmap(krommap);
  }
  misc_deregister(&towns_krom);
  release_region(KANJI_CODE1,4);
  printk(KERN_INFO "TOWNS KANJI-ROM driver: released\n");
}

MODULE_DESCRIPTION("KANJI-ROM driver");
MODULE_LICENSE("GPL");

module_init(krom_init);
module_exit(krom_exit);
