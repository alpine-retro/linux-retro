// SPDX-License-Identifier: GPL-2.0-only
/*
 * TOWNS Wireless Commander
 *   Written by M.Murakami
 */

#ifndef _LINUX_RMC_H
#define _LINUX_RMC_H

#include <linux/ioctl.h>

#define RMC_MAXLEARNING 1024

struct rmc_struct {
    unsigned long size;
    unsigned char data[RMC_MAXLEARNING];
};

#define RMCIOCBATTERY   _IOR('r', 0, int)
#define RMCIOCPRESET    _IOW('r', 1, int)
#define RMCIOCGLEARNING _IOR('r', 2, struct rmc_struct)
#define RMCIOCSLEARNING _IOW('r', 2, struct rmc_struct)
#define RMCIOCGZAULS    _IOR('r', 3, int)
#define RMCIOCSZAULS    _IOW('r', 3, int)
#define RMCIOCGTIMEOUT  _IOR('r', 4, long)
#define RMCIOCSTIMEOUT  _IOW('r', 4, long)
#define RMCIOCCUTNOISE  _IOWR('r', 5, struct rmc_struct)
#define RMCIOCRFLUSH    _IO('r', 6)
#define RMCIOCWFLUSH    _IO('r', 7)

#define RMC_ERR_CONNECT  1
#define RMC_ERR_BADCMD   2
#define RMC_ERR_PARITY   3
#define RMC_ERR_UNDERRUN 4
#define RMC_ERR_OVERRUN  5
#define RMC_ERR_OVERFLOW 6
#define RMC_ERR_TIMEOUT  7

/* preset code */
/** maker definition **/
#define RMC_VICTOR	(0x00<<8)
#define RMC_SANYO	(0x10<<8)
#define RMC_SHARP	(0x20<<8)
#define	RMC_FUJITSU	(0x30<<8)
#define RMC_SONY	(0x40<<8)
#define RMC_TOSHIBA	(0x50<<8)
#define	RMC_NEC		(0x60<<8)
#define RMC_HITACHI	(0x70<<8)
#define RMC_MATUSHITA	(0x80<<8)
#define RMC_MITUBISHI	(0x90<<8)

#define RMC_TV1		(0x00<<8)
#define RMC_TV2		(0x01<<8)
#define RMC_TV3		(0x02<<8)
#define RMC_VTR1	(0x08<<8)
#define RMC_VTR2	(0x09<<8)
#define RMC_VTR3	(0x0a<<8)
#define RMC_VTR4	(0x0b<<8)

/** function definition **/
/*** TV ***/
#define RMC_TV_POWER	0x00
#define RMC_TV_CH_UP	0x01
#define RMC_TV_CH_DOWN	0x02
#define RMC_TV_VOL_UP	0x03
#define RMC_TV_VOL_DOWN	0x04
#define RMC_TV_LINE	0x05
/*** VTR ***/
#define RMC_VTR_POWER	0x10
#define RMC_VTR_REW	0x11
#define RMC_VTR_PLAY	0x12
#define RMC_VTR_FF	0x13
#define RMC_VTR_REC	0x14
#define RMC_VTR_STOP	0x15
#define RMC_VTR_PAUSE	0x16
#define RMC_VTR_CH_UP	0x17
#define RMC_VTR_CH_DOWN	0x18
#define RMC_VTR_LINE	0x19


#endif /* _LINUX_RMC_H */
