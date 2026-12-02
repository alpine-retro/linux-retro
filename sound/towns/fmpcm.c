// SPDX-License-Identifier: GPL-2.0-only
/*
 *        Towns FM/PCM driver
 *        written by Akira Higuchi
 *        (a-higuti@math.hokudai.ac.jp)
 *        Wed Mar 27 08:31:19 JST 1996 
 *
 */


#include <linux/sched.h>
#include <linux/errno.h>
#include <linux/fcntl.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>

#include <asm/io.h>

#include <linux/townsfm.h>
#include <linux/pcm.h>
#include "driver.h"
#include "seq.h"
#include "fmpcm.h"

static inline void towns_slow_down_io(void){
    native_io_delay();
}

static inline void towns_full_slow_down_io(void){
    native_io_delay();
    native_io_delay();
    native_io_delay();
    native_io_delay();
}

#define PORT_FM_STAT   0x04d8
#define PORT_FM_ADDR_0 0x04d8
#define PORT_FM_DATA_0 0x04da
#define PORT_FM_ADDR_1 0x04dc
#define PORT_FM_DATA_1 0x04de
#define PORT_PCM       0x04f0   /* +0  ... +8 */
#define PORT_INTFACT   0x04e9

#undef  DEBUG
#ifdef  DEBUG
#define DBG(x) (x)
#else
#define DBG(x)
#endif

static int multiopens = 0;
static unsigned char pcmreg[9];
static unsigned char pcm_playing = 0;

static unsigned int timer_A_running = 0;
static unsigned int fm_intr_count = 0;
static unsigned int icount_waitfor = 0;
static unsigned int kmalloc_count = 0;
static unsigned int mcount_waitfor = 0;
static DECLARE_WAIT_QUEUE_HEAD(fm_wqueue_sleep);
static DECLARE_WAIT_QUEUE_HEAD(fm_wqueue_sleepmc);
static DECLARE_WAIT_QUEUE_HEAD(fm_wqueue_sync);

static DEFINE_SPINLOCK(fmpcm_lock);

static struct fm_io {
    struct fm_io *next;
    unsigned int wait;
    unsigned int num;
} *fm_io_current = NULL, *fm_io_tail = NULL;

extern char *fm_wave_ram_base;

/*##################################################################*/
static int fmreg_wait(void)
{
    int i = 10000;
    while(1){
        if (!(inb(PORT_FM_STAT) & 0x80)) return 0;
        if (!(i--)){
            printk("FM: fmreg_wait failed\n");
            return -EIO;
        }
    }
    return 0;
}

/*##################################################################*/
static int set_fmreg(unsigned char num,
                     unsigned char addr, unsigned char data)
{
    int ret;
    if (num){
        if ((ret = fmreg_wait())) return ret;
        outb(addr, PORT_FM_ADDR_1);
        if ((ret = fmreg_wait())) return ret;
        outb(data, PORT_FM_DATA_1);
    }
    else {
        if ((ret = fmreg_wait())) return ret;
        outb(addr, PORT_FM_ADDR_0);
        if ((ret = fmreg_wait())) return ret;
        outb(data, PORT_FM_DATA_0);
    }
    /* DBG(printk("FM: set_fmreg 0x%x 0x%x 0x%x\n", num, addr, data)); */
    return 0;
}

/*##################################################################*/
static void set_timer_A(int data)
{
    set_fmreg(0, 0x24, (data >> 2) & 0xff);
    set_fmreg(0, 0x25, data & 0x03);
}

/*##################################################################*/
static void start_timer_A(void)
{
    timer_A_running = 1;
    set_fmreg(0, 0x27, 0x15);
}

/*##################################################################*/
static void stop_timer_A(void)
{
    timer_A_running = 0;
    set_fmreg(0, 0x27, 0x10);
}

/*##################################################################*/
static void restart_timer_A(void)
{
    if (timer_A_running)
        set_fmreg(0, 0x27, 0x15);
    else
        set_fmreg(0, 0x27, 0x10);
}

/*##################################################################*/
static void init_fm_channel(int channel)
{
    int i, num = 0;
    unsigned char fminitval[34] = {
      /* +00   +04   +08   +0c   +10   +14   +18   +1c */
        0x01, 0x01, 0x31, 0x71, 0x20, 0x7f, 0x7f, 0x7f,    /* 30 */
        0x1f, 0x1f, 0x1f, 0x1f, 0x80, 0x00, 0x00, 0x00,    /* 50 */
        0x00, 0x00, 0x00, 0x00, 0x0f, 0x0f, 0x0f, 0x0f,    /* 70 */
        0x00, 0x00, 0x00, 0x00, 0x81, 0x24, 0x00, 0x00,    /* 90 */
        0x3d, 0xc0,                                        /* b0 */
    };
    if (channel >= 3){
        channel -= 3;
        num = 1;
    }
    for (i=0; i<34; i++){
        set_fmreg(num, 0x30 + i*4 + channel, fminitval[i]);
    }
    DBG(printk("FM: init_fm_channel %d %d\n", num, channel));
}


