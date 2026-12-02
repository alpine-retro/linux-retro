// SPDX-License-Identifier: GPL-2.0-only
#ifndef _FMKYB_EXTDEV_H_
#define _FMKYB_EXTDEV_H_

#define RMOUSE_ID 16

int fmkyb_add_driver(int id, void *);
int fmkyb_del_driver(int id);
int fmkyb_extdev_init(void);
int fmkyb_extdev(unsigned char);

#endif
