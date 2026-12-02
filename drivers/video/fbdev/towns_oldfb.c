// SPDX-License-Identifier: GPL-2.0-only
/*
 *  linux/drivers/video/towns_oldfb.c -- TOWNS fb driver for LINUX
 *   Written by S.Nomura, NIFTY:GBB00111
 *   Modified by M.Murakami, NIFTY:MAH02663
 *   Modified by S.Nishi, NIFTY:GEF05777
 */

#include <linux/module.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/sched.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/towns_fb.h>
#include <linux/delay.h>
#include <linux/major.h>
#include <linux/init.h>
#include <linux/mm.h>
#include <linux/spinlock.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <asm/io.h>
#include <asm/pgtable.h>

#define DRIVER_NAME "towns_oldfb"

#define MAXMINOR 6
struct FrameBuffer frameBuf[MAXMINOR+1]={ /* minor:dev */
    { VRAM_BASE   , VRAM_SIZE   , NULL}, /* 0 : fb                       */
    { VRAM_BASE   , VRAM_SIZE   , NULL}, /* 1 : fb1   - 1 page           */
    { VRAM_BASE_L0, VRAM_SIZE_L0, NULL}, /* 2 : fb20  - 2 pages, layer 0 */
    { VRAM_BASE_L1, VRAM_SIZE_L1, NULL}, /* 3 : fb21  - 2 pages, layer 1 */
    { 0xffffffff  , 0, NULL},  /* 4 : fb1h  - 1 page          , HighReso */
    { 0xffffffff  , 0, NULL},  /* 5 : fb20h - 2 pages, layer 0, HighReso */
    { 0xffffffff  , 0, NULL},  /* 6 : fb21h - 2 pages, layer 1, HighReso */
};
static int vc3state=0; /* 0:no board 1:freeze 2:through */
static int policy = 0x00; /* VSYNC policy
                                bit0: 0 = wait, 1 = nowait */
#ifdef FAKE_VRAM
# define FAKE_VRAM_SIZE (1024*1024)
static char fake_vram[FAKE_VRAM_SIZE+4096];
#endif

static DEFINE_SPINLOCK(oldfb_lock);

static void setcrtc(int *, int), setpal(int *, unsigned int);
static void setcrtc2(int *, int), setpal2(int *);

extern void set_crtc(u_int, u_short);
extern u_short get_crtc(u_int);

static int wait_flag = 0;

static ssize_t fb_read(struct file *file , char __user *buf, size_t count, loff_t *ppos)
{
	unsigned long p = file->f_pos;
	struct FrameBuffer *fbp;
	struct inode *inode = file_inode(file);

        if (iminor(inode)>MAXMINOR)
                return -ENODEV;
        fbp= frameBuf + iminor(inode);
	if (count < 0)
		return -EINVAL;
	if (p >= fbp->size)
		return 0;
	if (count > fbp->size - p)
		count = fbp->size - p;
	if (copy_to_user(buf, fbp->map + p, count))
	    return -EFAULT;
	*ppos += count;
	return count;
}

static ssize_t fb_write(struct file * file, const char __user * buf, size_t count,
			 loff_t *ppos)
{
	unsigned long p = file->f_pos;
	struct inode *inode = file_inode(file);
	struct FrameBuffer *fbp;

        if (iminor(inode)>MAXMINOR)
                return -ENODEV;
        fbp= frameBuf + iminor(inode);
	if (count < 0)
		return -EINVAL;
	if (p >= fbp->size)
		return 0;
	if (count > fbp->size - p)
		count = fbp->size - p;
	if (copy_from_user(fbp->map + p, buf, count))
	    return -EFAULT;
	*ppos += count;
	return count;
}

static loff_t fb_lseek(struct file * file, loff_t offset, int orig)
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

