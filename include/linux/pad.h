// SPDX-License-Identifier: GPL-2.0-only
/*
 * TOWNS PAD
 *    By S.Nomura
 *    support analog joy stick by kwmt
 */
#ifndef __PAD_H__
#define __PAD_H__

#include <linux/ioctl.h>

#ifndef TRUE
# define TRUE (1)
# define FALSE (0)
#endif

#define PAD_DEV_MASK    0x07
#define PAD_MODE_MASK   0x38
#define PAD_TYPE_MASK   0xc0
#define PAD_MODE_SHIFT  3
#define PAD_TYPE_SHIFT  6
  /* modes */
#define PAD_NORMAL      0
#define PAD_MARTY       1
#define PAD_6BUTTON     2
#define PAD_AJOY        3

/* type #0 */
struct pad_event {
  unsigned long buttons;
};

/* type #1 */
struct ajoy_event {
  unsigned long buttons;
  unsigned char sticks[4];
};

struct ajoy_param {
  unsigned char nosens[4];
  unsigned char center[4];
};

#define PAD_MAXCMDLEN 2
struct pad_command{
  int len;
  u_char cmd[PAD_MAXCMDLEN*2];
};
struct pad_redirect{
  int key;
  struct pad_command cmd;
};

#define PAD_FWD    0x0001
#define PAD_BACK   0x0002
#define PAD_LEFT   0x0004
#define PAD_RIGHT  0x0008
#define PAD_A	   0x0010
#define PAD_B	   0x0020
#define PAD_RUN    0x0040
#define PAD_SEL    0x0080
#define PAD_Z	   0x0100
#define PAD_Y	   0x0200
#define PAD_X	   0x0400
#define PAD_C	   0x0800
/* Analog Joy Stick */
#define PAD_D      0x0400
#define PAD_B1     0x1000
#define PAD_A1     0x2000
#define PAD_B0     0x4000
#define PAD_A0     0x8000
#define PAD_E1   0x010000
#define PAD_E2   0x020000
/* device using ajoy_event.sticks[3] */
#define PAD_XLO  0x040000
#define PAD_XHI  0x080000
/* device using last 4 bits */
#define PAD_K    0x100000
#define PAD_J    0x200000
#define PAD_I    0x400000
#define PAD_H    0x800000
/* Marty PAD */
#define PAD_ZOOM   0x0100
/* XPD-1LR for LibbleRabble */
#define PAD_XFWD   0x0100
#define PAD_XBACK  0x0200
#define PAD_XLEFT  0x0400
#define PAD_XRIGHT 0x0800

#define PADIOCGETRATE	_IOR('j', 0, int)
#define PADIOCSETRATE	_IOW('j', 0, int)
#define PADIOCGETOVF	_IOR('j', 1, int)
#define PADIOCSETOVF	_IOW('j', 1, int)
#define PADIOCGETAJPAR	_IOR('j', 2, struct ajoy_param)
#define PADIOCSETAJPAR	_IOW('j', 2, struct ajoy_param)
#define PADIOCGETAJTMOT	_IOR('j', 3, int)
#define PADIOCSETAJTMOT	_IOW('j', 3, int)
#define PADIOCLASTBTN   _IOR('j', 4, unsigned long)
#define PADIOCLASTSTICK _IOR('j', 5, unsigned long)
#define PADIOCGETCMD    _IOR('j', 6, struct pad_redirect)
#define PADIOCSETCMD    _IOW('j', 6, struct pad_redirect)

#ifdef __KERNEL__

#define PAD_QUE_SIZE 50

struct pad_status {
  int active;
  int port;
  int trig, com, mode;
  unsigned long button, last_button;
  struct inode *inode;
  long last_sticks;
  struct ajoy_param param;

  /* redirect key command */
  struct pad_command redirect[24];

  /* Queue */
  wait_queue_head_t proc;
  struct ajoy_event ev[PAD_QUE_SIZE];
  struct ajoy_event *put, *get, *limit;
  int count, ovf;
  int n_timeout;
};

 /* control */
#define PAD1_TRIG      0x03
#define PAD1_COM       0x10
#define PAD2_TRIG      0x0c
#define PAD2_COM       0x20
 /* value */
#define _PAD_FWD       0x01
#define _PAD_BACK      0x02
#define _PAD_LEFT      0x04
#define _PAD_RIGHT     0x08
#define _PAD_A         0x10
#define _PAD_B         0x20
#define _PAD_COM       0x40

#define _AJOY_XACK     0x20
#define _AJOY_XHL      0x10
#define _AJOY_A        0x08
#define _AJOY_B        0x04
#define _AJOY_C        0x02
#define _AJOY_D        0x01
#define _AJOY_E1       0x08
#define _AJOY_E2       0x04
#define _AJOY_RUN      0x02
#define _AJOY_SEL      0x01

#define _PAD_MASK      0x0f
#define _PAD_CXYZ_SHIFT   8
#define _AJOY_AABB_SHIFT 12
#define _AJOY_HIJK_SHIFT 20
#define _AJOY_HI_SHIFT    4

#define _OFFSET_ABCD      0
#define _OFFSET_E12RUNSEL 1
#define _OFFSET_HI        2
#define _OFFSET_LO        6
#define _OFFSET_AABB     10
#define _OFFSET_HIJK     11

#endif /* __KERNEL__ */

#endif /* __PAD_H__ */
