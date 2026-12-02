// SPDX-License-Identifier: GPL-2.0-only
/*
 * PCM T-E-S-T driver for FM-TOWNS
 *     Copyright (C) 1993 S.Kouno
 *
 *     93/10/30 Modify by (yama) for integrating into FM-MIDI driver
 *     98/09/06 Modidied by kurati for support AFMT_S8 and AFMT_U16_BE
 *     98/09/15 Modidied by kurati for support AFMT_MU_LAW
 */

#include <linux/string.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/fcntl.h>
#include <linux/delay.h>
#include <linux/types.h>
#include <linux/poll.h>
#include <linux/string.h>
#include <linux/spinlock.h>
#include <linux/mm.h>
#include <linux/fs.h>
#include <linux/uaccess.h>

#include <asm/pgtable.h>
#include <asm/io.h>
#include <asm/segment.h>

#include <linux/fmmidi.h>
#include <linux/pcm.h>

#include "driver.h"
#include "timer.h"
#include "seq.h"

#include <linux/soundcard.h>
#include "ulaw.h"

char *pcm_rec_buffer;

static inline void towns_slow_down_io(void){
    native_io_delay();
}

static inline void towns_full_slow_down_io(void){
    native_io_delay();
    native_io_delay();
    native_io_delay();
    native_io_delay();
}

static DEFINE_SPINLOCK(pcm_lock);

extern int fmpcm_get_status(void);
char *fm_wave_ram_base;

/* 
 * PCM controll variables
 */
static volatile int pcm_play_status = { 0 };
static volatile int pcm_cur_bank = { 0 };
static volatile int pcm_write_bank = { 0 };
static volatile int pcm_write_chan = { 0 };
static volatile int pcm_write_ptr = { 0 };
static volatile int pcm_read_bank = { 0 };
static volatile int pcm_read_ptr = { 0 };
static volatile int pcm_rec_busy = { 0 };
static volatile int pcm_in_intr = { 0 };
static volatile int pcm_data_exist[16] = { 0 };

static volatile int pcm_l_data;
static volatile int pcm_r_data;

static volatile char pcm_rate[2] = { 0 };
static volatile int pcm_rate_cnt = { 0 };

static volatile char *pcm_rec_ptr;
static volatile char *pcm_rec_rdp;
static volatile int pcm_rec_cnt = { 0 };

static volatile char *pcm_bank_buffer_l = { NULL };
static volatile char *pcm_bank_buffer_r = { NULL };

static volatile char pcm_play_mode = { PCM_MONO };

#define DEFAULT_SPEED    8000  /* dsp, audio */
static int formats = AFMT_U8|AFMT_S16_LE|AFMT_U16_BE|AFMT_MU_LAW|
AFMT_S8|AFMT_S16_BE;
static int format, fact;
static int frag, n_buf, snd_size, limit = 0;
static int stereo = 0;
static char *pcm_write_addr;
static int nonblock = 0;

static inline int pcm_put_bank(char data);
static int dsp_play_write(struct inode * , struct file * , const char * , int );
static int dsp_play_write2(struct inode *, struct file *, const char *, int);
static void dsp_play_flush(void);
static void add_pcm_intr(void);
static void dsp_play_init2(int);
static void dsp_intr(void);
static void dsp_play_release(struct inode * inode, struct file * file);
static int dsp_play_select(struct file * , poll_table *);
static int dsp_play_select2(struct file * , poll_table *);
static int dsp_ioctl(unsigned int minor,
		     unsigned int cmd, unsigned long arg );
static int dsp_ioctl2(unsigned int minor,
		      unsigned int cmd, unsigned long arg);

/*
 * initialize PCM driver
 */
static int reset_pcm(void)
{

  /* clear FM timer */
  out_fm(0x24,0);
  out_fm(0x25,0);
  out_fm(0x26,0);
  out_fm(0x27,0x30);

  /* stop pcm */
  outb(0, PCM_CONTROL);

  /* off */
  outb(0xff,PCM_ON_OFF);

  /* clear pointers, counters, status,  ... */
  pcm_cur_bank = 0;
  pcm_write_bank = 0;
  pcm_write_chan = PCM_CHAN_L;
  pcm_write_ptr = 0;
  pcm_play_status = 0;
  pcm_read_bank = 0;
  pcm_read_ptr = 0;
  pcm_rate_cnt = 0;
  pcm_in_intr = 0;
  pcm_rec_rdp = pcm_rec_ptr = pcm_rec_buffer;
  memset((char*)pcm_data_exist,0,sizeof(pcm_data_exist));

  pcm_write_addr = fm_wave_ram_base;

  /* always succeed */
  return 0;
}

/*
 * PCM start to play
 */
static void pcm_start(void)
{

  int unused;

  pcm_play_status = PCM_PLAYING;

  outb(0xff,PCM_ON_OFF); towns_full_slow_down_io();

  outb(0x47,PCM_CONTROL); towns_full_slow_down_io();
  outb(pcm_cur_bank << 4, PCM_ST); towns_full_slow_down_io();
  outb(pcm_rate[0],PCM_FDL); towns_full_slow_down_io();
  outb(pcm_rate[1],PCM_FDH); towns_full_slow_down_io();
  outb(0,PCM_LSL); towns_full_slow_down_io();
  outb(0,PCM_LSH); towns_full_slow_down_io();
  outb(0xff,PCM_ENV); towns_full_slow_down_io();
  outb(0x0f,PCM_PAN); towns_full_slow_down_io();

  outb(0x46,PCM_CONTROL); towns_full_slow_down_io();
  outb((pcm_cur_bank ^ 8) << 4, PCM_ST); towns_full_slow_down_io();
  outb(pcm_rate[0],PCM_FDL); towns_full_slow_down_io();
  outb(pcm_rate[1],PCM_FDH); towns_full_slow_down_io();
  outb(0,PCM_LSL); towns_full_slow_down_io();
  outb(8<<4,PCM_LSH); towns_full_slow_down_io();
  outb(0xff,PCM_ENV); towns_full_slow_down_io();
  outb(0xf0,PCM_PAN); towns_full_slow_down_io();

  outb(0x3f,PCM_ON_OFF); towns_full_slow_down_io();
  outb(0xc6,PCM_CONTROL); towns_full_slow_down_io();

  unused = inb(INT13_REG);
  unused = inb(PCM_IF);

/*
printk("PCM:start\n");
*/
}

/*
 * read buffer
 */
void pcm_rec_intr(void)
{
  int i=0;

  while ((pcm_rec_cnt<sizeof(pcm_rec_buffer))&&(inb(PCM_ADSF) & 1)) {
    *pcm_rec_ptr = inb(PCM_ADSD);
    pcm_rec_cnt++;
    pcm_rec_ptr++;
    i++;
    if (pcm_rec_ptr>=(pcm_rec_buffer+sizeof(pcm_rec_buffer))) {
      pcm_rec_ptr = pcm_rec_buffer;
    }
  }
}

int  pcm_get_rec_status(void)
{
    return pcm_rec_busy;
}

static DECLARE_WAIT_QUEUE_HEAD(pcm_wait);
static int intr_cnt, pcm_intr_cnt;
/*
 * PCM bank interrupt hander
 */
void pcm_bank_switch( void )
{

  int stat2;


    stat2 = inb(PCM_IF);

/*
printk("PCM:IR=%2.2x,NR=%2.2d\n",stat2,pcm_cur_bank);
*/

    if (pcm_play_status==0) {
      outb(0x00,PCM_CONTROL); towns_full_slow_down_io();
      return;
    }

    if (!(stat2 & (1<<((pcm_cur_bank & 7) >> 1)))) {
      return;
    }
  if (--intr_cnt > 0)
    return;
  intr_cnt = pcm_intr_cnt;;

    pcm_data_exist[pcm_cur_bank&7]=0; /* prev bank finish */
    wake_up(&pcm_wait);

    /*
     * test and step in next bank
     */
    pcm_cur_bank = (pcm_cur_bank + 1) & 0xf;
    if (pcm_data_exist[pcm_cur_bank&7]) { /* next bank ready ? */
      ;
#if 0
      outb(0xc7,PCM_CONTROL); towns_full_slow_down_io();
      outb(0xff,PCM_ENV); towns_full_slow_down_io();
      outb(0xc6,PCM_CONTROL); towns_full_slow_down_io();
      outb(0xff,PCM_ENV); towns_full_slow_down_io();
#endif
    } else {
#if 0
      if (pcm_play_status==PCM_PLAYING) {
        outb(0xc7,PCM_CONTROL); towns_full_slow_down_io();
        outb(0x00,PCM_ENV); towns_full_slow_down_io();
        outb(0xc6,PCM_CONTROL); towns_full_slow_down_io();
        outb(0x00,PCM_ENV); towns_full_slow_down_io();
        pcm_write_bank = (pcm_write_bank + 1) & 0x0f;
      } else {
#endif
      /* stop */
        outb(0xff,PCM_ON_OFF); towns_full_slow_down_io();
        outb(0x00,PCM_CONTROL); towns_full_slow_down_io();
        pcm_play_status = 0;
/*
printk("PCM:stop\n");
*/
#if 0
      }
#endif
    }

#if 0
    if (pcm_play_status==PCM_PLAYING) {
      /* test next next bank */
      next_bank = (pcm_cur_bank + 1) % 8;
      pcm_in_intr = 1;
      while (!pcm_data_exist[next_bank]) { /* next bank not ready */
printk("PCM:fill nest bank\n");
        pcm_put_bank(0x80);         /* fill next bank */
      }
      pcm_in_intr = 0;
    }
#endif

}

void (*pcm_handler)(void) = pcm_bank_switch;
#define OMIT_LOOP(c) ((unsigned char)(c)==0xff?0xfe:(c))
/*
 * write to PCM bank
 */
