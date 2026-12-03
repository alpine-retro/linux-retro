// SPDX-License-Identifier: GPL-2.0-only
/*
 *	IC memory card driver
 *
 *	Written 1992,1993 by TAKEMATS (T.MATSUBARA)
 *
 *      1996.4  Support Vector Moji Pattern Card
 *              by T.Shinagawa(NIFTY:GFD04031)
 */

#include <linux/module.h>
#include <linux/sched.h>
#include <linux/fs.h>
#include <linux/msdos_fs.h>
#include <linux/minix_fs.h>
#include <linux/ext2_fs.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/major.h>
#include <linux/init.h>
#include <linux/blk-mq.h>
#include <asm/io.h>

#define MAJOR_NR FMICCARD_MAJOR

#define FMICCARD_NAME "iccard"

static int size = 0;

module_param(size, int, 0);

static unsigned long  ic_start;
static int   ic_length;
static volatile int  ic_busy = 0;
struct vector_font_header {
  char magic[6];
  char __r[10+13];
  unsigned char size[3];
};
#define IC_STATUS	0x048a
#define IC_LENGTH	128*1024
static char *icbase;
static char *ptbase;

static DECLARE_WAIT_QUEUE_HEAD(ic_wait);

static void ic_load(void);

static struct block_device_operations ic_fops;
static struct gendisk *fmiccard_gendisk;

static struct blk_mq_tag_set ic_tag_set;

static unsigned int ic_check_events(struct gendisk *disk, unsigned int clearing)
{
  int status;

  status = inb_p(IC_STATUS);
  if (status & 0x80) {
    printk(KERN_INFO "IC card: media changed\n");
    ic_load();
    return DISK_EVENT_MEDIA_CHANGE;
  }
  return 0;
}

static blk_status_t ic_queue_rq(struct blk_mq_hw_ctx *hctx,
				const struct blk_mq_queue_data *bd)
{
  unsigned long	addr, start;
  int   len, status;
  char *base;
  struct request *req = bd->rq;

  wait_event_timeout(ic_wait, !ic_busy, MAX_SCHEDULE_TIMEOUT);
  ic_busy = 1;

  blk_mq_start_request(req);

  status = inb_p(IC_STATUS);
  start = ic_start;
  base = icbase;

  if (status & 0x80) {
    printk(KERN_INFO "IC card: media changed\n");
    ic_load();
    status = inb_p(IC_STATUS);
  }
  if (status & 0x30)
    printk("IC card: battery empty\n");

  addr = (blk_rq_pos(req) << 9) + start;
  len = blk_rq_sectors(req) << 9;
  if (addr+len > ic_length || !ic_length) {
    blk_mq_end_request(req, BLK_STS_IOERR);
    wake_up( &ic_wait );
    ic_busy = 0;
    return BLK_STS_OK;
  }
  switch(rq_data_dir(req)) {
  case WRITE:
    if (status & 0x01 || ic_start) {
      printk("IC card: write protected\n");
      blk_mq_end_request(req, BLK_STS_IOERR);
      wake_up( &ic_wait );
      ic_busy = 0;
      return BLK_STS_OK;
    }
    memcpy(base+addr, bio_data(req->bio), len);
    break;
  case READ:
      memcpy(bio_data(req->bio), base+addr, len);
    break;
  default:
    panic("IC card: unknown fmiccard command !\n");
    break;
  }
  blk_mq_end_request(req, BLK_STS_OK);
  wake_up( &ic_wait );
  ic_busy = 0;
  return BLK_STS_OK;
}

static const struct blk_mq_ops ic_mq_ops = {
	.queue_rq	= ic_queue_rq,
};

static int fmiccard_open(struct gendisk *disk, blk_mode_t mode)
{
    if (inb_p(IC_STATUS) & 0x80) {
	printk(KERN_INFO "IC card: media changed\n");
	ic_load();
    }
    if(ic_length==0) {
	return (-EBUSY);
    }

    return (0);
}

static void fmiccard_release(struct gendisk *disk)
{
}

static struct block_device_operations ic_fops = {
    .open		=	fmiccard_open,
    .release		=	fmiccard_release,
    .check_events	=	ic_check_events,
};

