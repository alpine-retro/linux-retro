// SPDX-License-Identifier: GPL-2.0-only
#define DEVICE_NAME "fmmidi"

/* Device no. */
#include <linux/major.h>
#define FMIDI_MAJOR  SOUND_MAJOR
#define FMIDI_MINOR_MASK 0xF0
#define FMIDI_MIDI   0
#define FMIDI_SEQ    16
#define FMIDI_SEQCTL 32
#define FMIDI_PCM    64
#define FMIDI_MIXER  80
#define FMIDI_PCM16  128
#define FMIDI_FM     240
#define FMIDI_IRQ   4
#define SOUND_IRQ   13
#define	PCM16_IRQ   5

/* define ioctl request */
#define FMMINIT  _IO  ( 'm', 127 )       /* re-initialize driver */
/*   For sequencer control */
#define FMMSTOP  _IO  ( 'm',   0 )       /* stop playback */
#define FMMPMODE _IOWR( 'm',   1, int )  /* Don't use! only debuging */
#define FMMIMODE _IOWR( 'm',   2, int )  /* Don't use! only debuging */

/* 16bit PCM ioctl request */
#define PCM16_CTL_RATE        _IO ( 'm',32)
#define PCM16_CTL_STMONO      _IO ( 'm',34)
#define PCM16_CTL_SNDWAV      _IO ( 'm',35)
#define PCM16_CTL_TRNSLEVEL   _IO ( 'm',36)
#define PCM16_CTL_BITS        _IO ( 'm',37)

/*
 *  16bit PCM define value
 */
#define PCM16_RATE48K   0x00       /* 48.0000KHz */
#define PCM16_RATE44K   0x01       /* 44.1000KHz */
#define PCM16_RATE32K   0x02       /* 32.0000KHz */
#define PCM16_RATE22K   0x03       /* 22.0500KHz */
#define PCM16_RATE19K   0x04       /* 19.2000KHz */
#define PCM16_RATE16K   0x05       /* 16.0000KHz */
#define PCM16_RATE11K   0x06       /* 11.0250KHz */
#define PCM16_RATE9K    0x07       /*  9.6000KHz */
#define PCM16_RATE8K    0x08       /*  9.0000KHz */
#define PCM16_RATE5K    0x09       /*  5.0000KHz */
#define PCM16_RATE24K   0x0a       /* 24.0000KHz */
#define PCM16_RATE12K   0x0b       /* 12.0000KHz */

#define PCM16_MONO      0       
#define PCM16_STEREO    1
#define PCM16_WAV       0
#define PCM16_SND       1
#define PCM16_8BITS     0
#define PCM16_16BITS    1