static inline int pcm_put_bank(char data)
{
  unsigned char *address;
  int i;
  unsigned long flags = 0;

  if (pcm_write_chan==PCM_CHAN_L) {
	pcm_l_data = data;
        pcm_write_chan = PCM_CHAN_R;
	return 1;
  }

  if (pcm_data_exist[pcm_write_bank&7]) {
    return 0;
  }

  pcm_r_data = data;
  pcm_write_chan = PCM_CHAN_L;

#if 0
  if ((unsigned char)pcm_l_data == 0xff) {   /* discard loop */
    pcm_l_data = 0xfe;
  }
  if ((unsigned char)pcm_r_data == 0xff) {   /* discard loop */
    pcm_r_data = 0xfe;
  }
#endif

  if (!pcm_in_intr) spin_lock_irqsave(&pcm_lock, flags);

  pcm_bank_buffer_l[pcm_write_ptr] = pcm_l_data;
  pcm_bank_buffer_r[pcm_write_ptr] = pcm_r_data;

  pcm_write_ptr++;
  if (pcm_write_ptr>=PCM_BANK_SIZE) {

    address = fm_wave_ram_base;
    outb(0x80 | ((pcm_write_bank + (0 << 3)) & 0x0f),PCM_CONTROL);
    towns_full_slow_down_io(); towns_full_slow_down_io();
    for (i=0;i<PCM_BANK_SIZE;i++) {
	address[i] = OMIT_LOOP(pcm_bank_buffer_l[i]);
    	towns_slow_down_io();
    }
    towns_full_slow_down_io(); towns_full_slow_down_io();
    outb(0x80 | ((pcm_write_bank ^ (1 << 3)) & 0x0f),PCM_CONTROL);
    towns_full_slow_down_io(); towns_full_slow_down_io();
    for (i=0;i<PCM_BANK_SIZE;i++) {
	address[i] = OMIT_LOOP(pcm_bank_buffer_r[i]);
    	towns_slow_down_io();
    }
    towns_full_slow_down_io(); towns_full_slow_down_io();

    pcm_write_ptr = 0;
    pcm_data_exist[pcm_write_bank&7] = 1;
    pcm_write_bank = (pcm_write_bank + 1) & 0x0f;
    if (pcm_play_status == 0)
      pcm_start();
  }

  if (!pcm_in_intr) spin_unlock_irqrestore(&pcm_lock, flags);

  return 1;

}

static int pcm_get_bank(char *data)
{
  char *address;
  unsigned long flags;

  if (pcm_read_bank>=0x10) {
    return 0;
  }

  spin_lock_irqsave(&pcm_lock, flags);
  address = fm_wave_ram_base + pcm_read_ptr;
  outb(pcm_read_bank,PCM_CONTROL);
  *data = *address;
  spin_unlock_irqrestore(&pcm_lock, flags);

  pcm_read_ptr++;
  if (pcm_read_ptr>=PCM_BANK_SIZE) {
    pcm_read_ptr = 0;
    pcm_read_bank = (pcm_read_bank + 1) & 0x0f;
  }

  return 1;

}

/*
 * write to PCM driver
 */
static int pcm_play_write(struct inode * inode, struct file * file, const char __user * buf, int count)
{
  char c;
  const char __user *temp = buf;

  while (count>0) {

    get_user(c, (unsigned char __user *)temp);
    if (pcm_rate_cnt<2) {
      pcm_rate[pcm_rate_cnt] = c;
      count--;
      temp++;
      pcm_rate_cnt++;
    } else {
      if (pcm_put_bank(c)==1) {
        if (pcm_play_mode==PCM_MONO) {
          pcm_put_bank(c);
        }
        count--;
        temp++;
      }
    }

    if (need_resched()) schedule();
    if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	(current->pending.signal.sig[1] & ~current->blocked.sig[1])
	){
      break;
    }
    /* start */
    /* Modify by (Yama):More efficient using buffuer(bank wave RAM),
                        we wait start until data write more than 2048 byte,
                        or end of data. */
    if ((pcm_rate_cnt>1) && (pcm_play_status==0) && (pcm_write_ptr == 2048 )){
      pcm_start();
    }

    /* return count */

  }
	
  return temp-buf;
}
static int pcm_record_write(struct inode * inode, struct file * file, const char __user * buf, int count)
{
  return -EINVAL;
}
int pcm_write(struct inode * inode, struct file * file, const char __user * buf, int count)
{
  unsigned int minor = iminor(inode)&0x0F;

  switch (minor){
  case 0: case 4:
    return pcm_play_write(inode, file, buf, count);
  case 1:
    return pcm_record_write(inode, file, buf, count);
  case 2: case 3:
    return dsp_play_write(inode, file, buf, count);
  case 6: case 7:
    return dsp_play_write2(inode, file, buf, count);
  }
  return -EINVAL;
}

/*
 * read from PCM driver
 */
static int pcm_play_read(struct inode * inode, struct file * file, char __user * buf, int count)
{
  char c;
  char __user *temp = buf;

  while (count>0) {

    if (pcm_get_bank(&c)==0) {
      break;
    }

    put_user(c,(char __user *)temp);
    count--;
    temp++;

  }
	
  /* return -(error code) or count */
  return temp-buf;
}
static int pcm_record_read(struct inode * inode, struct file * file, char __user * buf, int count)
{
    char c;
    char __user *temp = buf;
    unsigned long flags;

    while (count>0) {

	if (pcm_rec_cnt) {
	    spin_lock_irqsave(&pcm_lock, flags);
	    c = *pcm_rec_rdp;
	    pcm_rec_cnt--;
	    pcm_rec_rdp++;
	    if (pcm_rec_rdp>=(pcm_rec_buffer+sizeof(pcm_rec_buffer))) {
		pcm_rec_rdp = pcm_rec_buffer;
	    }
	    spin_unlock_irqrestore(&pcm_lock, flags);
	    put_user(c, temp);
	    temp++;
	    count--;
	} else {
	    if (need_resched()) schedule();
	    if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
		(current->pending.signal.sig[1] & ~current->blocked.sig[1])
		){
		break;
	    }
	}

    }
	
    /* return -(error code) or count */
    return temp-buf;
}

int pcm_read(struct inode * inode, struct file * file, char __user * buf, int count)
{
  unsigned int minor = iminor(inode)&0x0F;
  switch (minor) {
  case 0: case 2: case 3: case 4: case 6: case 7:
    return pcm_play_read(inode, file, buf, count);
  case 1:
    return pcm_record_read(inode, file, buf, count);
  }
  return -EINVAL;
}

/*
 * lseek ... no support
 */
int pcm_lseek(struct inode * inode, struct file * file, off_t offset, int origin)
{
  return -EINVAL;
}

static void dsp_play_init(int dev)
{
  outb(0xff, PCM_ON_OFF); towns_full_slow_down_io();
  outb(0x47, PCM_CONTROL);
  pcm_cur_bank = 0;
  pcm_write_bank = 0;
  pcm_write_chan = PCM_CHAN_L;
  pcm_write_ptr = 0;
  pcm_read_bank = 0;
  pcm_read_ptr = 0;
  pcm_in_intr = 0;
  memset((char*)pcm_data_exist, 0, sizeof(pcm_data_exist));
  *(short *)pcm_rate = (DEFAULT_SPEED << 11)/19200;
  pcm_rate_cnt = 2;
  pcm_intr_cnt = 19200/DEFAULT_SPEED;
  intr_cnt = pcm_intr_cnt;
  switch (dev){
  case 2: case 6:
    format = AFMT_U8;
    break;
  case 3: case 7:
    format = AFMT_MU_LAW;
    break;
  }
  stereo = 0;
}

/*
 * open PCM driver
 */
static int pcm_play_open(struct inode * inode, struct file * file)
{
  unsigned int minor = iminor(inode)&0x0F;

  /* playing ? */
  if (pcm_play_status) {
      wake_up(&pcm_wait);
      return -EBUSY;
  }

  nonblock = file->f_flags & O_NONBLOCK;
  switch (minor) {
  case 0:
    pcm_play_mode = PCM_MONO;
    break;
  case 2: 
  case 3:
    outb(0x0f, PCM_MASK);
    limit = 0;
    dsp_play_init(minor);
    return 0;
  case 4:
    pcm_play_mode = PCM_STEREO;
    break;
  case 6: case 7:
    outb(0xff, PCM_MASK);
    pcm_handler = dsp_intr;
    limit = 0;
    dsp_play_init2(minor);
    return 0;
  }
  pcm_handler = pcm_bank_switch;
  add_pcm_intr();
  pcm_intr_cnt = 1;
  intr_cnt = pcm_intr_cnt;
  
  /* clear pointers, counters, status, ..... */
  pcm_cur_bank = 0;
  pcm_write_bank = 0;
  pcm_write_chan = PCM_CHAN_L;
  pcm_write_ptr = 0;
  pcm_read_bank = 0;
  pcm_read_ptr = 0;
  pcm_rate_cnt = 0;
  pcm_in_intr = 0;
  memset((char*)pcm_data_exist,0,sizeof(pcm_data_exist));

  pcm_play_status = -1;
  while (!pcm_data_exist[0]) {          /* clear first bank */
    (void)pcm_put_bank(0x80);
  }
  pcm_play_status = 0;

  /* return always 0 */
  return 0;
}

static int pcm_record_open(struct inode * inode, struct file * file)
{

  /* For avoid conflict FM timer-A interrupt of MIDI sequancer. */
  if (towns_seq_get_status()!=INITIALIZED) {
    return -EBUSY;
  }
  if (fmpcm_get_status()) {
    return -EBUSY;
  }

  /* recording ? */
  if (pcm_rec_busy) {
    return -EBUSY;
  }

  /* printk("PCM:record\n"); */

  /* init pointers and counter */
  pcm_rec_rdp = pcm_rec_ptr = pcm_rec_buffer;
  pcm_rec_cnt = 0;

  /* init status */
  pcm_rec_busy = 1;

  /* clear AD converter */
  outb(0,PCM_ADSF);

  /* use FM timer A */
  out_fm(0x24,0xfe);
  out_fm(0x25,0x00);
  out_fm(0x27,0x05);

  /* return always 0 */
  return 0;
}

int pcm_open(struct inode * inode, struct file * file)
{
  unsigned int minor = iminor(inode)&0x0F;

  switch (minor){
  case 0: case 2: case 3: case 4: case 6: case 7:
      return pcm_play_open(inode, file);
  case 1:
      return pcm_record_open(inode, file);
  }
  return -ENODEV;
}

static void pcm_play_flush(void)
{
  if (pcm_write_ptr == 0)
    return;
  while (pcm_write_ptr)
    pcm_put_bank(0x80);
}

/*
 * release PCM driver
 */
static void pcm_play_release(struct inode * inode, struct file * file)
{

  if (pcm_rate_cnt<2) return;

  /* Modify by (Yama): If not PCM_PLAYING, it means data lengthless than
                       PCM_BANK_SIZE and don't start playing yet. So we must start
                       playing. */ 

  while (pcm_write_ptr) {
    pcm_put_bank(0x80);
  }

  if( pcm_play_status != PCM_PLAYING ){
    pcm_start();
  }

  pcm_play_status = PCM_STOP;
  while (pcm_play_status) {
/*printk("PCM:Stopping(%d)\n",pcm_play_status);*/
    if (need_resched()) schedule();
    if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	(current->pending.signal.sig[1] & ~current->blocked.sig[1])
	){
      /* stop */
      outb(0xff,PCM_ON_OFF);
      pcm_play_status = 0;
      /* printk("PCM:stop\n"); */
      break;
    }
  }
}