static int fb_mmap(struct file *file, struct vm_area_struct *vma)
{
   struct inode *inode = file_inode(file);
   unsigned int minor = iminor(inode);
   pgprot_t prot;
#ifdef CONFIG_WRITE_BACK
   extern int towns_use_wb;
#endif

   prot = vma->vm_page_prot;
#ifdef CONFIG_WRITE_BACK
   if (towns_use_wb)
     prot.pgprot |= _PAGE_WT;
#endif
   if (vma->vm_pgoff)
	return -ENXIO;
    if (remap_pfn_range(vma, vma->vm_start,
			 (frameBuf[minor].base>>PAGE_SHIFT)+vma->vm_pgoff,
			 vma->vm_end - vma->vm_start, prot))
	return -EAGAIN;
    return (0);
}

static void do_fbioc(struct vsync_req *p)
{
  unsigned int cmd;

  cmd = p->cmd;
  switch (cmd & 0xffff){
  case FBIOCSETCRTC:
    setcrtc((int*)(p+1), cmd & FBIOCNOSELCRTC);
    break;
  case FBIOCSETPAL:
    setpal((int*)(p+1), p->minor);
    break;
  case FBIOCSETPAL2:
    setpal2((int*)(p+1));
    break;
  case FBIOCSETCRTC2:
    setcrtc2((int*)(p+1), cmd & FBIOCNOSELCRTC);
    break;
  }
}

static struct vsync_req *vsync_queue = NULL, *vsync_tail = NULL;

static irqreturn_t vsync_intr(int irq, void *dev_id)
{
  struct vsync_req *p;

  outb(0, CLR_VSYNC);
  if ((p = vsync_queue) == NULL)
    return IRQ_NONE;
  do_fbioc(p);
  if ((vsync_queue = p->next) == NULL){
    vsync_tail = NULL;
    free_irq(VSYNC_IRQ, NULL);
  }
  if (waitqueue_active(&p->proc)) {
      wait_flag = 0;
      wake_up(&(p->proc));
  } else {
      kfree(p);
  }

  return IRQ_HANDLED;
}

static int ioctl_set_policy(unsigned long arg)
{
  int ret;

  ret = policy;
  policy = (int)arg;
  return (ret);
}


static int
ioctl_get_info(void __user *arg)
{
    int n, offset, size, pageSize, pageOffset, offset2;
    int __user *p = (int __user *) arg;

    if (!access_ok( arg, sizeof (long)*6))
      return -EFAULT;
    size = 512; /* VRAM size */
    pageSize = 256; /* page size */
    offset = -0x100000; /* 1page-VRAM to 2page-VRAM offset */
    offset2 = offset; /* 1page-VRAM to compat-VRAM base offset */
    pageOffset = 0x40000; /* page to page offset */
    n = 0;
    if ((inb(CRTC2_ID) & 0x80) == 0){
      n |= FBIOC_INFO_HIRESO;
      size = 1024;
      pageSize = 512;
      pageOffset = 0x800000;
      offset = -0x1000000;
      offset2 = -0x3000000;
    }
    put_user(n, p);
    put_user(size, p + 1);
    put_user(pageSize, p + 2);
    put_user(offset, p + 3);
    put_user(offset2, p + 4);
    put_user(pageOffset, p + 5);
    return 0;
}