void ic_load(void)
{
  char ipl[7];
  struct minix_super_block *minixsb;
  struct vector_font_header *vectorsb;
  struct fat_boot_sector *msdossb;

  ic_length = ic_start = 0;
  set_capacity(fmiccard_gendisk, 0);
  printk("IC card: ");
  if (inb_p(IC_STATUS) & 0x06) {
    printk("not ready.\n");
    return;
  }
  if (0 < size && size <= 16 * 1024) {
    ic_length = size * 1024;
    set_capacity(fmiccard_gendisk, ic_length >> 9);
    printk("%dk bytes from module parameter.\n", ic_length/1024);
    return;
  }

  /* Try minix */
  minixsb = (struct minix_super_block *) (icbase + 1024);
  if (minixsb->s_magic == MINIX_SUPER_MAGIC ||
      minixsb->s_magic == MINIX_SUPER_MAGIC2) {
      ic_length = minixsb->s_nzones * 1024;
      set_capacity(fmiccard_gendisk, ic_length >> 9);
      printk("%dk bytes MINIX-fs.\n", ic_length/1024);
      return;
  }

  /* Try ext2 */
  ic_length = ext2_image_size((unsigned char *) (icbase+1024)) * 1024;
  if (ic_length) {
    set_capacity(fmiccard_gendisk, ic_length >> 9);
    printk("%dk bytes EXT2-fs.\n", ic_length/1024);
    return;
  }

  /* Try vector */
  vectorsb = (struct vector_font_header *) icbase;
  if (memcmp(vectorsb->magic, "ORF1BB", 6) == 0) {
    ic_length = (vectorsb->size[0] * 0x10000) +
                (vectorsb->size[1] * 0x100) +
                vectorsb->size[2];
    set_capacity(fmiccard_gendisk, ic_length >> 9);
    printk("%dk bytes Vector Font.\n", ic_length/1024);
    return;
  }

  /* Try msdos */
  ipl[6] = 0;
  for (ic_start = 0; ic_start < 0x600; ic_start += 0x100) {
    memcpy(ipl, icbase+ic_start, 6);
    if (strstr(ipl, "IPL")) {
	msdossb = (struct fat_boot_sector *) (icbase+ic_start);
	ic_length = *((unsigned short*) &msdossb->sectors) /
                    msdossb->sec_per_clus * 1024;
	set_capacity(fmiccard_gendisk, ic_length >> 9);
	printk("%dk bytes MSDOS-fs.\n", ic_length/1024);
	return;
    }
  }
  printk("unknown format\n");
}

static struct request_queue *fmiccard_queue;

static int __init ic_init(void)
{
    int err;
    struct queue_limits lim;

    if ((inb(0x30) & 0x07) == 0x03) {
	icbase = ioremap(0x00D00000, 1024*1024); /* is it true ??? (^_^; */
	ptbase = ioremap(0x00C00000, 1024*128);
    } else {
	icbase = ioremap(0xC0000000, 1024*1024*16);
	ptbase = ioremap(0x81000000, 1024*128);
    }

    if (blk_mq_alloc_sq_tag_set(&ic_tag_set, &ic_mq_ops, 2,0)) {
	printk(FMICCARD_NAME ": can't allocate tag set.\n");
	return -ENOMEM;
    }

    fmiccard_gendisk = blk_mq_alloc_disk(&ic_tag_set, NULL, NULL);
    if (IS_ERR(fmiccard_gendisk)) {
	printk(FMICCARD_NAME ": can't allocate disk");
	return (-EIO);
    }

    fmiccard_gendisk->major = MAJOR_NR;
    fmiccard_gendisk->first_minor = 0;
    fmiccard_gendisk->minors = 1;
    fmiccard_gendisk->fops = &ic_fops;
    fmiccard_gendisk->events |= DISK_EVENT_MEDIA_CHANGE;
    sprintf(fmiccard_gendisk->disk_name, FMICCARD_NAME);

    fmiccard_queue = fmiccard_gendisk->queue;
    lim = queue_limits_start_update(fmiccard_queue);
    lim.logical_block_size = 512;
    err = queue_limits_commit_update(fmiccard_queue, &lim);
    if (err) {
	return err;
    }

    if (register_blkdev(MAJOR_NR, FMICCARD_NAME)) {
	printk("Unable to get major %d for %s\n",MAJOR_NR, FMICCARD_NAME);
    }
    err = add_disk(fmiccard_gendisk);
    if (err) {
	printk(FMICCARD_NAME ": can't add disk (%d).\n", err);
	put_disk(fmiccard_gendisk);
	return err;
    }

    ic_load();

    return 0;
}

static void __exit ic_exit(void)
{
    unregister_blkdev(MAJOR_NR, FMICCARD_NAME);
    del_gendisk(fmiccard_gendisk);
    put_disk(fmiccard_gendisk);
    iounmap(icbase);
    iounmap(ptbase);

    printk(KERN_INFO "%s: module released.\n", FMICCARD_NAME);
}

module_init(ic_init);
module_exit(ic_exit);

MODULE_DESCRIPTION("IC memory card driver");
MODULE_LICENSE("GPL");