static void pcm_record_release(struct inode * inode, struct file * file)
{

  pcm_rec_busy = 0;

  out_fm(0x27,0x30);

  /* printk("PCM:stop\n"); */
}

void pcm_release(struct inode * inode, struct file * file)
{
  unsigned int minor = iminor(inode)&0x0F;

  switch (minor){
  case 0: case 2: case 3: case 4:
    pcm_play_release(inode, file);
    break;
  case 1:
    pcm_record_release(inode, file);
    break;
  case 6: case 7:
    dsp_play_release(inode, file);
    break;
  }
}

/*
 * add interrupt handler for PCM I/F
 */
static void add_pcm_intr(void)
{

  outb(0x0f,PCM_MASK);

}

/*
 * initialize
 */
void pcm_init(void)
{
  reset_pcm();

  printk(KERN_INFO "TOWNS PCM driver start");

  if ((inb(0x30) & 0x07) == 0x03)
      fm_wave_ram_base = ioremap(0x00F80000, PCM_BANK_SIZE);
  else
      fm_wave_ram_base = ioremap(0xc2200000, PCM_BANK_SIZE);

  add_pcm_intr();

  printk("ed\n");

  pcm_bank_buffer_r = (char *)kzalloc(PCM_BANK_SIZE*sizeof(long), GFP_KERNEL);
  pcm_bank_buffer_l = (char *)kzalloc(PCM_BANK_SIZE*sizeof(long), GFP_KERNEL);

  while(pcm_put_bank(0x80));
  reset_pcm();
}

static int pcm_play_select(struct file *file, poll_table * wait)
{
    //  unsigned long flags;

    //  spin_lock_irqsave(&pcm_lock,flags);
    poll_wait(file, &pcm_wait, wait);
    //  spin_unlock_irqrestore(&pcm_lock, flags);
    if (!pcm_data_exist[pcm_write_bank & 7]){
	return POLLOUT | POLLWRNORM;
    }
    return 0;          
}

#if 0
static int pcm_rec_select(struct file *file, poll_table *wait)
{
  unsigned long flags;

  spin_lock_irqsave(&pcm_lock,flags);
  poll_wait(file, &pcm_wait, wait);
  spin_unlock_irqrestore(&pcm_lock, flags);
  if (pcm_rec_cnt > 0){
      return POLLIN | POLLRDNORM;
  }
  return 0;          
}
#endif

int pcm_select(struct file *file,
		poll_table * wait)
{
  struct inode *inode = file_inode(file);
  unsigned int minor = iminor(inode) & 0x0f;

  switch (minor){
  case 0: /* pcm */ 
  case 4: /* pcm8stereo */ 
    return pcm_play_select(file, wait);
  case 2: /* dsp8stereo */
  case 3: /* audiostereo */
    return dsp_play_select(file, wait);
  case 6: /* dsp8mono */
  case 7: /* audiomono */
    return dsp_play_select2(file, wait);
  case 1: /* pcmrec */
#if 0
    return pcm_rec_select(file, wait);
#else
    return -ENODEV;
#endif
  }
  return -ENODEV;
}

int pcm_ioctl(unsigned int dev, unsigned int cmd, unsigned long arg )
{
  unsigned int minor = dev & 0x0F;

  switch (minor){
  case 2: case 3: /* stereo */
    return dsp_ioctl(minor, cmd, arg);
  case 6: case 7: /* mono */
    return dsp_ioctl2(minor, cmd, arg);
  }
  return -EINVAL;
}


/* stereo */
static int dsp_ioctl(unsigned int minor,
                         unsigned int cmd, unsigned long arg )
{  
  int dev, speed;
  long __user *p = (long __user *)arg;

  dev = minor;
#ifdef DEBUG
  printk("DSP: ioctl cmd=0x%x, arg=0x%lx\n", cmd, arg);
#endif
  switch (cmd){
  case SNDCTL_DSP_RESET:
    dsp_play_init(dev);
    return 0;
  case SNDCTL_DSP_SYNC:
    pcm_play_flush();
    return 0;
  case SNDCTL_DSP_SPEED:
    get_user(speed, p);
#ifdef DEBUG
    printk("DSP: set speed to %d\n", speed);
#endif
    if (speed > 19200)
      speed = 19200;
    *(short *)pcm_rate = (speed << 11)/19200;
    pcm_intr_cnt = 19200/speed;
    intr_cnt = pcm_intr_cnt;
    put_user(speed, p);
    pcm_rate_cnt = 2;
    return 0;
  case SNDCTL_DSP_STEREO:
    get_user(stereo, p);
#ifdef DEBUG
    printk("DSP: set stereo = %d\n", stereo);
#endif
    return 0;
  case SNDCTL_DSP_GETBLKSIZE:
    put_user(PCM_BANK_SIZE, p);
    return 0;
  case SOUND_PCM_WRITE_CHANNELS:
    get_user(stereo, p);
    stereo--;
#ifdef DEBUG
    printk("DSP: write channels = %d\n", stereo + 1);
#endif
    return 0;
  case SOUND_PCM_READ_CHANNELS:
    return put_user(((stereo > 0) ? 2 : 1), p);
  case SOUND_PCM_WRITE_FILTER:
  case SNDCTL_DSP_POST:
  case SNDCTL_DSP_SUBDIVIDE:
    return 0;
  case SNDCTL_DSP_SETFRAGMENT:
    get_user(fact, p);
#ifdef DEBUG
    printk("DSP: setfragment 0x%x\n", fact);
#endif
    frag = 1 << (fact & 0xff);
    n_buf = (fact >> 16) & 0xff;
    if (n_buf < 2)
      limit = 8 - 2;
    else if (n_buf < 7)
      limit = 8 - n_buf;
    else
      limit = 0;
    return 0;
  case SNDCTL_DSP_GETFMTS:
    put_user(formats, p);
    return 0;
  case SNDCTL_DSP_SETFMT:
    get_user(format, p);
#ifdef DEBUG
    printk("DSP: set format to 0x%x\n", format);
#endif
    if (format == AFMT_U8 || format == AFMT_MU_LAW || format == AFMT_S8) {
       if (stereo) {
	  snd_size = 2;
       } else {
	  snd_size = 1;
       }
    }
    else {
      if (stereo)
        snd_size = 4;
      else
        snd_size = 2;
    }
    return 0;
  default:
    return -EINVAL;
  }
}

#define SNDCNV(c) if (c < 0){ if ((c = -c) == -128) c = 0x7f; } else { c |= 0x80; }
#define SNDCNV2(c) if (c >= 0) { if ((c = 0x80 - c) == -128) c = 0x7f; }
#if 0
#define SND_WAITING \
  spin_lock_irqsave(&pcm_lock, flags);\
  if ((pcm_data_exist[(pcm_write_bank + limit) & 7]) && \
      nonblock){					\
      spin_unlock_irqrestore(&pcm_lock, flags);\
      return temp-buf;\
  }						\
  wait_event_interruptible_timeout(pcm_wait,			\
				   !(pcm_data_exist[(pcm_write_bank + limit) & 7]),\
				   MAX_SCHEDULE_TIMEOUT);		\
  if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||	\
      (current->pending.signal.sig[1] & ~current->blocked.sig[1])	\
      ){								\
      spin_unlock_irqrestore(&pcm_lock, flags);\
      return temp-buf;\
  }\
  spin_unlock_irqrestore(&pcm_lock, flags);
#endif
#define SND_WAITING \
  if ((pcm_data_exist[(pcm_write_bank + limit) & 7]) && \
      nonblock){					\
      return temp-buf;\
  }						\
  wait_event_interruptible_timeout(pcm_wait,			\
				   !(pcm_data_exist[(pcm_write_bank + limit) & 7]),\
				   MAX_SCHEDULE_TIMEOUT);		\
  if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||	\
      (current->pending.signal.sig[1] & ~current->blocked.sig[1])	\
      ){								\
      return temp-buf;\
  }

static int dsp_play_write(struct inode * inode, struct file * file, 
			  const char __user * buf, int count)
{
  char c;
  const char __user *temp;
  char data[4];
  int cnt;
  //  unsigned long flags;

  if (count == 0){
    pcm_play_flush();
    return count;
  }
  cnt = count;
  temp = buf;
  switch (format){
  case AFMT_U8:
    while (--cnt >= 0){
      get_user(c, temp);
      SNDCNV2(c);
      if (pcm_write_ptr == 0){
	SND_WAITING;
      }
      temp++;
      pcm_put_bank(c);
      if (stereo) {
	 get_user(c, temp);
	 SNDCNV2(c);
	 temp++;
	 cnt--;
      }
      pcm_put_bank(c);
    }
    break;

  case AFMT_S8:
    while (--cnt >= 0){
      get_user(c, temp);
      SNDCNV(c);
      if (pcm_write_ptr == 0){
	SND_WAITING;
      }
      temp++;
      pcm_put_bank(c);
      if (stereo) {
	 get_user(c, temp);
	 SNDCNV(c);
	 temp++;
	 cnt--;
      }
      pcm_put_bank(c);
    }
    break;

  case  AFMT_MU_LAW:
    while (--cnt >= 0){
      get_user(c, temp);
      c = ulaw_dsp[(unsigned char)c];
      SNDCNV2(c);
      if (pcm_write_ptr == 0){
	SND_WAITING;
      }
      temp++;
      pcm_put_bank(c);
      if (stereo) {
	 get_user(c, temp);
	 c = ulaw_dsp[(unsigned char)c];
	 SNDCNV2(c);
	 temp++;
	 cnt--;
      }
      pcm_put_bank(c);
    }
    break;
  default:
    if (stereo){
      cnt >>= 2;
      while (--cnt >= 0){
	get_user(*(long *)data, (long __user *)temp);
	switch (format) {
	 case AFMT_S16_BE:
	    c = data[0];
	    break;
	 default:
	    c = data[1];
	    break;
	}
	SNDCNV(c);
	if (pcm_write_ptr == 0){
	  SND_WAITING;
	}
	temp += 4;
	pcm_put_bank(c);
	switch (format) {
	 case AFMT_S16_BE:
	    c = data[2];
	    break;
	 default:
	    c = data[3];
	    break;
	}
	SNDCNV(c);
	pcm_put_bank(c);
      }
    } else { /* monoral */
      cnt >>= 1;
      while (--cnt >= 0){
	get_user(*(short *)data, (short __user *)temp);
	switch (format) {
	 case AFMT_S16_BE:
	    c = data[0];
	    break;
	 default:
	    c = data[1]; /* MSB */
	    break;
	}
	SNDCNV(c);
	if (pcm_write_ptr == 0){
	  SND_WAITING;
	}
	temp += 2;
	pcm_put_bank(c);
        pcm_put_bank(c);
      }
    }
  }
  return count;
}

