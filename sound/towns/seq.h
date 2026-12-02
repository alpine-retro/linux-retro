// SPDX-License-Identifier: GPL-2.0-only
int  get_rb_byte(void);
int  read_fromrb( u_char *buf, u_long n );
void towns_seq_interrupt_func(void);
int  towns_seq_get_status(void);
    
/* Sequencer device */
void towns_seq_init( void );
int  towns_seq_open( struct inode *inode, struct file *file);
void towns_seq_release( struct inode *inode, struct file *file);
int  towns_seq_write( struct inode *inode, struct file *file,
                         const char *buffer, int count );
int  towns_seq_ioctl( unsigned int cmd, unsigned long arg );