/*##################################################################*/
static void init_fm_all(void)
{
    int i;
    for (i=0; i<6; i++){
        set_fmreg(0, 0x28, (i>=3) ? i+1 : i);
        init_fm_channel(i);
    }
    DBG(printk("FM: init_fm_all\n"));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void set_pcmreg(unsigned char addr, unsigned char data)
{
    pcmreg[addr] = data;
    outb(data, PORT_PCM + addr);
    towns_full_slow_down_io();
    /* DBG(printk("FM: set_pcmreg 0x%x 0x%x\n", addr, data)); */
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void set_pcm_bank(unsigned char num)
{
    num &= 0x0f;
    set_pcmreg(7, num | pcm_playing);
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_start(void)
{
    pcm_playing = 0x80;
    set_pcmreg(7, pcm_playing);
    DBG(printk("FM: pcm_start\n"));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_stop(void)
{
    pcm_playing = 0x00;
    set_pcmreg(7, pcm_playing);
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_channel_on(int channel)
{
    set_pcmreg(8, pcmreg[8] & ~(1 << channel));
    DBG(printk("FM: pcm_channel_on %d\n", channel));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_channel_off(int channel)
{
    set_pcmreg(8, pcmreg[8] | (1 << channel));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_set_st(int channel, int st)
{
    set_pcmreg(7, pcm_playing | 0x40 | channel);
    set_pcmreg(6, st);
    DBG(printk("FM: pcm_set_st %d %x\n", channel, st));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_set_fd(int channel, int fdh, int fdl)
{
    set_pcmreg(7, pcm_playing | 0x40 | channel);
    set_pcmreg(2, fdl);
    set_pcmreg(3, fdh);
    DBG(printk("FM: pcm_set_fd %d %x %x\n", channel, fdh, fdl));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_set_ls(int channel, int lsh, int lsl)
{
    set_pcmreg(7, pcm_playing | 0x40 | channel);
    set_pcmreg(4, lsl);
    set_pcmreg(5, lsh);
    DBG(printk("FM: pcm_set_ls %d %x %x\n", channel, lsh, lsl));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_set_env(int channel, int env)
{
    set_pcmreg(7, pcm_playing | 0x40 | channel);
    set_pcmreg(0, env);
    DBG(printk("FM: pcm_set_env %d %x\n", channel, env));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void pcm_set_pan(int channel, int pan)
{
    set_pcmreg(7, pcm_playing | 0x40 | channel);
    set_pcmreg(1, pan);
    DBG(printk("FM: pcm_set_pan %d %x\n", channel, pan));
}

/*$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$$*/
static void init_pcm_all(void)
{
    int i;
    pcm_stop();
    pcmreg[8] = 0xff;
    for (i=0; i<8; i++){
        pcm_channel_off(i);
        pcm_set_st(i, 0);
        pcm_set_fd(i, 0, 0);
        pcm_set_ls(i, 0, 0);
        pcm_set_env(i, 0);
        pcm_set_pan(i, 0);
    }
}

/*------------------------------------------------------------------*/
static void do_fm_io(unsigned int *m, unsigned int num)
{
    unsigned int i;
    /* DBG(printk("do_fm_io num = %d\n", num)); */
    for (i=0; i<num; i++){
        unsigned char arg3 = (m[i] >> 16) & 0xff;
        unsigned char arg2 = (m[i] >> 8) & 0xff;
        unsigned char arg1 = m[i] & 0xff;
        int ret = 0;
        /* DBG(printk("do_fm_io %08x\n", m[i])); */
        switch (m[i] >> 24){
          case FMSETTIMER:
            if ((m[i] & 0xffff) > 1023) ret = -EINVAL;
            else set_timer_A(m[i] & 0xffff);
            break;
          case FMSETFMREG:
            if ((arg2 >= 0x24) && (arg2 <= 0x27)) ret = -EINVAL;
            else set_fmreg(arg3, arg2, arg1);
            break;
          case FMSETPCMREG:
            if (arg2 > 8) ret = -EINVAL;
            else set_pcmreg(arg2, arg1);
            break;
          case FMPCMSTART:
            pcm_start();
            break;
          case FMPCMSTOP:
            pcm_stop();
            break;
          case FMPCMCHON:
            if (arg3 > 7) ret = -EINVAL;
            else pcm_channel_on(arg3);
            break;
          case FMPCMCHOFF:
            if (arg3 > 7) ret = -EINVAL;
            else pcm_channel_off(arg3);
            break;
          case FMPCMSETST:
            if (arg3 > 7) ret = -EINVAL;
            else pcm_set_st(arg3, arg1);
            break;
          case FMPCMSETFD:
            if (arg3 > 7) ret = -EINVAL;
            else pcm_set_fd(arg3, arg2, arg1);
            break;
          case FMPCMSETLS:
            if (arg3 > 7) ret = -EINVAL;
            else pcm_set_ls(arg3, arg2, arg1);
            break;
          case FMPCMSETENV:
            if (arg3 > 7) ret = -EINVAL;
            else pcm_set_env(arg3, arg1);
            break;
          case FMPCMSETPAN:
            if (arg3 > 7) ret = -EINVAL;
            else pcm_set_pan(arg3, arg1);
            break;
          default:
            ret = -EINVAL;
        }
        if (ret) {
	    printk("FM: do_fm_io %x failed\n", m[i]);
        } else {
	    /* DBG(printk("FM: do_fm_io %x OK\n", m[i])); */
	}
    }
}

/*------------------------------------------------------------------*/
void fmpcm_int_handler(void)
{
    struct fm_io *m;
    if ((inb(PORT_FM_STAT) & 0x01) != 0x01){
        /*printk("Oops! PORT_FM_STAT: 0x%x\n", inb(0x04d8));*/
        return;
    }
    fm_intr_count++;
    restart_timer_A();
    if ((fm_io_current) && (fm_intr_count >= fm_io_current->wait)){
        do_fm_io((unsigned int *)
                 (((char *)fm_io_current) + sizeof(struct fm_io)),
                 fm_io_current->num);
        fm_intr_count -= fm_io_current->wait;
        m = fm_io_current;
        fm_io_current = fm_io_current->next;
        kfree(m);
        kmalloc_count--;
#if 0
        if ((fm_wqueue_sync) && (!kmalloc_count))
#else
        if (!kmalloc_count)
#endif
	{
            wake_up(&fm_wqueue_sync);
            DBG(printk("FM: wake_up (sync)\n"));
	}
        /* DBG(printk("FM: kfree() %p\n", m)); */
    }
#if 0
    if ((fm_wqueue_sleepmc) && (kmalloc_count <= mcount_waitfor))
#else
    if (kmalloc_count <= mcount_waitfor)
#endif
       {
        wake_up(&fm_wqueue_sleepmc);
        DBG(printk("FM: wake_up (sleepmc)\n"));
        mcount_waitfor = 0;
    }
#if 0
    if ((fm_wqueue_sleep)&& (fm_intr_count >= icount_waitfor))
#else
    if (fm_intr_count >= icount_waitfor)
#endif
       {
        wake_up(&fm_wqueue_sleep);
        DBG(printk("FM: wake_up (sleep)\n"));
        fm_intr_count -= icount_waitfor;
        icount_waitfor = 0;
    }
}

/*------------------------------------------------------------------*/
static int get_intr_count(unsigned int __user *p)
{
    if (!access_ok(p, sizeof(unsigned int)))
	return -EFAULT;
    put_user(fm_intr_count,(int __user *)p);
    return 0;
}

/*------------------------------------------------------------------*/
static int add_queue(unsigned int __user *p)
{
    struct fm_io *m;
    unsigned int num, wait;
    unsigned long flags;
    
    while (1){
	if (!access_ok(p, sizeof(unsigned int)))
	    return -EFAULT;
        get_user(wait, (unsigned long __user *)p);
        p++;
        if (wait == 0) break;

	if (!access_ok(p, sizeof(unsigned int)))
	    return -EFAULT;
        get_user(num, (unsigned long __user *)p);
        p++;

	if (!access_ok(p, sizeof(unsigned int)*num))
	    return -EFAULT;
        m = (struct fm_io *)kzalloc(num*sizeof(unsigned int)
                                + sizeof (struct fm_io), GFP_KERNEL);
        /* DBG(printk("FM: kzalloc() %p\n", m)); */
        if (!m) return -EIO;
        kmalloc_count++;
        m->next = NULL;
        m->wait = wait;
        m->num = num;
        if (copy_from_user(((char *)m) + sizeof(struct fm_io), p,
			   sizeof(unsigned int) * num))
	    return -EFAULT;
        p += num;
        spin_lock_irqsave(&fmpcm_lock, flags);
        if (fm_io_current){
            fm_io_tail->next = m;
            fm_io_tail = m;
        }
        else {
            fm_io_current = fm_io_tail = m;
        }
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
    }
    return 0;
}

/*------------------------------------------------------------------*/
static void discard_queue(void)
{
    struct fm_io *m;
    unsigned long flags;

    spin_lock_irqsave(&fmpcm_lock, flags);
    while (fm_io_current){
        m = fm_io_current;
        fm_io_current = fm_io_current->next;
        kfree(m);
        kmalloc_count--;
#if 0
        if ((fm_wqueue_sync) && (!kmalloc_count))
#else
        if (!kmalloc_count)
#endif
	   {
            wake_up(&fm_wqueue_sync);
            DBG(printk("FM: wake_up (sync)\n"));
        }
    }
    spin_unlock_irqrestore(&fmpcm_lock, flags);;
    /* DBG(printk("FM: discard_queue\n")); */
}

/*------------------------------------------------------------------*/
static int get_kmalloc_count(unsigned int __user *p)
{
    if (!access_ok(p, sizeof(unsigned int)))
	return -EFAULT;
    put_user(kmalloc_count,(unsigned int __user *)p);
    return 0;
}

/*------------------------------------------------------------------*/
int fmpcm_get_status()
{
    return multiopens;
}

/********************************************************************/
int fmpcm_open(struct inode *inode, struct file *file)
{
    if (towns_seq_get_status()!=INITIALIZED){
        return -EBUSY;
    }
    if (pcm_get_rec_status()){
        return -EBUSY;
    }
    if (multiopens == 0)
        set_timer_A(0);
    if (file->f_flags & O_EXCL){
        if (multiopens) return -EBUSY;
        multiopens = -1;
    }
    else {
        if (multiopens == -1) return -EBUSY;
        multiopens++;
    }
    outb(0x00, 0x04ea);    /* PCM INT_MASK register */
    towns_full_slow_down_io();
    return 0;
}

/********************************************************************/
int fmpcm_release(struct inode *inode, struct file *file)
{
    unsigned long flags;

    if (multiopens == -1){
        multiopens = 0;
    }
    else {
        multiopens--;
    }
    if (multiopens != 0) return 0;
    spin_lock_irqsave(&fmpcm_lock, flags);
    stop_timer_A();
    spin_unlock_irqrestore(&fmpcm_lock, flags);;
    discard_queue();
    return 0;
}

/********************************************************************/
int fmpcm_read(struct inode *inode, struct file *file,
               char __user *buffer, int count)
{
    unsigned long pos = file->f_pos;
    unsigned long pos_l;
    if (count < 0) return -EINVAL;
    if (pos >= 65536) return 0;
    if (pos + count > 65536) count = 65536 - pos;

    pos_l = pos + count - 1;
    set_pcm_bank(pos >> 12);
    for (; pos <= pos_l; pos++){
        if (!(pos & 4095)){
            set_pcm_bank(pos >> 12);
        }
        put_user(fm_wave_ram_base[pos & 4095],(unsigned char __user *)buffer++);
    }
    file->f_pos += count;
    return count;
}

/********************************************************************/
int fmpcm_write(struct inode *inode, struct file *file,
                const char __user *buffer, int count)
{
    unsigned long pos = file->f_pos;
    unsigned long pos_l;
    if (count < 0) return -EINVAL;
    if (pos >= 65536) return 0;
    if (pos + count > 65536) count = 65536 - pos;

    pos_l = pos + count - 1;
    set_pcm_bank(pos >> 12);
    for (; pos <= pos_l; pos++){
        if (!(pos & 4095)){
            set_pcm_bank(pos >> 12);
        }
        get_user(fm_wave_ram_base[pos & 4095], (unsigned char __user *)(buffer++));
    }
    file->f_pos += count;
    return count;
}

/********************************************************************/
int fmpcm_ioctl( unsigned int cmd, unsigned long arg)
{
    unsigned char arg3 = (arg >> 16) & 0xff;
    unsigned char arg2 = (arg >> 8) & 0xff;
    unsigned char arg1 = arg & 0xff;
    int ret = 0;
    unsigned long flags;

    switch (cmd){
      case FMIOCTEST1:
        printk("FM: fm_intr_count = %d\n", fm_intr_count);
        printk("FM: kmalloc_count = %d\n", kmalloc_count);
        break;
      case FMIOCTEST2:
        printk("FM: PORT_FM_STST: %x\n", inb(PORT_FM_STAT));
        printk("FM: restart_timer_A\n");
        restart_timer_A();
        break;
      case FMIOCINIT:
        spin_lock_irqsave(&fmpcm_lock, flags);
        stop_timer_A();
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        set_timer_A(0);
        fm_intr_count = 0;
        discard_queue();
        init_fm_all();
        init_pcm_all();
        break;
      case FMIOCTIMERON:
        spin_lock_irqsave(&fmpcm_lock, flags);
        start_timer_A();
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        break;
      case FMIOCTIMEROFF:
        spin_lock_irqsave(&fmpcm_lock, flags);
        stop_timer_A();
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        break;
      case FMIOCSETCOUNT:
        fm_intr_count = arg;
        break;
      case FMIOCDECCOUNT:
        fm_intr_count -= arg;
        break;
      case FMIOCGETCOUNT:
        ret = get_intr_count((unsigned int __user *)arg);
        break;
      case FMIOCSLEEP:
        spin_lock_irqsave(&fmpcm_lock, flags);
        icount_waitfor = arg;
	wait_event_interruptible_timeout(fm_wqueue_sleep, !icount_waitfor,
					 MAX_SCHEDULE_TIMEOUT);
	if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	    (current->pending.signal.sig[1] & ~current->blocked.sig[1])
	    ){
	    ret = -EINTR;
        }
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        break;
      case FMIOCADDQUE:
        ret = add_queue((unsigned int __user *)arg);
        break;
      case FMIOCDISCARDQUE:
        discard_queue();
        break;
      case FMIOCGETMC:
        ret = get_kmalloc_count((unsigned int __user *)arg);
        break;
      case FMIOCSLEEPMC:
        spin_lock_irqsave(&fmpcm_lock, flags);
        mcount_waitfor = arg;
	wait_event_interruptible_timeout(fm_wqueue_sleepmc, !mcount_waitfor,
					 MAX_SCHEDULE_TIMEOUT);
	if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	    (current->pending.signal.sig[1] & ~current->blocked.sig[1])
	    ){
	    ret = -EINTR;
        }
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        break;
      case FMIOCSYNC:
        spin_lock_irqsave(&fmpcm_lock, flags);
	wait_event_interruptible_timeout(fm_wqueue_sync, !fm_io_current,
					 MAX_SCHEDULE_TIMEOUT);
	if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	    (current->pending.signal.sig[1] & ~current->blocked.sig[1])
	    ){
	    ret = -EINTR;
	}
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        break;
      case FMIOCSETTIMER:
        if (arg > 1023) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            set_timer_A(arg & 0xffff);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCSETFMREG:
        if ((arg2 >= 0x24) && (arg2 <= 0x27)) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            set_fmreg(arg3, arg2, arg1);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCSETPCMREG:
        if (arg2 > 8) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            set_pcmreg(arg2, arg1);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCPCMSTART:
        spin_lock_irqsave(&fmpcm_lock, flags);
        pcm_start();
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        break;
      case FMIOCPCMSTOP:
        spin_lock_irqsave(&fmpcm_lock, flags);
        pcm_stop();
        spin_unlock_irqrestore(&fmpcm_lock, flags);;
        break;
      case FMIOCPCMCHON:
        if (arg3 > 7) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            pcm_channel_on(arg3);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCPCMCHOFF:
        if (arg3 > 7) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            pcm_channel_off(arg3);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCPCMSETST:
        if (arg3 > 7) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            pcm_set_st(arg3, arg1);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCPCMSETFD:
        if (arg3 > 7) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            pcm_set_fd(arg3, arg2, arg1);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCPCMSETLS:
        if (arg3 > 7) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            pcm_set_ls(arg3, arg2, arg1);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCPCMSETENV:
        if (arg3 > 7) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            pcm_set_env(arg3, arg1);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      case FMIOCPCMSETPAN:
        if (arg3 > 7) ret = -EINVAL;
        else {
            spin_lock_irqsave(&fmpcm_lock, flags);
            pcm_set_pan(arg3, arg1);
            spin_unlock_irqrestore(&fmpcm_lock, flags);;
        }
        break;
      default:
        ret = -EINVAL;
    }
    return ret;
}

/*==================================================================*/
void fmpcm_init(void)
{
    set_timer_A(0);
    init_fm_all();
    init_pcm_all();
    printk("TOWNS FM/PCM driver started\n");
    return;
}