static int dsp_play_select(struct file *file, poll_table *wait)
{
    //  unsigned long flags;

    //  spin_lock_irqsave(&pcm_lock, flags);
    poll_wait(file, &pcm_wait, wait);
    //  spin_unlock_irqrestore(&pcm_lock, flags);
    if (!pcm_data_exist[(pcm_write_bank + limit) & 7]){
	return POLLOUT | POLLWRNORM;
    }
    return 0;          
}

/*---------- Mono -----------*/
#define N_BANK		16
#define DATA_MASK	(N_BANK - 1)
#define BANK_MASK	15

static void dsp_play_release(struct inode * inode, struct file * file)
{
    //  unsigned long flags;

    dsp_play_flush();
    //  spin_lock_irqsave(&pcm_lock, flags);

    wait_event_interruptible_timeout(pcm_wait, pcm_play_status == 0,
				     MAX_SCHEDULE_TIMEOUT);
    if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	(current->pending.signal.sig[1] & ~current->blocked.sig[1])
	){
	outb(0xff, PCM_ON_OFF); towns_full_slow_down_io();
	outb(0x47, PCM_CONTROL);
	pcm_play_status = 0;
    }
    //  spin_unlock_irqrestore(&pcm_lock, flags);
}

static void dsp_play_init2(int dev)
{
  dsp_play_init(dev);
  outb(0x00, PCM_CONTROL);
  pcm_write_addr = fm_wave_ram_base;
}

static int dsp_ioctl2(unsigned int minor,
		      unsigned int cmd, unsigned long arg )
{
  long __user *p = (long __user *) arg;
  int dev, speed;

  dev = minor;
#ifdef DEBUG
  printk("DSP: ioctl cmd=0x%x, arg=0x%lx\n", cmd, arg);
#endif
  switch (cmd){
  case SNDCTL_DSP_RESET:
    dsp_play_init2(dev);
    return 0;
  case SNDCTL_DSP_SYNC:
    dsp_play_flush();
    return 0;
  case SNDCTL_DSP_SPEED:
    get_user(speed, p);
#ifdef DEBUG
    printk("DSP: set speed to %d\n", speed);
#endif
    if (speed > 19200)
      speed = 19200;
    *(short *)pcm_rate = (speed << 11)/19200;
    pcm_intr_cnt = 19200/speed;
    intr_cnt = pcm_intr_cnt;
    put_user(speed,p);
    pcm_rate_cnt = 2;
    return 0;
  case SNDCTL_DSP_STEREO:
    get_user(stereo, p);
#ifdef DEBUG
    printk("DSP: set stereo = %d\n", stereo);
#endif
    return 0;
  case SNDCTL_DSP_GETBLKSIZE:
    put_user(PCM_BANK_SIZE, p);
    return 0;
  case SOUND_PCM_WRITE_CHANNELS:
    get_user(stereo, p);
    stereo--;
#ifdef DEBUG
    printk("DSP: write channels = %d\n", stereo + 1);
#endif
    return 0;
  case SOUND_PCM_READ_CHANNELS:
    return put_user(((stereo > 0) ? 2 : 1), p);
  case SOUND_PCM_WRITE_FILTER:
  case SNDCTL_DSP_POST:
  case SNDCTL_DSP_SUBDIVIDE:
    return 0;
  case SNDCTL_DSP_SETFRAGMENT:
    get_user(fact, p);
#ifdef DEBUG
    printk("DSP: setfragment 0x%x\n", fact);
#endif
    frag = 1 << (fact & 0xff);
    n_buf = (fact >> 16) & 0xff;
    if (n_buf < 2)
      limit = N_BANK - 2;
    else if (n_buf < 7)
      limit = N_BANK - n_buf;
    else
      limit = 0;
    return 0;
  case SNDCTL_DSP_GETFMTS:
    put_user(formats, p);
    return 0;
  case SNDCTL_DSP_SETFMT:
    get_user(format, p);
#ifdef DEBUG
    printk("DSP: set format to 0x%x\n", format);
#endif
    if (format == AFMT_U8 || format == AFMT_MU_LAW || format == AFMT_S8) {
       if (stereo) {
	  snd_size = 2;
       } else {
	  snd_size = 1;
       }
    }
    else {
      if (stereo)
        snd_size = 4;
      else
        snd_size = 2;
    }
    return 0;
  default:
    return -EINVAL;
  }
}

static void dsp_start(void)
{
  int unused;
  unsigned long flags;

  outb(0xff, PCM_ON_OFF); towns_full_slow_down_io();
  outb(0x47, PCM_CONTROL); towns_full_slow_down_io();
  outb(pcm_cur_bank << 4, PCM_ST); towns_full_slow_down_io();
  outb(pcm_rate[0], PCM_FDL); towns_full_slow_down_io();
  outb(pcm_rate[1], PCM_FDH); towns_full_slow_down_io();
  outb(0, PCM_LSL); towns_full_slow_down_io();
  outb(0, PCM_LSH); towns_full_slow_down_io();
  outb(0xff, PCM_ENV); towns_full_slow_down_io();
  outb(0x88, PCM_PAN); towns_full_slow_down_io();

  spin_lock_irqsave(&pcm_lock, flags);
  pcm_play_status = PCM_PLAYING;
  outb(0x7f, PCM_ON_OFF); towns_full_slow_down_io();
  outb(0xc7, PCM_CONTROL); towns_full_slow_down_io();
  unused = inb(INT13_REG);
  unused = inb(PCM_IF);
  spin_unlock_irqrestore(&pcm_lock, flags);
#ifdef DEBUG
  printk("DSP:start\n");
#endif
}

static void dsp_intr(void)
{
  int stat2;

  stat2 = inb(PCM_IF); towns_full_slow_down_io();
/*
  printk("PCM:IR=%2.2x,NR=%2.2d\n",stat2,pcm_cur_bank);
*/
  if (pcm_play_status == 0){
    outb(0xff, PCM_ON_OFF); towns_full_slow_down_io();
    outb(0x47, PCM_CONTROL); towns_full_slow_down_io();
#ifdef DEBUG
    printk("DSP: stop1\n");
#endif
    return;
  }
  if (!(stat2 & (1 << ((pcm_cur_bank & DATA_MASK) >> 1)))){
#ifdef DEBUG
    printk("DSP: stray, 0x%x, %d\n", stat2, pcm_cur_bank);
#endif
    return;
  }
  if (--intr_cnt > 0)
    return;
  intr_cnt = pcm_intr_cnt;

  pcm_data_exist[pcm_cur_bank & DATA_MASK] = 0; /* finish */
  /*
   * test and step in next bank
   */
  pcm_cur_bank = (pcm_cur_bank + 1) & BANK_MASK;
  if (!pcm_data_exist[pcm_cur_bank & DATA_MASK]){ /* next bank not ready ? */
    outb(0xff, PCM_ON_OFF); towns_full_slow_down_io();
    outb(0x47, PCM_CONTROL); towns_full_slow_down_io();
    pcm_play_status = 0;
#ifdef DEBUG
    printk("DSP:stop, %d,%d,%d,%x\n", pcm_cur_bank, pcm_write_bank, pcm_write_ptr, (unsigned int)pcm_wait);
#endif
  }
  wake_up(&pcm_wait);
#ifdef DEBUG
  printk("DSP: do wake up %d\n", pcm_cur_bank);
#endif
}

static int dsp_put_bank(char data)
{
    //    unsigned long flags;

    if (pcm_write_ptr == 0){
	//	spin_lock_irqsave(&pcm_lock, flags);
	if ((pcm_data_exist[(pcm_write_bank + limit) & DATA_MASK]) && 
	    nonblock){
	    //	    spin_unlock_irqrestore(&pcm_lock, flags);
	    return -1;
	}
	wait_event_interruptible_timeout(pcm_wait,
					 !(pcm_data_exist[(pcm_write_bank + limit) & DATA_MASK]),
					 MAX_SCHEDULE_TIMEOUT);
	if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	    (current->pending.signal.sig[1] & ~current->blocked.sig[1])
	    ){
	    //	    spin_unlock_irqrestore(&pcm_lock, flags);
	    return -1;
	}
	//	spin_unlock_irqrestore(&pcm_lock, flags);
    }
    *pcm_write_addr++ = data;
#if 0
    towns_full_slow_down_io();
#endif
    if (++pcm_write_ptr >= PCM_BANK_SIZE){
	pcm_data_exist[pcm_write_bank & DATA_MASK] = 1;
	pcm_write_bank = (pcm_write_bank + 1) & BANK_MASK;
	pcm_write_ptr = 0;
	towns_full_slow_down_io(); towns_full_slow_down_io();
	outb(0x80 + pcm_write_bank, PCM_CONTROL);
	towns_full_slow_down_io(); towns_full_slow_down_io();
	pcm_write_addr = fm_wave_ram_base;
	if (pcm_play_status == 0)
	    dsp_start();
    }
    return 0;
}

static void dsp_play_flush(void)
{
  if (pcm_write_ptr == 0)
    return;
#if 0
  outb(0x80 + pcm_write_bank, PCM_CONTROL);
  towns_full_slow_down_io(); towns_full_slow_down_io();
#endif
  while (pcm_write_ptr != 0){
    dsp_put_bank(0x80);
  }
}

/* WAV16 --> SND */
#define SNDCNV3(c) if (c < 0){ if ((c = -c) == -128) c = 0x7f; } else { if ((c += 0x80) == -1) c = 0xfe; }
/* WAV8 --> SND */
#define SNDCNV4(c) if (c < 0){ if (c == -1) c = 0xfe; } else { if ((c = 0x80 - c) == -128) c = 0x7f; }