static int
ioctl_get_pal(void __user *arg)
{
    int n, type, offset, data;
    unsigned char __user *pal;
    unsigned char rgb;
    u_short pri, org_pri;
    int priplt[]={0x00,0x20,0x10}; /* priority register palette value */
    unsigned long l;

    if (!access_ok( arg, sizeof (long) * 4))
      return -EFAULT;
    get_user(type, (int __user *) arg);
    get_user(offset, (int __user *)(arg + 1));
    get_user(n, (int __user *) (arg + 2));
    get_user(l, (int __user *) (arg + 3));
    pal = (unsigned char __user *) l;
    if (!access_ok( (void __user *)pal, n*3))
      return -EFAULT;

    switch (type){
    case FBIOC_PAL_NORMAL:
      while (--n >= 0){
	outb(offset++, CLUT_CODE);
	rgb = inb(CLUT_BLUE);
	put_user(rgb, pal++);
	rgb = inb(CLUT_RED);
	put_user(rgb, pal++);
	rgb = inb(CLUT_GREEN);
	put_user(rgb, pal++);
      }
      break;
    case FBIOC_PAL_H16_0:
    case FBIOC_PAL_H16_1:
    case FBIOC_PAL_H256:
      if ((inb(CRTC2_ID) & 0x80) != 0)
	return (-EINVAL);
      outw(0x130, CRTC2_ADDR);	/* select palette */
      outw(type - 1, CRTC2_DATA);
      while (--n >= 0){
	outw(0x130, CRTC2_ADDR);
	while (inw(CRTC2_DATA) & 0x200);
	outw(0x132, CRTC2_ADDR);
	outb(offset++, CRTC2_DATA);
	outw(0x130, CRTC2_ADDR);
	while (inw(CRTC2_DATA) & 0x200);
	outw(0x133, CRTC2_ADDR);
	data = inw(CRTC2_DATA);	/* MSB Red, LSB Blue */
	put_user((short) data, (short __user *) pal);
	pal += 2;
	outw(0x130, CRTC2_ADDR);
	while (inw(CRTC2_DATA) & 0x200);
	outw(0x133, CRTC2_ADDR);
	rgb = inw(CRTC2_DATA+2); /* LSB Green */
	put_user(rgb, pal++);
      }
      break;
    case FBIOC_PAL_N16_0:
    case FBIOC_PAL_N16_1:
    case FBIOC_PAL_N256:
      /* select palette */
      org_pri = get_crtc(33);
      pri = (org_pri & 0x0f) | priplt[type-FBIOC_PAL_N16_0];
      set_crtc(33, pri);

      while (--n >= 0){
	outb(offset++, CLUT_CODE);
	rgb = inb(CLUT_BLUE);
	put_user(rgb, pal++);
	rgb = inb(CLUT_RED);
	put_user(rgb, pal++);
	rgb = inb(CLUT_GREEN);
	put_user(rgb, pal++);
      }
      set_crtc(33, org_pri); /* reset priority register */
      break;
    default:
      return (-EINVAL);
    }
    return (0);
}

static int
ioctl_get_stat(void __user *arg)
{
    int data;

    if (!access_ok( arg, sizeof (short)))
      return -EFAULT;
    outb(0x1e, CRTC_ADDR);
    data = inw(CRTC_DATA);
    put_user((unsigned short) data, (unsigned short __user *)arg);
    return 0;
}

static int ioctl_get_crtc(int __user *req)
{
  int n;
  u_int reg;
  u_short data, s;
  u_short __user *p;
  int i;

  if (!access_ok( (void __user *)req, sizeof(u_long)))
      return -EFAULT;
  get_user(i, req++);
  n = (i - sizeof (int)) >> 2;
  p = (u_short __user *)req;
  while (--n >= 0){
    if (!access_ok( (void __user *) p, sizeof(u_short)))
	return -EFAULT;
    get_user(s, p++);
    if ((reg = s) >= 35)
      return (-EINVAL);
    data = get_crtc(reg);
    if (!access_ok( (void __user *) p, sizeof(u_short)))
	return -EFAULT;
    put_user(data, p++);
  }
  return 0;
}

static int ioctl_get_info2(int minor, void __user *addr)
{
#ifdef FAKE_VRAM
  u_int  p;
#endif

  if (!access_ok( addr, sizeof(u_long)*4))
      return -EFAULT;
  put_user(frameBuf[minor].base, (unsigned int __user *)addr);
  put_user(frameBuf[minor].size, (unsigned int __user *)(addr+1));
#ifdef FAKE_VRAM
  p = ((u_int)fake_vram + 0xfff) & ~0xfff;
  put_user(p, (u_int __user *) (addr+2));
  put_user(FAKE_VRAM_SIZE, (u_int __user *) (addr+3));
#else
  put_user(0, (u_int __user *) (addr+2));
  put_user(0, (u_int __user *) (addr+3));
#endif
  return 0;
}

