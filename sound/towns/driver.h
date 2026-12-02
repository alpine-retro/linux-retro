// SPDX-License-Identifier: GPL-2.0-only
/********************************

   FM-TOWNS midi device driver
                Written by (yama)

*********************************/

/* For driver status */
#define UNAVAILABLE 0	/* Driver isn't initialized yet. */
#define INITIALIZED 1	/* Initialized, not opened yet. */
#define OPENED      2	/* already opend.(Under using.) */
#define PLAYING     3	/* under playback */
    
/* MIDI device */
int  midi_open( struct inode *inode, struct file *file);
void midi_release(void);
int  midi_write( struct inode *inode, struct file *file,
                         const char *buffer, int count );
/* Usefull wait routine.(Thanks for CD driver by S.Nomura) */
void snd_io_wait( void );