static int dsp_play_write2(struct inode * inode, struct file * file, 
			  const char __user * buf, int count)
{
  char c;
  char __user *temp;
  char data[4];
  int cnt;

  if (count == 0){
    dsp_play_flush();
    return count;
  }
#if 0
  outb(0x80 + pcm_write_bank, PCM_CONTROL);
  towns_full_slow_down_io(); towns_full_slow_down_io();
#endif
  cnt = count;
  temp = (char __user *) buf;
  switch (format){
  case AFMT_U8:
    while (--cnt >= 0){
       if (stereo) {
	  get_user(data[0], temp++);
	  get_user(data[1], temp);
	  c = (data[0] + data[1]) >> 1;
       } else {
	  get_user(c, temp);
       }
      SNDCNV4(c);
      if (dsp_put_bank(c) < 0)
        return temp - buf;
      temp++;
    }
    break;

  case AFMT_S8:
     while (--cnt >= 0){
	if (stereo) {
	   get_user(*(short *)data, (short __user *)temp);
	   c = (data[0] + data[1]) >> 1;
	} else {
	   get_user(c, (short __user *)temp);
	}
	SNDCNV3(c);
	if (dsp_put_bank(c) < 0)
	   return temp - buf;
	temp++;
     }
     break;

  case  AFMT_MU_LAW:
    while (--cnt >= 0){
       if (stereo) {
	  get_user(*(short *)data, (short __user *) temp);
	  c = (data[0] + data[1]) >> 1;
       } else {
	  get_user(c, temp);
       }
      c = ulaw_dsp[(unsigned char)c];
      SNDCNV4(c);
      if (dsp_put_bank(c) < 0)
        return temp - buf;
      temp++;
    }
    break;
  default:
    if (stereo){
      cnt >>= 2;
      while (--cnt >= 0){
	get_user(*(long *)data, (long __user *)temp);
	switch (format) {
	 case AFMT_S16_BE:
	    c = ((short)data[0] + (short)data[2]) >> 1;
	    break;
	 default:
	    c = ((short)data[1] + (short)data[3]) >> 1;
	    break;
	}
	SNDCNV3(c);
	if (dsp_put_bank(c) < 0)
	  return temp - buf;
	temp += 4;
      }
    } else { /* mono */
      cnt >>= 1;
      while (--cnt >= 0){
	get_user(*(short *)data, (short __user *)temp);
	switch (format) {
	 case AFMT_S16_BE:
	    c = data[0];
	    break;
	 default:
	    c = data[1]; /* MSB */
	    break;
	}
	SNDCNV3(c);
	if (dsp_put_bank(c) < 0)
	  return temp - buf;
	temp += 2;
      }
    }
  }
  return count;
}

static int dsp_play_select2(struct file *file, poll_table *wait)
{
    //  unsigned long flags;

    //  spin_lock_irqsave(&pcm_lock, flags);
    poll_wait(file, &pcm_wait, wait);
    //  spin_unlock_irqrestore(&pcm_lock, flags);
    if (!pcm_data_exist[(pcm_write_bank + limit) & DATA_MASK]){
	return POLLOUT | POLLWRNORM;
    }
    return 0;          
}

/*
 *  NEW-PCM driver 
 *       1994.10.16 by K.Oki(SLANP)
 *  (record part)
 *       1996.04.29 by C.Kawai
 */ 

#define	PCM16_VERSION	"0.2"

#define PCM16_BUFF_SIZE	PCM_BANK_SIZE
#define PCM16_BUFF_NUM	16
#define PCM16_MAX_BUFF_NUM	128
static int  pcm16_status;
static int  pcm16_next_buff;
static int  pcm16_cur_buff;
static int  pcm16_buff_num;
static int  pcm16_flag;
static char *pcm16_buf_ptr[PCM16_MAX_BUFF_NUM];
static int  pcm16_dma_count[PCM16_MAX_BUFF_NUM];
static int  pcm16_dma_tcount;

#define DEFAULT_SPEED    8000  /* dsp, audio */
static int pcm16_formats;
static int pcm16_format, pcm16_fact;
static int pcm16_stereo;

DECLARE_WAIT_QUEUE_HEAD(pcm16_wait);
static int pcm16_wait_flag = 0;
static int pcm16_fragment, pcm16_limit, pcm16_nbuf;
static int pcm16_byte_counter, pcm16_cur_count, pcm16_frag_counter;
static int pcm16_enable_bits;

static int pcm16_ADDA_init(void)
{
 
  int timeout;

 /* Initialize AD-DA */
  outb(0x80,PCM16_SYS);

  timeout=0xfffff;   /* If CPU is more faster than 486DX2-66,
                    this value will be small. */

  while((inb(PCM16_SYS)&0x80) && timeout--);

  if(timeout==0) {
    printk("...Time out. \n16bitPCM : AD-DA initialize failed\n");
    return 1;
  }
  outb(PCM16_IRQ5,PCM16_SYS); /* SET IRQ5 */  
  outb(0x05,PCM16_MODE);      /* Level Set */
  return 0;
}

static void pcm16_buffer_init(int frag)
{
  int cnt;

  if ((pcm16_nbuf = PCM_REC_SIZ / frag) > PCM16_MAX_BUFF_NUM)
    pcm16_nbuf = PCM16_MAX_BUFF_NUM;
  pcm16_limit = pcm16_nbuf;

  pcm16_buf_ptr[0] = (char *)(((u_int)pcm_rec_buffer + 0xfff) & ~0xfff); /* page align */
  for (cnt = 1; cnt < pcm16_nbuf; cnt++)
    pcm16_buf_ptr[cnt] = pcm16_buf_ptr[cnt-1] + frag;
}

/*
 * open 16bitPCM driver
 */
static int pcm16_play_open(struct inode * inode, struct file * file)
{
  int cnt;

  if((pcm16_flag&PCM16_OPEN)!=0) return -EBUSY;
  if(pcm16_ADDA_init()) return -EIO; 

  outb(PCM16_IRQ5,PCM16_SYS);   /* PLAY SET */

  pcm16_status=PCM16_STOP;
  pcm16_next_buff=0;
  pcm16_dma_tcount=0;
  pcm16_cur_buff=0;
  pcm16_buff_num=0;

  pcm16_fragment = PCM16_BUFF_SIZE;
  pcm16_buffer_init(pcm16_fragment);
  pcm16_byte_counter = pcm16_frag_counter = 0;
  pcm16_format = AFMT_S16_LE;

  for (cnt = 0; cnt < pcm16_nbuf; cnt++){
    pcm16_dma_count[cnt]=0;
  }
  pcm16_flag|=PCM16_OPEN;
  return 0;
}

static void dsp16_play_reset(void)
{
  int cnt;

  pcm16_enable_bits = PCM_ENABLE_OUTPUT;
  pcm16_status=PCM16_STOP;
  pcm16_next_buff=0;
  pcm16_dma_tcount=0;
  pcm16_cur_buff=0;
  pcm16_buff_num=0;
  pcm16_byte_counter = pcm16_frag_counter = 0;
  for (cnt = 0; cnt < pcm16_nbuf; cnt++){
    pcm16_dma_count[cnt]=0;
  }
}

static int dsp16_play_open(struct inode * inode, struct file * file)
{
  u_char mode;

  if ((file->f_flags & O_ACCMODE) == O_RDONLY)
    return -EINVAL;
  if (pcm16_flag & PCM16_OPEN) 
    return -EBUSY;
  if (pcm16_ADDA_init()) 
    return -EIO; 

  outb(PCM16_IRQ5,PCM16_SYS);   /* PLAY SET */

  /* default fragment, format */
  pcm16_fragment = 2048;
  pcm16_buffer_init(pcm16_fragment);
  pcm16_format = AFMT_S16_LE;
  mode = inb(PCM16_MODE) & 0x07;
  mode |= 0x18; /* WAV, 16bit, stereo */
  outb(mode, PCM16_MODE);

  dsp16_play_reset();

  pcm16_flag |= PCM16_OPEN;
  return 0;
}

/*
 * Prototype declaration for pcm16_record_open()
 */
static int pcm16_record_start(void);
static int pcm16_record_open(struct inode * inode, struct file * file)
{
  int cnt;

  if((pcm16_flag&PCM16_OPEN)!=0) return -EBUSY;
  if(pcm16_ADDA_init()) return -EIO; 

  outb(PCM16_IRQ5|0x10,PCM16_SYS);   /* REC SET */

  pcm16_next_buff=0;
  pcm16_cur_buff=0;
  pcm16_buff_num=PCM16_BUFF_NUM;
  pcm16_flag|=PCM16_OPEN;

  pcm16_fragment = PCM16_BUFF_SIZE;
  pcm16_buffer_init(pcm16_fragment);

  for(cnt=0;cnt<PCM16_BUFF_NUM;cnt++) {
    pcm16_dma_count[cnt]=PCM16_BUFF_SIZE;
  }
  pcm16_record_start();
  pcm16_flag|=PCM16_START;
  return 0;
}

int pcm16_open(struct inode * inode, struct file * file)
{
  unsigned int minor = iminor(inode)&0x0F;

  if (!(pcm16_flag & PCM16_EXIST))
    return -ENODEV;
  switch (minor){
      case 0:
          return pcm16_play_open(inode, file);
      case 1:
          return pcm16_record_open(inode, file);
      case 2:
          return dsp16_play_open(inode, file);
  }
  return -EINVAL;
}

/*
 * pcm16_record_continue
 */
static int pcm16_record_continue(void)
{
  unsigned int addres;

  addres=virt_to_phys(pcm16_buf_ptr[pcm16_cur_buff]);
  outb(0x01, PCM16_BANKSW);
  outw(PCM16_BUFF_SIZE / 2 - 1, PCM16_CNT_L);
  outw(addres&0xffff, PCM16_DMA_ADD0);
  outw((addres>>16)&0xffff, PCM16_DMA_ADD2);
  pcm16_cur_buff++;
  pcm16_cur_buff&=(PCM16_BUFF_NUM-1);
  outb(0x13,PCM16_STATE); /* auto initilaize use */
  pcm16_status=PCM16_ATRECORD;
  return 0;
}

/*
 * pcm16_record_start
 */
static int pcm16_record_start(void)
{
  unsigned int timeout;
  unsigned int addres;

  addres=virt_to_phys(pcm16_buf_ptr[pcm16_cur_buff]);
  outb(0x00, PCM16_BANKSW);
  outw(PCM16_BUFF_SIZE / 2 - 1, PCM16_CNT_L);
  outw(addres&0xffff, PCM16_DMA_ADD0);
  outw((addres>>16)&0xffff, PCM16_DMA_ADD2);
  pcm16_cur_buff++;
  pcm16_cur_buff&=(PCM16_BUFF_NUM-1);

  /* Next addres,counter set */

  if(pcm16_buff_num==1){
    outb(0x03,PCM16_STATE); /* auto initilaize unuse */
    pcm16_status=PCM16_NATRECORD;
  } else {
    pcm16_record_continue();
  }
 
  /* A/D initialize check */

  timeout=0xffffffff;
  while(inb(PCM16_REC_PLAY)&0x80 && --timeout);
  if(timeout==0) {
    printk("Time Out. A/D Not Ready !!\n");
    pcm16_status=PCM16_STOP;
    return 1;
  }
  return 0;
}