static int
ioctl_set_vc3reg(void __user *req)
{
    int n;
    unsigned long data;
    unsigned long l;

    if (vc3state == 0) return -EINVAL;

    if (!access_ok( req, sizeof(unsigned long)))
	return -EFAULT;
    get_user(n, (int __user *) req++);

    if (!access_ok( req, sizeof(unsigned long)*2*n))
	return -EFAULT;
    while (n-- > 0) {
	get_user(l, (unsigned long __user *) req++);
	outw(l, VC3_ADDR);
	get_user(data, (unsigned long __user *) req++);
	outw(data & 0xffff, VC3_DATA);
	outw(data >> 16   , VC3_DATA+2);
    }
    return 0;
}

static int
ioctl_get_vc3reg(void __user *req)
{
    int n;
    unsigned long l;

    if (vc3state == 0) return -EINVAL;

    if (!access_ok( req, sizeof(unsigned long)))
	return -EFAULT;
    get_user(n, (int __user *) req++);
    while (n-- > 0) {
	if (!access_ok( req, sizeof(unsigned long)))
	    return -EFAULT;
	get_user(l, (unsigned long __user *) req++);
	outw(l, VC3_ADDR);

	if (!access_ok( req, sizeof(unsigned long)))
	    return -EFAULT;
	put_user(inw(VC3_DATA)|((unsigned long)inw(VC3_DATA+2)<<16),
		 (unsigned long __user *) req++);
    }
    return 0;
}

static void
freeze_vc3(void)
{
    long delay=5000L;

    outw(0x2010, VC3_ADDR);
    outb(4, VC3_DATA+3);
    while (delay--) {
	if ( (inb(VC3_DATA+2) & 0x01) == 0 ) break;
	udelay(100);	/* 100us delay */
    }
    outb(0, VC3_DATA+3);

    outw(0x2000, VC3_ADDR);
    outb(1, VC3_DATA);

    vc3state = 1;
}

static void
through_vc3(int mode)
{
    outw(0x2010, VC3_ADDR);
    if ( (inb(VC3_DATA+2) & 1) == 1 ) {
        freeze_vc3();
    }

    outw(0, VC3_ADDR);
    outb(2, VC3_DATA);

    outw(0x2000, VC3_ADDR);
    outw(0x1100, VC3_DATA); /* 0x1000:layer0 0x1100:layer1 */

    outw(0x2010, VC3_ADDR);
    outb(inb(VC3_DATA) & 0x7f, VC3_DATA);
    outb(0, VC3_DATA);
    outb(0x80, VC3_DATA);
    if ( mode != -1 ) {
	outb((mode<<2)&0x0c, VC3_DATA+2); /* 0:odd 4:odd/even 8:even 0ch:flame */
    }
    outb(0x00, VC3_DATA+3);

    outw(0x2011, VC3_ADDR);
    outb(9, VC3_DATA+3);
#if 0
    if ( ysize != -1 ) {
	outb(ysize & 0xff, VC3_DATA);
    }
    if ( xsize != -1 ) {
	outb(xsize & 0xff, VC3_DATA+1);
    }
#endif
    outw(0x2020, VC3_ADDR);
    outw(0x0fb4, VC3_DATA);
	
    outw(0x2022, VC3_ADDR);
    outw(0x0137, VC3_DATA);
	
    outw(0x2023, VC3_ADDR);
    outw(0x07ff, VC3_DATA);

    outw(0x2024, VC3_ADDR);
    outw(0x0fef, VC3_DATA);
    
    outw(0x2026, VC3_ADDR);
    outw(0x07ff, VC3_DATA);

    outw(0x2027, VC3_ADDR);
    outw(0x0014, VC3_DATA);

    outw(0x2028, VC3_ADDR);
    outw(0x026b, VC3_DATA);			/*  end(1) 0x26b */

    outw(0x2029, VC3_ADDR);
    outw(0x0008, VC3_DATA);

    outw(0x202a, VC3_ADDR);
    outw(0x00e8, VC3_DATA);			/*  start(1) 0xe8 */

    outw(0x202b, VC3_ADDR);
    outw(0x0000, VC3_DATA);			/*  X pos  */

    outw(0x202c, VC3_ADDR);
    outw(0x0000, VC3_DATA);			/*  Y pos  */

    outw(0x202d, VC3_ADDR);
    outw(   600, VC3_DATA);	/* next line address offset */

    outw(0x2010, VC3_ADDR);
    outb(inb(VC3_DATA+2) | 1, VC3_DATA+2);

    vc3state = 2;
}

