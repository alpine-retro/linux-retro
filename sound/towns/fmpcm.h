// SPDX-License-Identifier: GPL-2.0-only
#ifndef _FMPCM_H
#define _FMPCM_H

void fmpcm_init(void);
int  fmpcm_get_status(void);
int  fmpcm_open(struct inode *inode, struct file *file);
int  fmpcm_release(struct inode *inode, struct file *file);
int  fmpcm_read(struct inode *inode, struct file *file,
                char *buffer, int count);
int  fmpcm_write(struct inode *inode, struct file *file,
                 const char *buffer, int count);
int  fmpcm_ioctl(unsigned int cmd, unsigned long arg);
void fmpcm_int_handler(void);

#endif /* _FMPCM_H */
