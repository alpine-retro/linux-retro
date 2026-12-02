// SPDX-License-Identifier: GPL-2.0-only
/*
 * PCM T-E-S-T driver for FM-TOWNS 
 *     Copyright (C) 1993 S.Kouno
 */

#ifndef _LINUX_PCM_H
#define _LINUX_PCM_H

#include <linux/poll.h>

#ifdef __KERNEL__

/*
 * PCM bank buffer size
 */
#define PCM_BANK_SIZE  4096

#define PCM_REC_LOGSIZ  (5)
#define PCM_REC_SIZ  (PAGE_SIZE * (1 << PCM_REC_LOGSIZ))
#endif	/* __KERNEL__ */

/*
 * PCM play mode
 */
#define PCM_MONO     0
#define PCM_STEREO   1

/*
 * PCM bank buffer size
 */
#define PCM_BANK_SIZE  4096

/*
 * PCM FM interrupt
 */
#define PCM_IRQ  13
#define INT13_REG 0x4e9

/*
 * PCM bank memory 
 */
#define PCM_BANK_BASE (0xE2000000 - 0xC0000000)

/*
 * PCM CHANNEL
 */
#define PCM_CHAN_L   0
#define PCM_CHAN_R   1

/* 
 * PCM player registers
 */
#define PCM_ST 0x4f6
#define PCM_FDL 0x4f2
#define PCM_FDH 0x4f3
#define PCM_LSL 0x4f4
#define PCM_LSH 0x4f5
#define PCM_ENV 0x4f0
#define PCM_PAN 0x4f1
#define PCM_CONTROL 0x4f7
#define PCM_ON_OFF 0x4f8
#define PCM_MASK 0x4ea
#define PCM_IF 0x4eb
#define PCM_INT 0x4e9

/* 
 * PCM recorder registers
 */
#define PCM_ADSD 0x4e7
#define PCM_ADSF 0x4e8

/*
 * 16bit PCM registers
 */
#define PCM16_BANKSW	0x510
#define PCM16_STATE	0x511
#define	PCM16_CNT_L	0x512 
#define PCM16_CNT_H	0x513
#define PCM16_DMA_ADD0	0x514
#define PCM16_DMA_ADD1	0x515
#define PCM16_DMA_ADD2	0x516
#define PCM16_DMA_ADD3	0x517
#define PCM16_CLK	0x518
#define	PCM16_MODE	0x519
#define PCM16_SYS	0x51a
#define PCM16_BUFF	0x51b
#define PCM16_REC_PLAY	0x51c
#define	PCM16_RECPEEK	0x51d
#define PCM16_TRIG	0x51d
#define PCM16_LEVEL_L	0x51e
#define PCM16_LEVEL_R	0x51f
#define PCM16_SOFT_H	0x51f
#define PCM16_SOFT_L	0x51e

/*
 * define value 
 */
#define PCM16_EXIST	1
#define PCM16_OPEN	2
#define PCM16_MAPPED    4
#define	PCM16_START	8

#define PCM16_STOP	0
#define PCM16_ATPLAY	1
#define PCM16_NATPLAY	2	
#define PCM16_ATRECORD	3
#define PCM16_NATRECORD	4	
#define PCM16_IRQ5	0x01

/*
 * AUDIO misc.
 */
#define AUDIO_REG 0x4ec
#define AUDIO_CTL 0x4d5

#define VOLUME_1_COM 0x4e1
#define VOLUME_1_DATA 0x4e0
#define VOLUME_2_COM 0x4e3
#define VOLUME_2_DATA 0x4e2

#define VOLUME_ENABLE(ch)  ((ch) | 0x04)
#define VOLUME_DISABLE(ch) (ch)

#define PCM_PLAYING  1
#define PCM_STOP     2

/*
 * FM registers ..... for PCM sampling timer
 */
#define FM_STAT_CTRL 0x4d8
#define FM_DATA 0x4da

/*
 * function prototypes
 */
void pcm_init( void );
int  pcm_open( struct inode *inode, struct file *file);
void pcm_bank_switch(void);
void pcm_rec_intr(void);
int  pcm_get_rec_status(void);

int  pcm_write  (struct inode * inode, struct file * file,
                 const char * buf, int count);
int  pcm_read   (struct inode * inode, struct file * file,
                 char * buf, int count);
int  pcm_lseek  (struct inode * inode, struct file * file,
                 off_t offset, int origin);
int  pcm_open   (struct inode * inode, struct file * file);
void pcm_release(struct inode * inode, struct file * file);
int pcm_ioctl(unsigned int, unsigned int, unsigned long);
int pcm_select(struct file *file,
	       poll_table * wait);

/* 16bit PCM device */
int pcm16_init(void);
int pcm16_open( struct inode *inode, struct file *file);
void pcm16_release( struct inode *inode, struct file *file);
int pcm16_write( struct inode *inode, struct file *file,
		         const char *buffer, int count);
int pcm16_read( struct inode *inode, struct file *file,
		         char *buffer, int count);
int pcm16_ioctl(unsigned int,
		unsigned int cmd, unsigned long arg );
int pcm16_select(struct file *file,
		 poll_table * wait);
int pcm16_mmap(struct inode *inode, struct file *file, struct vm_area_struct *vma);
void pcm16_intr(void);

#endif          /* #ifndef _LINUX_PCM_H */
