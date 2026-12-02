// SPDX-License-Identifier: GPL-2.0-only
/********************************

   FM-TOWNS midi device driver
                Written by (yama)

   93/10/29 add PCM driver make by S.Kouno
                           add  by (Yama)
   94/10/15 modify irq No. request process by K.Fukuchi

   94/10/17 add 16bit PCM driver
		 make by K.Oki(SLANP)
   96/03/22 add FM/PCM driver   by A.Higuchi
   96/12/23 add mixer driver    by N.Maruichi
   05/04/21 fix tsound devfs    by Z80-OOLONG (NAKATSUKA, Yukitaka)

*********************************/

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/tty.h>
#include <linux/signal.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/major.h>
#include <linux/poll.h>
#include <linux/init.h>
#include <linux/spinlock.h>
#include <linux/interrupt.h>
#include <linux/device.h>
#include <linux/fs.h>

#include <asm/io.h>
#include <asm/segment.h>
#include <asm/irq.h>

#include <linux/fmmidi.h>
#include <linux/pcm.h>
#include <linux/townsvol.h>

#include "ver.h"
#include "driver.h"
#include "seq.h"
#include "midi.h"
#include "timer.h"
#include "smf.h"
#include "fmpcm.h"

static DEFINE_SPINLOCK(driver_lock);

extern TownsMixerInfo townsSystemMixer;

#define DRIVER_NAME "tsound"

struct class *sound_class;
EXPORT_SYMBOL(sound_class);

/* Usefull wait routine.(Thanks for CD driver by S.Nomura) */
static void io_wait(void)
{
    static int dummy[5];

    dummy[0]++;
    dummy[1]++;
    dummy[2]++;
    dummy[3]++;
    dummy[4]++;
}
void snd_io_wait( void ){
    int i;

    if( loops_per_jiffy == 1 ){
        for( i=0; i< 60; i++ ){
           io_wait();
        }
    }else{
        udelay(300);
    }
}


/* Device Driver routines. */
static int fmmidi_open( struct inode *inode, struct file *file)
{
    int dev,ret;

    dev = iminor(inode);

    switch( dev & FMIDI_MINOR_MASK ){
      case FMIDI_MIDI:
	  ret=midi_open( inode, file );
      break;
      case FMIDI_SEQ:
	  ret=towns_seq_open( inode, file );
      break;
      case FMIDI_SEQCTL:
	  ret=0;
      break;
      case FMIDI_PCM:
	  ret=pcm_open( inode, file );
      break;
      case FMIDI_MIXER:
	  ret=towns_mixer_open( inode, file );
      break;
      case FMIDI_PCM16:
	  ret=pcm16_open( inode, file );
      break;
      case FMIDI_FM:
	  ret=fmpcm_open( inode, file );
      break;
      default:
	  ret=-ENODEV;
	  break;
    }

    return ret;
}

static int fmmidi_release( struct inode *inode, struct file *file)
{
    int dev;

    dev = iminor(inode);

    switch( dev & FMIDI_MINOR_MASK ){
      case FMIDI_MIDI:
	  midi_release();
      break;
      case FMIDI_SEQ:
        towns_seq_release( inode, file );
      break;
      case FMIDI_SEQCTL:
        ;
      break;
      case FMIDI_PCM:
        pcm_release( inode, file );
      break;
      case FMIDI_MIXER:
	towns_mixer_release( inode, file );
      break;
      case FMIDI_PCM16:
	pcm16_release(inode,file );
      break;
      case FMIDI_FM:
        fmpcm_release( inode, file );
      break;
    }

    return 0;
}

static ssize_t fmmidi_write(struct file * file, const char * buffer,
			    size_t count, loff_t *ppos)
{
    struct inode *inode = file_inode(file);
    int dev;

    dev = iminor(inode);

    switch( dev & FMIDI_MINOR_MASK ){
      case FMIDI_MIDI:
        return midi_write( inode, file, buffer, count );
      break;
      case FMIDI_SEQ:
        return towns_seq_write( inode, file, buffer, count );
      break;
      case FMIDI_SEQCTL:
        return -EPERM;
      break;
      case FMIDI_PCM:
        return pcm_write( inode, file, buffer, count );
      break;
      case FMIDI_PCM16:
	return pcm16_write( inode, file, buffer,count);
      break;
      case FMIDI_FM:
        return fmpcm_write( inode, file, buffer, count );
      break;
    }
    return -EPERM;
}