/*
 * pcm16_play_start
 */
static int pcm16_play_start(void)
{
  unsigned int dma_count;
  unsigned int timeout;
  unsigned int addres;

  if (pcm16_flag & PCM16_MAPPED)
    pcm16_cur_count = pcm16_fragment;
  else
    pcm16_cur_count = (pcm16_dma_count[pcm16_cur_buff] + 1) & ~1;
  dma_count = pcm16_cur_count/2 - 1;
  addres=virt_to_phys(pcm16_buf_ptr[pcm16_cur_buff]);
  outb(0x00,PCM16_BANKSW);
  outw(dma_count,PCM16_CNT_L);
  outw(addres&0xffff,PCM16_DMA_ADD0);
  outw((addres>>16)&0xffff,PCM16_DMA_ADD2);

  pcm16_cur_buff++;
  if (pcm16_cur_buff == pcm16_limit)
    pcm16_cur_buff = 0;

  /* Next addres,counter set */

  if (pcm16_flag & PCM16_MAPPED)
    dma_count = pcm16_fragment;
  else
    dma_count = (pcm16_dma_count[pcm16_cur_buff] + 1) & ~1;
  dma_count = dma_count/2 - 1;
  addres=virt_to_phys(pcm16_buf_ptr[pcm16_cur_buff]);

  if(!(pcm16_flag & PCM16_MAPPED)  &&  pcm16_buff_num <= 1){
    outb(0x03,PCM16_STATE); /* auto initilaize unuse */
    pcm16_status=PCM16_NATPLAY;
  } else {
    outb(0x01,PCM16_BANKSW);
    outw(dma_count,PCM16_CNT_L);
    outw(addres&0xffff,PCM16_DMA_ADD0);
    outw((addres>>16)&0xffff,PCM16_DMA_ADD2);
    pcm16_cur_buff++;
    if (pcm16_cur_buff == pcm16_limit)
      pcm16_cur_buff = 0;
    outb(0x13,PCM16_STATE); /* auto initilaize use */
    pcm16_status=PCM16_ATPLAY;
  }
 
  /* D/A initialize check */

  timeout=0xffffffff;
  while(inb(PCM16_REC_PLAY)&0x40 && --timeout);

  if(timeout==0) {
    printk("Time Out. D/A Not Ready !!\n");
    return 1;
  }
  /* start DMA */
  outb(0x00,PCM16_REC_PLAY);
  return 0;
}

static void pcm16_play_stop(void)
{
  if (pcm16_status != PCM16_STOP){
    pcm16_status = PCM16_STOP;
    outb(0x03,PCM16_REC_PLAY);       /* DMA BUFFER STOP */
    outb(0x01,PCM16_STATE);          /* DMA transend IRQ off */
  }
}

/*
 * pcm16_play_copy
 */
static const char __user *pcm16_play_copy(const char __user *buf)
{
  if(pcm16_dma_tcount<=0) return buf;
  if(pcm16_dma_tcount>PCM16_BUFF_SIZE) {
    pcm16_dma_count[pcm16_next_buff]=PCM16_BUFF_SIZE;
    pcm16_dma_tcount-=PCM16_BUFF_SIZE;
  } else {
    pcm16_dma_count[pcm16_next_buff]=pcm16_dma_tcount;
    pcm16_dma_tcount=0;
  }

  switch(pcm16_format) {
   case AFMT_S16_BE:
      {
	 char *p;
	 char __user *q;
	 int i;
	 for(i=0,
		p=(char *)pcm16_buf_ptr[pcm16_next_buff],
		q= (char __user *) buf;
	     i<pcm16_dma_count[pcm16_next_buff];
	     i+=2){
	    get_user(*p, (q+1));
	    p++;
	    get_user(*p, (q));
	    p++;
	    q+=2;
	 }
      }
      break;
   default:
       if (copy_from_user((void *)pcm16_buf_ptr[pcm16_next_buff]
			  ,(void __user *)buf,pcm16_dma_count[pcm16_next_buff]))
	   return (char *) 0;
       break;
  }

  buf+=pcm16_dma_count[pcm16_next_buff];


  /*  odd check */
  if(pcm16_dma_count[pcm16_next_buff]&0x01){
    *(pcm16_buf_ptr[pcm16_next_buff]+pcm16_dma_count[pcm16_next_buff]+1)=0x80;
  }
  /* set next buff */
  pcm16_next_buff++;
  if (pcm16_next_buff == pcm16_limit)
    pcm16_next_buff = 0;
  pcm16_buff_num++;
  return buf;
}


/*
 * write to PCM driver
 */
static int pcm16_play_write(struct inode * inode, struct file * file, const char __user * buf, int count)
{
//    unsigned long flags;
    pcm16_dma_tcount=count;

    while(pcm16_dma_tcount>0){
//	spin_lock_irqsave(&pcm_lock, flags);
	if(pcm16_status==PCM16_STOP){
//	    spin_unlock_irqrestore(&pcm_lock, flags);
	    while((pcm16_dma_tcount>0) && (pcm16_buff_num < pcm16_limit)){
		if (!(buf=pcm16_play_copy(buf))) {
		    return -EINVAL;
		}
	    }
	    if(pcm16_play_start()) break;
	} else if(pcm16_buff_num < pcm16_limit){
//	    spin_unlock_irqrestore(&pcm_lock, flags);
	    if (!(buf=pcm16_play_copy(buf))) {
		return -EINVAL;
	    }
	} else {
	    pcm16_wait_flag = 1;
	    wait_event_timeout(pcm16_wait,!pcm16_wait_flag,MAX_SCHEDULE_TIMEOUT);
//	    spin_unlock_irqrestore(&pcm_lock, flags);
	} 
    }
    return count;
}

#define DSP16_BUFF_SIZE  (512)

/*
 * dsp16_play_copy
 */
static const char __user *dsp16_play_copy(const char __user *buf)
{
  if(pcm16_dma_tcount<=0) return buf;
  if(pcm16_dma_tcount>DSP16_BUFF_SIZE) {
    pcm16_dma_count[pcm16_next_buff]=DSP16_BUFF_SIZE;
    pcm16_dma_tcount-=DSP16_BUFF_SIZE;
  } else {
    pcm16_dma_count[pcm16_next_buff]=pcm16_dma_tcount;
    pcm16_dma_tcount=0;
  }

  switch(pcm16_format) {
   case AFMT_S16_BE:
      {
	 char *p;
	 char __user *q;
	 int i;
	 for(i=0,
		p=(char *)pcm16_buf_ptr[pcm16_next_buff],
		q=(char __user *)buf;
	     i<pcm16_dma_count[pcm16_next_buff];
	     i+=2){
	    get_user(*p, (q+1));
	    p++;
	    get_user(*p, q);
	    p++;
	    q+=2;
	 }
      }
      break;
   case AFMT_S8:
      {
	 char *p;
	 char __user *q;
	 int i;
	 for(i=0,
		p=(char *)pcm16_buf_ptr[pcm16_next_buff],
		q=(char __user *)buf;
	     i<pcm16_dma_count[pcm16_next_buff];
	     i++){
	    get_user(*p, q);
	    *p += 0x80;
	    p++; q++;
	 }
      }
      break;
   case AFMT_MU_LAW:
      {
	 char *p;
	 char __user *q;
	 int i;
	 for(i=0,
		p=(char *)pcm16_buf_ptr[pcm16_next_buff],
		q=(char __user *)buf;
	     i<pcm16_dma_count[pcm16_next_buff];
	     i++){
	    get_user(*p, q);
	    *p = ulaw_dsp[(unsigned char) *p];
	    p++; q++;
	 }
      }
      break;
   default:
       if (copy_from_user((void *)pcm16_buf_ptr[pcm16_next_buff]
			  ,(void __user *)buf,pcm16_dma_count[pcm16_next_buff]))
	   return (char *) 0;
       break;
  }

  buf+=pcm16_dma_count[pcm16_next_buff];


  /*  odd check */
  if(pcm16_dma_count[pcm16_next_buff]&0x01){
    *(pcm16_buf_ptr[pcm16_next_buff]+pcm16_dma_count[pcm16_next_buff]+1)=0x80;
  }
  /* set next buff */
  pcm16_next_buff++;
  if (pcm16_next_buff == pcm16_limit)
    pcm16_next_buff = 0;
  pcm16_buff_num++;
  return buf;
}

/*
 * write to DSP16 driver
 */
static int dsp16_play_write(struct inode * inode, struct file * file, const char __user * buf, int count)
{
//    unsigned long flags;

    pcm16_dma_tcount=count;

    while(pcm16_dma_tcount>0){
//	spin_lock_irqsave(&pcm_lock, flags);
	if(pcm16_status==PCM16_STOP){
//	    spin_unlock_irqrestore(&pcm_lock, flags);
	    if (!(buf=dsp16_play_copy(buf))) {
		return -EINVAL;
	    }
	    if(pcm16_play_start()) break;
	} else if(pcm16_buff_num < pcm16_limit){
//	    spin_unlock_irqrestore(&pcm_lock, flags);
	    if (!(buf=dsp16_play_copy(buf))) {
		return -EINVAL;
	    }
	} else {
	    pcm16_wait_flag = 1;
	    wait_event_timeout(pcm16_wait,!pcm16_wait_flag, MAX_SCHEDULE_TIMEOUT);
//	    spin_unlock_irqrestore(&pcm_lock, flags);
	} 
    }
    return count;
}

static int pcm16_record_write(struct inode * inode, struct file * file, const char __user * buf, int count)
{
  return -EINVAL;
}

int pcm16_write(struct inode * inode, struct file * file, const char __user * buf, int count)
{
  unsigned int minor = iminor(inode)&0x0F;

  switch (minor){
  case 0:
    return pcm16_play_write(inode, file, buf, count);
  case 1:
    return pcm16_record_write(inode, file, buf, count);
  case 2:
    return dsp16_play_write(inode, file, buf, count);
  }
  return -EINVAL;
}

/*
 * pcm16_record_copy
 */