static int
ioctl_set_vc3(void __user * arg)
{
    int mode=-1;
    struct sgvc3 buf;
    unsigned long flags = 0;

    if (vc3state == 0) return -EINVAL;

    if (!access_ok( arg, sizeof(struct sgvc3)))
	return -EFAULT;
    if (copy_from_user((void *)&buf, arg, sizeof(struct sgvc3)))
	return -EFAULT;

    if (buf.mask & VC3M_XPOS) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x120, CRTC2_ADDR);
	outw(buf.xpos, CRTC2_DATA);
	outw(0x121, CRTC2_ADDR);
	outw(buf.xpos+600, CRTC2_DATA);
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_YPOS) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x122, CRTC2_ADDR);
	outw(buf.ypos, CRTC2_DATA);
	outw(0x123, CRTC2_ADDR);
	outw(buf.ypos+436, CRTC2_DATA);
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_XSIZE) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x2011, VC3_ADDR);
	outb(buf.xsize & 0xff, VC3_DATA+1);
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_YSIZE) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x2011, VC3_ADDR);
	outb(buf.ysize & 0xff, VC3_DATA);
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_MODE ) mode = buf.mode;
    if (buf.mask & VC3M_STATE) {
	switch ( buf.state ) {
	case 1: freeze_vc3(); break;
	case 2: through_vc3(mode); break;
	}
    }
    return 0;
}

static int
ioctl_get_vc3(void __user *arg)
{
    struct sgvc3 buf;
    unsigned long flags = 0;

    if (vc3state == 0) return -EINVAL;

    if (!access_ok( arg, sizeof(struct sgvc3)))
	return -EFAULT;
    if (copy_from_user((void *)&buf, arg, sizeof(struct sgvc3)))
	return -EFAULT;

    if (buf.mask & VC3M_MODE) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x2010, VC3_ADDR);
	buf.mode = (inb(VC3_DATA+2)>>2) & 0x03;
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_STATE) {
	buf.state = vc3state;
    }
    if (buf.mask & VC3M_XPOS) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x120, CRTC2_ADDR);
	buf.xpos = inw(CRTC2_DATA);
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_YPOS) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x122, CRTC2_ADDR);
	buf.ypos = inw(CRTC2_DATA);
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_XSIZE) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x2011, 0x47a);
	buf.xsize = inb(0x47d) & 0xff;
	if (buf.xsize==0) buf.xsize = 0x100;
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (buf.mask & VC3M_XSIZE) {
	spin_lock_irqsave(&oldfb_lock, flags);
	outw(0x2011, 0x47a);
	buf.ysize = inb(0x47c) & 0xff;
	if (buf.ysize==0) buf.ysize = 0x100;
	spin_unlock_irqrestore(&oldfb_lock, flags);
    }
    if (!access_ok( arg, sizeof(struct sgvc3)))
	return -EFAULT;
    if (copy_to_user(arg, &buf, sizeof(struct sgvc3)))
	return -EFAULT;

    return 0;
}