static ssize_t fmmidi_read(struct file * file, char * buffer, size_t count,
			loff_t *ppos)
{
    struct inode *inode = file_inode(file);
    int dev;

    dev = iminor(inode);

    switch( dev & FMIDI_MINOR_MASK ){
      case FMIDI_MIDI:
        return -ENODEV;
      break;
      case FMIDI_SEQ:
        return -ENODEV;
      break;
      case FMIDI_SEQCTL:
        return -EPERM;
      break;
      case FMIDI_PCM:
        return pcm_read( inode, file, buffer, count );
      break;
      case FMIDI_PCM16:
	return pcm16_read( inode, file, buffer, count );
      break;
      case FMIDI_FM:
        return fmpcm_read( inode, file, buffer, count );
      break;
    }
    return -EPERM;
}

static unsigned int fmmidi_select(struct file * file, poll_table * wait)
{
    struct inode *inode = file_inode(file);
    int dev;

    dev = iminor(inode);

    switch (dev & FMIDI_MINOR_MASK){
      case FMIDI_MIDI:
        return -ENODEV;
      case FMIDI_SEQ:
        return -ENODEV;
      case FMIDI_SEQCTL:
        return -EPERM;
      case FMIDI_PCM:
        return pcm_select(file, wait);
      case FMIDI_PCM16:
        return pcm16_select(file, wait);
    }
    return -EPERM;
}

static int fmmidi_mmap (struct file *file, struct vm_area_struct *vma)
{
    struct inode *inode = file_inode(file);
  int dev;

  dev = iminor(inode);

  switch (dev & FMIDI_MINOR_MASK){
  case FMIDI_MIDI:
    return -ENODEV;
  case FMIDI_SEQ:
    return -ENODEV;
  case FMIDI_SEQCTL:
    return -ENODEV;
  case FMIDI_PCM:
    return -ENODEV;
  case FMIDI_PCM16:
    return pcm16_mmap(inode, file, vma);
  }
  return -EPERM;
}

static long fmmidi_ioctl( struct file *file,
			  unsigned int cmd, unsigned long arg )
{
    unsigned int dev = iminor(file_inode(file));

    if( cmd == FMMINIT ){
        if( MID_sysInit() ){
            printk( DEVICE_NAME ":MIDI initializing fail.\n" );
            return -EIO;
        }
        return 0;
    }
    switch( dev & FMIDI_MINOR_MASK ){
      case FMIDI_SEQCTL:
        return towns_seq_ioctl( cmd, arg );
      case FMIDI_PCM:
	return pcm_ioctl(dev, cmd, arg);
      case FMIDI_MIXER:
        return towns_mixer_ioctl(cmd , arg);
      break;
      case FMIDI_PCM16:
	return pcm16_ioctl( dev, cmd , arg);
      case FMIDI_FM:
        return fmpcm_ioctl( cmd, arg );
    }
    return -EPERM;
}


/* Interrupt handler */
static irqreturn_t fmmidi_snd_interrupt(int irq, void *dev_id){

    int stat2;
    int overlap = 0;
    extern void (*pcm_handler)(void);

    stat2 = inb(INT13_REG);
    if( stat2 & 0x08 ){
        /* printk( DEVICE_NAME ": Oops! PCM Interrupt get!\n" ); */
        (*pcm_handler)();
        return IRQ_NONE;
    }else if( !(stat2 & 0x01) ){
        printk( DEVICE_NAME ": Oops! Unknown intr13 get!\n" );
        return IRQ_NONE;
    }

    if (towns_seq_get_status() == PLAYING || towns_seq_get_status() == OPENED)
        overlap += 1;
    if (pcm_get_rec_status())
        overlap += 1;
    if (fmpcm_get_status())
        overlap += 1;

    if (overlap > 1){
        printk( DEVICE_NAME ": Oops! MIDI sequencer and PCM recording "
                            "are used at same time!!\n" );
    }else if( towns_seq_get_status() == PLAYING ){
        fm_timer_a_ack();
        SMF_play_int_func();
    }else if( fmpcm_get_status()){
        fmpcm_int_handler();
    }else{
        while ((stat2=(inb(FM_STAT_CTRL)&3))!=0) {
            if( pcm_get_rec_status() ){
                out_fm(0x27,((stat2)<<4)|4|(stat2));
                pcm_rec_intr();
            }else{
                out_fm(0x27,((stat2)<<4)|(stat2));
            }
        }
    }
    return IRQ_HANDLED;
}

static irqreturn_t fmmidi_mid_interrupt(int irq, void *dev_id)
{
    MID_intr_func();

    return IRQ_HANDLED;
}
static irqreturn_t fmmidi_pcm16_interrupt(int irq, void *dev_id)
{
    int flag;
    unsigned long flags;

    spin_lock_irqsave(&driver_lock, flags);
    flag=inb(PCM16_BANKSW);
    if(flag & 0x10) pcm16_intr();
    spin_unlock_irqrestore(&driver_lock, flags);

    return IRQ_HANDLED;
}

