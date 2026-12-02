// SPDX-License-Identifier: GPL-2.0-only
/* move from tmouse.h */

#ifndef __PADPORT_H__
#define __PADPORT_H__

/* I/O ports */
#define PADPORT_CTRL_PORT  0x04d6
#define PADPORT1_PORT      0x04d0
#define PADPORT2_PORT      0x04d2

#define PAD_ENABLE     0x0f
#define PAD1_COM       0x10
#define PAD2_COM       0x20
#define IS_PAD         0x3f
#define LEFT_BTN       0x10
#define RIGHT_BTN      0x20
#define TRIG1          0x10
#define TRIG2          0x20

extern int padport_out(int port, int value);
extern int padport_open(int port);
extern int padport_close(int port);
extern int padport_regist(const char *name);
extern int padport_unregist(const char *name);

#include <asm/io.h>

static inline int padport_in(int port)
{
  if(port==0x00) {
    return (inb(PADPORT1_PORT));
  } else {
    return (inb(PADPORT2_PORT));
  }
}

#endif /* __PADPORT_H__ */