static long fb_ioctl(struct file * file, 
		    unsigned int cmd, unsigned long arg)
{
  int n;
  int minor = iminor(file_inode(file));
  struct vsync_req *p;
  unsigned long flags;

  switch (cmd & 0xffff){
  case FBIOCSPOLICY:   return ioctl_set_policy(arg);
  case FBIOCGETINFO:   return ioctl_get_info((void __user *)arg);
  case FBIOCGETPAL:    return ioctl_get_pal((void __user *)arg);
  case FBIOCGETSTAT:   return ioctl_get_stat((void __user *)arg);
  case FBIOCGETCRTC:   return ioctl_get_crtc((int __user *)arg);
  case FBIOCGETINFO2:  return ioctl_get_info2(minor, (void __user *)arg);
  case FBIOCSETVC3REG: return ioctl_set_vc3reg((void __user *)arg);
  case FBIOCGETVC3REG: return ioctl_get_vc3reg((void __user *)arg);
  case FBIOCSETVC3:    return ioctl_set_vc3((void __user *) arg);
  case FBIOCGETVC3:    return ioctl_get_vc3((void __user *)arg);
  }
  get_user(n, (int __user *)arg); /* request packet size in byte */
  if (n < 0  || 2048 <= n)
    return -EINVAL;
  if ((cmd & FBIOCNOWAIT) || (policy & 0x01)){
    p = (struct vsync_req *)kzalloc(2048+sizeof(struct vsync_req), GFP_KERNEL);
    p->next = NULL;
    init_waitqueue_head(&p->proc);
    p->cmd = cmd;
    p->minor = minor;
    if (copy_from_user((void *)(p + 1), (char __user *)arg, n))
	return -EFAULT;
    spin_lock_irqsave(&oldfb_lock, flags);
    do_fbioc(p);
    spin_unlock_irqrestore(&oldfb_lock, flags);
    kfree(p);

    return (0);
  }
  p = (struct vsync_req *)kzalloc(sizeof (struct vsync_req) + n,GFP_KERNEL);
  p->next = NULL;
  init_waitqueue_head(&p->proc);
  p->cmd = cmd;
  p->minor = minor;
  if (copy_from_user((void *)(p + 1), (char __user *)arg, n))
      return -EFAULT;
  if (vsync_queue == NULL){
    if (request_irq(VSYNC_IRQ, vsync_intr, 0x0, "vsync", NULL) != 0){
      kfree(p);
      return -EBUSY;
    }
  }
  spin_lock_irqsave(&oldfb_lock, flags);
  if (vsync_tail == NULL)
    vsync_queue = vsync_tail = p;
  else
    vsync_tail = vsync_tail->next = p;
  if (!(cmd & FBIOCNONBLOCK)){
      wait_flag = 1;
      wait_event_timeout(p->proc, !wait_flag, MAX_SCHEDULE_TIMEOUT);
      kfree(p);
  }
  spin_unlock_irqrestore(&oldfb_lock, flags);

  return (0);
}

/*=======================================
 * select CRTC mode
 *---------------------------------------
 * in  n - 1:normal CRTC
 *         2:high-reso CRTC
 *=======================================
 */
static void select_crtc_mode(int n)
{
    if ( (inb(CRTC2_ID) & 0x80) != 0 ) return;

    if ( n == 1 ) {		/* select normal CRTC */
	outw(4, CRTC2_ADDR);
	if ( inb(CRTC2_DATA) & 1 ) {
	    outw(4, CRTC2_ADDR); /* stop high-reso CRTC */
	    outb(2, CRTC2_DATA);
	    while ( inb(CRTC2_DATA) & 2 );
	    outw(0, CRTC2_ADDR);
	    outb(0, CRTC2_DATA);

	    set_crtc(0x1c, 0x8000);
	}

    } else {			/* select high-reso CRTC */
	outw(4, CRTC2_ADDR);
	if ( inb(CRTC2_DATA) & 2 ) {
	    set_crtc(0x1c, 0); /* stop normal CRTC */
	    while ( inw(CRTC_DATA) & 0x8000 )
	      ;
	}
    }
}


/*=======================================
 * get present CRTC mode
 *---------------------------------------
 * out <ret> - 1:normal CRTC
 *             2:high-reso CRTC
 *=======================================
 */
static int get_crtc_mode(void)
{
    if ( (inb(CRTC2_ID) & 0x80) != 0 ) {
	return 1;
    }
    outw(4, CRTC2_ADDR);
    if ( inb(CRTC2_DATA) & 1 ) return 2;
    return 1;
}


/*=====================================
 * set high-resolution CRTC registers
 *=====================================
 */