static struct file_operations fmmidi_fops = {
    .read		= fmmidi_read,
    .write		= fmmidi_write,
    .poll		= fmmidi_select,
    .unlocked_ioctl	= fmmidi_ioctl,
    .mmap		= fmmidi_mmap,
    .open		= fmmidi_open,
    .release		= fmmidi_release,
};

static int midi_inst = 1;
static int pcm16_inst;


MODULE_DESCRIPTION("towns sound module");
MODULE_LICENSE("GPL");

static const struct {
    char *name;
    int minor;
} dev_list[] = {
    {"midi", 0}, {"midiB", 1}, /*  {"midiA", 0}, */
    {"seq", 16}, {"seqB", 17}, {"seqctrl", 32}, /* {"seqA", 16}, */
    {"dsp8stereo", 66}, {"audiostereo", 67},
    {"pcm8stereo", 68}, /* {"pcm8stereorec", 68}, */
    {"dsp8mono", 70}, {"audiomono", 71}, {"mixer", 80},
    {"pcm16", 128}, {"pcm16rec", 129}, {"dsp16", 130}, {"fm", 240},
    {NULL, -1}
};

static void __exit cleanup_tsound(void)
{
    int i;

    /* We have nothing to really do here - we know the lists must be
       empty */
    unregister_chrdev(SOUND_MAJOR, DRIVER_NAME);
    for(i = 0; dev_list[i].name; i++) {
	device_destroy(sound_class,
			     MKDEV(SOUND_MAJOR, dev_list[i].minor));
    }
    class_destroy(sound_class);

    free_irq(SOUND_IRQ, NULL);
    if (midi_inst == 1)
	free_irq(FMIDI_IRQ, NULL);
    if (pcm16_inst == 1)
	free_irq(PCM16_IRQ, NULL);
}

static void __init register_tsound_class(void) {
    int i;

    for(i = 0; dev_list[i].name; i++) {
	device_create(sound_class, NULL,
		      MKDEV(SOUND_MAJOR, dev_list[i].minor),
		      NULL, "%s", dev_list[i].name);
    }
}


static int __init init_tsound(void)
{
    if(register_chrdev(SOUND_MAJOR, DRIVER_NAME, &fmmidi_fops)==-1)
	{
	    printk(KERN_ERR DRIVER_NAME ": sound device already in use.\n");
	    return -EBUSY;
	}
    sound_class = class_create(DRIVER_NAME);
    register_tsound_class();

    pcm16_inst=pcm16_init();
    printk(KERN_INFO "FM MIDI Driver v" SOUND_VERSION_STRING " by (Yama)\n" );

    if( request_irq(SOUND_IRQ, fmmidi_snd_interrupt, 0x0, "fm_sound", NULL ) ){
        printk( DRIVER_NAME ":Can't use sound IRQ%d\n", SOUND_IRQ);
        return -EBUSY;
    }

    if( request_irq(FMIDI_IRQ, fmmidi_mid_interrupt, 0x0, "fm_midi", NULL ) ){
        printk( DRIVER_NAME ":Can't use MIDI IRQ%d\n", FMIDI_IRQ);
        midi_inst = 0;
    }
    else if( MID_sysInit() ){
        free_irq(FMIDI_IRQ, NULL);
        midi_inst = 0;
    }

    if(pcm16_inst == 1){
      if( request_irq(PCM16_IRQ, fmmidi_pcm16_interrupt, 0x0, "pcm16", NULL ) ){
        printk( DRIVER_NAME ":Can't use 16bit-PCM IRQ%d\n", PCM16_IRQ);
        pcm16_inst = 0;
      }
    }


    townsSystemMixer.pcm16enable = pcm16_inst;
    towns_seq_init();
    pcm_init();
    fmpcm_init();
    towns_mixer_init();		/* initialize audio mixer */
    outb(0x4F, AUDIO_REG);    /* enable indicater, enable audio output */
    outb(0x03, AUDIO_CTL);    /* enable FM/PCM */

    printk(KERN_INFO DRIVER_NAME ":Electric volume is setup: LINE-IN=max CDDA=max MIC=off" );

    if(pcm16_inst == 1){
        printk(" AD-DA=max.\n");
    } else printk(".\n");

    printk(KERN_INFO DRIVER_NAME ":Driver installed at MAJOR=%d\n", SOUND_MAJOR );

    return 0;
}

module_init(init_tsound);
module_exit(cleanup_tsound);