static char __user *pcm16_record_copy(char __user *buf)
{
  unsigned int	address;
  unsigned int	count;

  count = pcm16_dma_count[pcm16_next_buff];
  address = (unsigned int)(pcm16_buf_ptr[pcm16_next_buff] + PCM16_BUFF_SIZE - count);
  if (count <= pcm16_dma_tcount) {
      if (copy_to_user((void __user *)buf, (void *)address, count))
	  return (char *) 0;
      pcm16_dma_tcount -= count;
      buf += count;
      pcm16_dma_count[pcm16_next_buff] = PCM16_BUFF_SIZE;
      pcm16_next_buff++;
      pcm16_next_buff&=(PCM16_BUFF_NUM-1);
      pcm16_buff_num++;
      switch (pcm16_status) {
       case PCM16_STOP:
	   printk("PCM16: Data Losing in Recording.\n");
	   pcm16_record_start();
	   outb(0x00,PCM16_REC_PLAY);
	   break;
       case PCM16_NATRECORD:
	   pcm16_record_continue();
	   break;
      }
  } else {
      if (copy_to_user((void __user *)buf, (void *)address, pcm16_dma_tcount))
	  return (char *) 0;
      buf += pcm16_dma_tcount;
      pcm16_dma_count[pcm16_next_buff] -= pcm16_dma_tcount;
      pcm16_dma_tcount = 0;
  }
  return buf;
}

/*
 * read from PCM driver
 */
static int pcm16_record_read(struct inode * inode, struct file * file, char __user * buf, int count)
{

  pcm16_dma_tcount=count;
  if (pcm16_flag & PCM16_START) {
    /* start DMA */
    outb(0x00,PCM16_REC_PLAY);
    pcm16_flag ^= PCM16_START;
  }

  while(pcm16_dma_tcount>0){
    if(PCM16_BUFF_NUM - pcm16_buff_num>0){
	if (!(buf=pcm16_record_copy(buf))) return -EINVAL;
    } else {
	pcm16_wait_flag = 1;
	wait_event_timeout(pcm16_wait,!pcm16_wait_flag, MAX_SCHEDULE_TIMEOUT);
	continue;
    } 
  }
  return count-pcm16_dma_tcount;
}

int pcm16_read(struct inode * inode, struct file * file, char __user * buf, int count)
{

  unsigned int minor = iminor(inode)&0x0F;
  switch (minor){
  case 1:
    return pcm16_record_read(inode, file, buf, count);
  }
  return -EINVAL;
}

int pcm16_select(struct file *file,
		poll_table * wait)
{
    struct inode *inode = file_inode(file);
    unsigned int minor = iminor(inode) & 0x0f;
    //    unsigned long flags;

    switch (minor){
     case 0: /* pcm16 */ 
     case 2: /* dsp16 */
	 if (pcm16_flag & PCM16_MAPPED){
	     //	     spin_lock_irqsave(&pcm_lock, flags);
	     poll_wait(file, &pcm16_wait, wait);
	     //	     spin_unlock_irqrestore(&pcm_lock, flags);
	     if (pcm16_frag_counter) {
		 return POLLOUT | POLLWRNORM;
	     }
	     return 0;
	 }
	 //	 spin_lock_irqsave(&pcm_lock, flags);
	 poll_wait(file, &pcm16_wait, wait);
	 //	 spin_unlock_irqrestore(&pcm_lock, flags);
	 if (pcm16_buff_num < pcm16_limit){
	     return POLLOUT | POLLWRNORM;
	 }
	 return 0;
     case 1: /* pcm16rec */
	 return -ENODEV; /* temporary */
    }
    return -ENODEV;
}

int pcm16_mmap(struct inode *inode, struct file *file, struct vm_area_struct *vma)
{
  unsigned int minor = iminor(inode) & 0x0f;
  u_long size;
  pgprot_t prot;
  u_char fill;
#ifdef CONFIG_WRITE_BACK
  extern int towns_use_wb;
#endif

#if 0
  if ((vma->vm_flags & (VM_READ|VM_WRITE)) == (VM_READ|VM_WRITE)){
    printk ("Sound: Cannot do read/write mmap()\n");
    return -EINVAL;
  }
#endif
  if (pcm16_flag & PCM16_MAPPED){
    printk ("Sound: mmap() called twice for the same DMA buffer\n");
    return -EIO;
  }
  if (vma->vm_pgoff != 0){
    printk ("Sound: mmap() offset must be 0.\n");
    return -EINVAL;
  }
  size = vma->vm_end - vma->vm_start;
  if (size != pcm16_fragment * pcm16_nbuf){
    printk ("Sound: mmap() size = %ld. Should be %d\n",
	    size, pcm16_fragment * pcm16_nbuf);
  }

  switch (minor){
  case 0: /* pcm16 */ 
  case 2: /* dsp16 */
    if (! (vma->vm_flags & VM_WRITE))
      return -EINVAL;
    prot = vma->vm_page_prot;
#ifdef CONFIG_WRITE_BACK
    if (towns_use_wb)
      prot.pgprot |= _PAGE_WT;
#endif
    if (remap_pfn_range(vma, vma->vm_start,
			 (u_long)pcm16_buf_ptr[0]>>PAGE_SHIFT, size, prot))
      return -EAGAIN;
    /*
    vma->vm_inode = inode;
    */
    /*
    vma->vm_file = file;
    inode_inc_count (inode);
    */
    pcm16_flag |= PCM16_MAPPED;
    fill = (pcm16_format==AFMT_U8 || pcm16_format==AFMT_MU_LAW || pcm16_format == AFMT_S8)
       ? 0x80 : 0x00;
    memset((char *)pcm16_buf_ptr[0], fill, size);
    return 0;
  case 1: /* pcm16rec */
    if (! (vma->vm_flags & VM_READ))
      return -EINVAL;
    return -EINVAL; /* temporary */
  }
  return -ENODEV;
}

static int pcm16_playrec_ioctl(unsigned int cmd, unsigned long arg )
{
   unsigned int	timeout;
   int flag;

   flag = 0;
   switch (cmd)
    {
     case PCM16_CTL_RATE: /* set sampling rate */
      outb(arg,PCM16_CLK);
      flag = inb(PCM16_CLK);
      break;
     case PCM16_CTL_STMONO: /* stereo or monoral */
      flag=inb(PCM16_MODE);
      flag=(flag & 0x2f) | ((arg&0x01)<<4);
      outb(flag,PCM16_MODE);
      break;
     case PCM16_CTL_SNDWAV: /* data format */
      flag=inb(PCM16_MODE);
      flag=(flag & 0x1f) | ((arg&0x01)<<5);
      outb(flag,PCM16_MODE);
      break;
    case PCM16_CTL_TRNSLEVEL:
      flag=inb(PCM16_MODE);
      flag=(flag & 0x38) | (arg&0x07);
      outb(flag,PCM16_MODE);
      break;
    case PCM16_CTL_BITS:
      flag=inb(PCM16_MODE);
      flag=(flag & 0x37) | ((arg &0x01)<<3);
      outb(flag,PCM16_MODE);
      break;
    }
    timeout=0xffffffff;
    while(inb(PCM16_REC_PLAY)&0x80 && --timeout);
    if(timeout==0) {
      printk("Time Out. AD/DA Not Ready !!\n");
      pcm16_status=PCM16_STOP;
    }
    return flag;
}

static int dsp16_ioctl(unsigned int minor,
                         unsigned int cmd, unsigned long arg )
{
    long __user *p = (long __user *) arg;
    int dev, speed,flag,i;
    struct audio_buf_info info;
    static int rate[]={ 5513, 8000, 9600,11025,12000,16000,
			19200,22050,24000,32000,44100,48000};
    static char clk[]= {0x09,0x08,0x07,0x06,0x0b,0x05,
			0x04,0x03,0x0a,0x02,0x01,0x00};
    //    unsigned long flags;

    dev = minor;

#ifdef DEBUG
    printk("DSP: ioctl cmd=0x%x, arg=0x%lx\n", cmd, arg);
#endif
    switch (cmd){
     case SNDCTL_DSP_RESET:
	 pcm16_play_stop();
	 dsp16_play_reset();
	 return 0;
     case SNDCTL_DSP_GETCAPS:
	 {
	     int info = 1;	/* Revision level of this ioctl() */

	     info |= DSP_CAP_TRIGGER|DSP_CAP_MMAP;
	     if (copy_to_user(p, (char *) &info, sizeof (info)))
		 return -EINVAL;
	 }
	 return 0;
     case SNDCTL_DSP_SYNC:
	 //	 spin_lock_irqsave(&pcm_lock, flags);
	 wait_event_timeout(pcm16_wait,
			    !((pcm16_status!=PCM16_STOP) || (pcm16_buff_num>0)),
			    MAX_SCHEDULE_TIMEOUT);
	 //	 spin_unlock_irqrestore(&pcm_lock, flags);
	 return 0;
     case SNDCTL_DSP_SPEED:
	 get_user(speed, p);
#ifdef DEBUG 
	 printk("DSP: set speed to %d", speed);
#endif
	 for (i = 0; i < 12; i++)
	     if (speed <= rate[i])
		 break;
	 if (i == 12)
	     i = 11;
	 else if (i > 0){
	     if (speed - rate[i - 1] < rate[i] - speed)
		 i--;
	 }
	 speed = rate[i];
#ifdef DEBUG
	 printk("--> %d\n", speed);
#endif
	 outb(clk[i],PCM16_CLK);
	 put_user(speed, p);
	 return 0;
     case SNDCTL_DSP_STEREO:
	 get_user(pcm16_stereo, p);
#ifdef DEBUG
	 printk("DSP: set stereo = %d\n", pcm16_stereo);
#endif
	 flag=inb(PCM16_MODE);
	 flag=(flag & 0x2f) | ((pcm16_stereo&0x01)<<4);
	 outb(flag,PCM16_MODE);
	 return 0;
     case SNDCTL_DSP_GETBLKSIZE:
	 put_user(PCM_BANK_SIZE, p);
	 return 0;
     case SOUND_PCM_WRITE_CHANNELS:
	 get_user(pcm16_stereo, p);
	 pcm16_stereo--;
#ifdef DEBUG
	 printk("DSP: write channels = %d\n", pcm16_stereo + 1);
#endif
	 flag=inb(PCM16_MODE);
	 flag=(flag & 0x2f) | ((pcm16_stereo&0x01)<<4);
	 outb(flag,PCM16_MODE);
	 return 0;
     case SOUND_PCM_READ_CHANNELS:
	 return put_user(((stereo > 0) ? 2 : 1), p);
     case SOUND_PCM_WRITE_FILTER:
     case SNDCTL_DSP_POST:
     case SNDCTL_DSP_SUBDIVIDE:
	 return 0;
     case SNDCTL_DSP_SETFRAGMENT:
	 get_user(pcm16_fact, p);
#ifdef DEBUG
	 printk("DSP: setfragment 0x%x\n", pcm16_fact);
#endif
	 pcm16_fragment = 1 << (pcm16_fact & 0xff);
	 pcm16_buffer_init(pcm16_fragment);
	 pcm16_limit = (pcm16_fact >> 16) & 0xff;
	 if (pcm16_limit < 4)
	     pcm16_limit = 4;
	 if (pcm16_limit > pcm16_nbuf)
	     pcm16_limit = pcm16_nbuf;
	 return 0;
     case SNDCTL_DSP_GETFMTS:
	 put_user(pcm16_formats, p);
	 return 0;
     case SNDCTL_DSP_SETFMT:
	 get_user(pcm16_format, p);
#ifdef DEBUG
	 printk("DSP: set format to 0x%x\n", pcm16_format);
#endif
	 flag=inb(PCM16_MODE);
	 if (pcm16_format == AFMT_U8 || pcm16_format == AFMT_MU_LAW || pcm16_format == AFMT_S8){
	     flag&=0x37;
	 } else {
	     flag=(flag & 0x37) | 0x08;
	 }
	 outb(flag,PCM16_MODE);
	 return 0;
     case SNDCTL_DSP_GETOSPACE:
	 info.fragstotal = pcm16_nbuf;
	 info.fragments = pcm16_nbuf - pcm16_buff_num;
	 info.fragsize = pcm16_fragment;
	 info.bytes = info.fragments * info.fragsize;
#ifdef DEBUG
	 printk("DSP: getospace: %d %d %d %d\n", info.fragstotal, info.fragments, info.fragsize, info.bytes);
#endif
	 if (copy_to_user (p, (char *)&info, sizeof (info)))
	     return -EINVAL;
	 return 0;
     case SNDCTL_DSP_SETTRIGGER:
	 {
	     u_long flags;
	     int bits;
	     int changed;

	     get_user(bits, p);

#ifdef DEBUG
	     printk("DSP: settrigger bits=0x%x, flag=0x%x, stat=0x%x\n", bits, pcm16_flag, pcm16_status);
#endif
	     spin_lock_irqsave(&pcm_lock, flags);
	     changed = pcm16_enable_bits ^ bits;
	     if (((changed & bits) & PCM_ENABLE_OUTPUT) && (pcm16_flag & PCM16_MAPPED)
		 && (pcm16_status == PCM16_STOP)){
		 pcm16_play_start();
	     }
	     pcm16_enable_bits = bits;
	     spin_unlock_irqrestore(&pcm_lock, flags);
	 }
	 put_user(pcm16_enable_bits, p);
	 return 0;

     case SNDCTL_DSP_GETTRIGGER:
	 put_user(pcm16_enable_bits, p);
	 return 0;
     case SNDCTL_DSP_SETSYNCRO:
#ifdef DEBUG
	 printk("DSP: setsyncro\n");
#endif
	 pcm16_play_stop();
	 return 0;
     case SNDCTL_DSP_GETOPTR:
	 {
	     count_info info;
	     int bp;
	     u_long flags;

#ifdef DEBUG
	     printk("DSP: getoptr %d,%d\n", pcm16_byte_counter, pcm16_frag_counter);
#endif
	     spin_lock_irqsave(&pcm_lock, flags);
	     info.bytes = pcm16_byte_counter;
	     info.blocks = pcm16_frag_counter;
	     if ((bp = pcm16_cur_buff - 1) < 0)
		 bp = pcm16_limit - 1;
	     info.ptr = bp * pcm16_fragment;
	     if (pcm16_flag & PCM16_MAPPED)
		 pcm16_frag_counter = 0;
	     if (copy_to_user (p, (char *)&info, sizeof (info))) {
		 spin_unlock_irqrestore(&pcm_lock, flags);
		 return -EINVAL;
	     }
	     spin_unlock_irqrestore(&pcm_lock, flags);
	 }
	 return 0;
     default:
	 return -EINVAL;
    }
}