static void setcrtc2(int *req, int flag)
{
    int n;
    unsigned short *p, reg;
    unsigned long data;

    if (!flag)
      select_crtc_mode(2);

    n = (*req++ - sizeof (int)) >> 2;
    p = (unsigned short *)req;
    while ( --n >= 0 ){
	reg = *p++;
	outw(reg , CRTC2_ADDR);
	switch( reg ) {
	  case 0:
	  case 2:
	  case 4:
	    outb(*p++, CRTC2_DATA);
	    break;
	  case 0x11b:
	  case 0x11c:
	  case 0x12b:
	  case 0x12c:
            if (n > 0  &&  p[1] == reg){ /* 32bit data */
              data = (p[2] << 16)|p[0]; 
	      p += 3;
              n--;
            } else
	      data = *p++;
            outl(data, CRTC2_DATA);
	    break;
	  default:
	    outw(*p++, CRTC2_DATA);
	    break;
	}
    }
}


static void setcrtc(int *req, int flag)
{
  int n;
  unsigned short *p, reg;

  if (!flag)
    select_crtc_mode(1);

  n = (*req++ - sizeof (int)) >> 2;
  p = (unsigned short *)req;
  while (--n >= 0){
    reg = *p++;
    set_crtc(reg, *p++);
  }
}

static void setpal(int *req, unsigned int minor)
{
    int n;
    int b, r, g;
    unsigned char *p;
    u_short pri, org_pri;
    int priplt[]={0x00,0x20,0x10}; /* priority register palette value */
    int selpal[]={2,3,4,5,2,0,1};  /* 0:H16_0 1:H16_1 2:H256 */
                                   /* 3:N16_0 4:N16_1 5:N256 */

    n = (*req++ - sizeof (int)) >> 2;
    p = (unsigned char *)req;
    if (selpal[minor] >= 3) {
        /* select palette */
        org_pri = get_crtc(33);
        pri = (org_pri & 0x0f) | priplt[selpal[minor]-3];
	set_crtc(33, pri);

	while (--n >= 0){
	    outb(*p++, CLUT_CODE);
	    outb(*p++, CLUT_BLUE);
	    outb(*p++, CLUT_RED);
	    outb(*p++, CLUT_GREEN);
	}
	set_crtc(33, org_pri);

    } else if (minor==0 && get_crtc_mode()==1) {
	while (--n >= 0){
	    outb(*p++, CLUT_CODE);
	    outb(*p++, CLUT_BLUE);
	    outb(*p++, CLUT_RED);
	    outb(*p++, CLUT_GREEN);
	}

    } else {
	outw(0x130, CRTC2_ADDR);	/* select palette */
	outw(selpal[minor], CRTC2_DATA);
	while (--n >= 0){
	    outw(0x130, CRTC2_ADDR);
	    while ( inw(CRTC2_DATA) & 0x200 );

	    outw(0x132, CRTC2_ADDR);
	    outb(*p++, CRTC2_DATA);
	    b = *p++;
	    r = *p++;
	    g = *p++;

	    outw(0x130, CRTC2_ADDR);
	    while ( inw(CRTC2_DATA) & 0x200 );

	    outw(0x133, CRTC2_ADDR);
	    outw((r<<8)|b, CRTC2_DATA);	/* high Red, low Blue */

	    outw(0x130, CRTC2_ADDR);
	    while ( inw(CRTC2_DATA) & 0x200 );

	    outw(0x133, CRTC2_ADDR);
	    outw(g, CRTC2_DATA+2);	/* low Green */
	}
    }
}

static void setpal2(int *req)
{
  int n, type;
  int b, r, g;
  unsigned char *p;
  u_short pri, org_pri;
  int priplt[]={0x00,0x20,0x10}; /* priority register palette value */

  n = (*req++ - sizeof (int)*2) >> 2;
  type = *req++;
  p = (unsigned char *)req;
  switch (type){
  case FBIOC_PAL_NORMAL:
    while (--n >= 0){
      outb(*p++, CLUT_CODE);
      outb(*p++, CLUT_BLUE);
      outb(*p++, CLUT_RED);
      outb(*p++, CLUT_GREEN);
    }
    break;
  case FBIOC_PAL_H16_0:
  case FBIOC_PAL_H16_1:
  case FBIOC_PAL_H256:
    outw(0x130, CRTC2_ADDR);	/* select palette */
    outw(type - 1, CRTC2_DATA);
    while (--n >= 0){
      outw(0x130, CRTC2_ADDR);
      while (inw(CRTC2_DATA) & 0x200);
      outw(0x132, CRTC2_ADDR);
      outb(*p++, CRTC2_DATA);
      b = *p++;
      r = *p++;
      g = *p++;
      outw(0x130, CRTC2_ADDR);
      while (inw(CRTC2_DATA) & 0x200);
      outw(0x133, CRTC2_ADDR);
      outw((r<<8)|b, CRTC2_DATA); /* MSB Red, LSB Blue */
      outw(0x130, CRTC2_ADDR);
      while (inw(CRTC2_DATA) & 0x200);
      outw(0x133, CRTC2_ADDR);
      outw(g, CRTC2_DATA+2);	/* LSB Green */
    }
    break;
  case FBIOC_PAL_N16_0:
  case FBIOC_PAL_N16_1:
  case FBIOC_PAL_N256:
    /* select palette */
    org_pri = get_crtc(33);
    pri = (org_pri & 0x0f) | priplt[type-FBIOC_PAL_N16_0];
    set_crtc(33, pri);

    while (--n >= 0){
      outb(*p++, CLUT_CODE);
      outb(*p++, CLUT_BLUE);
      outb(*p++, CLUT_RED);
      outb(*p++, CLUT_GREEN);
    }
    set_crtc(33, org_pri);/* reset priority register */
    break;
  }
}

static int fb_open(struct inode * inode, struct file * file)
{
	unsigned int minor = iminor(inode);

        if (minor<0 || minor>MAXMINOR || frameBuf[minor].map==NULL)
                return -ENODEV;

	return 0;
}

static int fb_release(struct inode * inode, struct file * file)
{
	return 0;
}

static struct file_operations fb_fops = {
	.llseek		= fb_lseek,
	.read		= fb_read,
	.write		= fb_write,
	.unlocked_ioctl	= fb_ioctl,
	.mmap		= fb_mmap,
	.open		= fb_open,
	.release	= fb_release,
};

static int __init towns_oldfb_init(void)
{
  int i;

  townsfbres_regist("oldfb");

  if ((inb(0x30) & 0xf8) == 0x00){ /* TOWNS */
    if ( (inb(CRTC2_ID) & 0x80) == 0 ) {
      frameBuf[0].base =
      frameBuf[4].base = VRAM_BASE_HRESO;
      frameBuf[5].base = VRAM_BASE_HRESO_L0;
      frameBuf[6].base = VRAM_BASE_HRESO_L1;
      frameBuf[0].size =
      frameBuf[4].size = VRAM_SIZE_HRESO;
      frameBuf[5].size = VRAM_SIZE_HRESO_L0;
      frameBuf[6].size = VRAM_SIZE_HRESO_L1;
    } else {
      if ((inb(0x30) & 0x07) == 0x03) { /* TOWNS2(386SX) */
	frameBuf[0].base =
	frameBuf[1].base = VRAM_BASE2;
	frameBuf[2].base = VRAM_BASE2_L0;
	frameBuf[3].base = VRAM_BASE2_L1;
      }
    }
    for(i=0;i<=MAXMINOR;i++) {
            if(frameBuf[i].size!=0) {
		frameBuf[i].map=ioremap(frameBuf[i].base,frameBuf[i].size);
            }
    }
    if (register_chrdev(TOWNS_FB_MAJOR, DRIVER_NAME, &fb_fops)){
        printk("towns oldfb:Can't use MAJOR%d\n", TOWNS_FB_MAJOR);
    }
  }
  if ((inb(0x479)&0x40)==0) {
      outw(0x2000, VC3_ADDR);
      if ((inb(VC3_DATA)&1)==1) {
	  vc3state = 1;
      }
  }

  return 0;
}

module_init(towns_oldfb_init);
MODULE_LICENSE("GPL");

#ifdef MODULE

void cleanup_module(void)
{
        int i;

        unregister_chrdev(TOWNS_FB_MAJOR, DRIVER_NAME);
        for(i=0;i<=MAXMINOR;i++) {
                if(frameBuf[i].map!=NULL) {
		    iounmap(frameBuf[i].map);
                }
        }
	townsfbres_unregist("oldfb");
}
#endif