int pcm16_ioctl(unsigned int dev,
		unsigned int cmd, unsigned long arg )
{
    unsigned int minor = dev & 0x0F;
    switch(minor){
     case 0:
     case 1:
	 return pcm16_playrec_ioctl(cmd,arg);
     case 2:
	 return dsp16_ioctl(minor,cmd,arg);
    }
    return -EINVAL;
}

static void pcm16_play_intr(void)
{
    unsigned int dma_count;
    unsigned int addres;

    if(pcm16_buff_num>0) pcm16_buff_num--;

    pcm16_frag_counter++;
    pcm16_byte_counter += pcm16_cur_count;
    if (pcm16_flag & PCM16_MAPPED)
	dma_count = pcm16_fragment;
    else
	dma_count = (pcm16_dma_count[pcm16_cur_buff] + 1) & ~1;
    dma_count = dma_count/2 - 1;
    addres=virt_to_phys(pcm16_buf_ptr[pcm16_cur_buff]);

    if(dma_count==0) {
	printk("16bitPCM : pcm16_dma_count=%d\n",dma_count);
	return;
    }
    if(pcm16_status==PCM16_NATPLAY) {
	if(pcm16_buff_num>0) {
	    pcm16_play_start();
	} else {
	    pcm16_play_stop();
	}
	pcm16_wait_flag = 0;
	wake_up(&pcm16_wait);
	return;
    }

    outb(0x01,PCM16_BANKSW);
    pcm16_cur_count = ((unsigned short)inw(PCM16_CNT_L) + 1) * 2; /* base reg. */

    if(!(pcm16_flag & PCM16_MAPPED)  &&  pcm16_buff_num == 1){
	pcm16_status=PCM16_NATPLAY;
	outb(0x03,PCM16_STATE);          /* auto initialize unuse */
	pcm16_wait_flag = 0;
	wake_up(&pcm16_wait);
	return ;
    }

    outb(0x01,PCM16_BANKSW);
    outw(dma_count,PCM16_CNT_L);
    outw(addres&0xffff,PCM16_DMA_ADD0);
    outw((addres>>16)&0xffff,PCM16_DMA_ADD2);
    outb(0x13,PCM16_STATE);

    pcm16_cur_buff++;
    if (pcm16_cur_buff == pcm16_limit)
	pcm16_cur_buff = 0;
    pcm16_wait_flag = 0;
    wake_up(&pcm16_wait);
}

static void pcm16_record_intr(void)
{
    unsigned int addres;

    pcm16_buff_num--;
    if(pcm16_buff_num < 0) {
	printk("Unexpected Value 'pcm16_buff_num' = %d\n", pcm16_buff_num);
	printk("\tin pcm16_record_intr()\n");
	pcm16_buff_num = 0;
	pcm16_status = PCM16_NATRECORD;
    }
    switch (pcm16_buff_num) {
     case 0:
	 if(pcm16_status!=PCM16_NATRECORD) {
	     printk("Unexpected Value 'pcm16_status' = %d\n", pcm16_status);
	     printk("\tin pcm16_record_intr()\n");
	 }
	 pcm16_status=PCM16_STOP;
	 outb(0x03,PCM16_REC_PLAY);       /* DMA BUFFER STOP */
	 outb(0x01,PCM16_STATE);          /* DMA transend IRQ off */
	 break;
     case 1:
	 pcm16_status=PCM16_NATRECORD;
	 outb(0x03,PCM16_STATE);          /* auto initialize unuse */
	 break;
     default:
	 addres=virt_to_phys(pcm16_buf_ptr[pcm16_cur_buff]);
	 outb(0x01, PCM16_BANKSW);
	 outw(PCM16_BUFF_SIZE / 2 - 1, PCM16_CNT_L);
	 outw(addres&0xffff, PCM16_DMA_ADD0);
	 outw((addres>>16)&0xffff, PCM16_DMA_ADD2);
	 outb(0x13, PCM16_STATE);
	 pcm16_cur_buff++;
	 pcm16_cur_buff&=(PCM16_BUFF_NUM-1);
	 break;
    }
    pcm16_wait_flag = 0;
    wake_up(&pcm16_wait);
}

/*
 *  interrupt handler
 */
void pcm16_intr(void)
{
    if(pcm16_flag&PCM16_EXIST){
	switch (pcm16_status) {
	 case PCM16_ATPLAY:
	 case PCM16_NATPLAY:
	     pcm16_play_intr();
	     break;
	 case PCM16_ATRECORD:
	 case PCM16_NATRECORD:
	     pcm16_record_intr();
	     break;
	}
    }
}

/*
 * initialize 16bitPCM
 */
int pcm16_init(void)
{
    int banksw;

    pcm16_formats = AFMT_U8|AFMT_S16_LE|AFMT_U16_BE|AFMT_MU_LAW|
	AFMT_S8|AFMT_S16_BE;

    banksw=inb(PCM16_BANKSW);

    printk(KERN_INFO "TOWNS 16bit PCM driver v"PCM16_VERSION" by SLANP " );  

    /*    Check AD-DA exist */
    if(banksw & 0x80){
	printk("don't exist 16bitPCM.\n");
	return 0;
    }
    if(pcm16_ADDA_init()) return 0;

    pcm16_flag=PCM16_EXIST;

    pcm16_fragment = PCM16_BUFF_SIZE;

    pcm_rec_buffer = kmalloc(PCM_REC_SIZ+4096, GFP_KERNEL);

    pcm16_buffer_init(pcm16_fragment);

    printk("started.\n");

    return 1;
}

static void pcm16_play_release(struct inode * inode,struct file * file)
{
    //    unsigned long flags;

    if (pcm16_flag & PCM16_MAPPED)
	pcm16_play_stop();
    else {
	//	spin_lock_irqsave(&pcm_lock, flags);
	wait_event_timeout(pcm16_wait,
			   !((pcm16_status!=PCM16_STOP) || (pcm16_buff_num>0)),
			   MAX_SCHEDULE_TIMEOUT);
	//	spin_unlock_irqrestore(&pcm_lock, flags);
    }
    pcm16_ADDA_init();          /* reset AD-DA */
    pcm16_flag &= ~(PCM16_OPEN|PCM16_MAPPED);
}

static void pcm16_record_release(struct inode * inode,struct file * file)
{
    pcm16_status=PCM16_STOP;
    outb(0x03,PCM16_REC_PLAY);       /* DMA BUFFER STOP */
    outb(0x01,PCM16_STATE);          /* DMA transend IRQ off */
    pcm16_ADDA_init();          /* reset AD-DA */
    pcm16_flag^=PCM16_OPEN;
}

void pcm16_release(struct inode * inode, struct file * file)
{
    unsigned int minor = iminor(inode)&0x0F;

    switch (minor){
     case 0:
     case 2:
	 pcm16_play_release(inode, file);
	 break;
     case 1:
	 pcm16_record_release(inode, file);
	 break;
    }

    kfree(pcm_rec_buffer);
}
