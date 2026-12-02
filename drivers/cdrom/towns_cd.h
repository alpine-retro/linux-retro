// SPDX-License-Identifier: GPL-2.0-only
/*
 *  towns_cd.h -- TOWNS CD-ROM driver header file
 *    Written by S.Nomura, NIFTY:GBB00111
 */
#ifndef _TOWNS_CD_H
#define _TOWNS_CD_H

#define CDDA_IDLE  (0)
#define CDDA_PLAY  (1)
#define CDDA_PAUSE (2)

#define CDROM_IRQ (9)
#define CDROM_DMA (3)

/* Address map */
#define CD_IOLEN  14

#define CD_MCTRL  0x04c0           /* Master Control Reg. (wo) */
# define M_SMIC   0x80              /* Sub MPU IRQ Clear */
# define M_DEIC   0x40              /* DMA End IRQ Clear */
# define M_SRST   0x04              /* Sub MPU Reset */
# define M_SMIM   0x02              /* Sub MPU IRQ Enable */
# define M_DEIM   0x01              /* DMA End IRQ Enable */
#define CD_MSTAT  0x04c0           /* Master Status Reg.  (ro) */
# define M_SIRQ   0x80              /* Sub MPU IRQ */
# define M_DEI    0x40              /* DMA End IRQ */
# define M_STSF   0x20              /* Soft Trans */
# define M_DTSF   0x10              /* DMA Trans */
# define M_SRQ    0x02              /* Status Read Request */
# define M_RDY    0x01              /* Sub MPU Ready */
#define CD_CMD    0x04c2           /* Command Reg. (wo) */
# define CMD_TYPE   0x80
# define CMD_IRQ    0x40
# define CMD_STAT   0x20
 /* play */
# define CDSEEK     0x00
# define MODE2READ  0x01
# define MODE1READ  0x02
# define RAWREAD    0x03
# define CDDAPLAY   0x04
# define TOCREAD    0x05
# define SUBQREAD   0x06
# define CDxxx      0x1f /* ? --> stat = 0x1e */
 /* state */
# define SETSTATE   0x00
# define CDDASET    0x01
#  define CTRL_xxx   0x00 /* ? --> stat=0x08 */
#  define CTRL_DOOR  0x02
#  define CTRL_DELAY 0x07
#  define CTRL_yyy   0x08 /* ? --> stat=0x30, stat=0x31 */
# define CDDASTOP   0x04
# define CDDAPAUSE  0x05
# define CDDAxxx    0x06 /* ? */
# define CDDARESUME 0x07
#define CD_STAT   0x04c2           /* Status Reg. (ro) */
#define CD_PARAM  0x04c4           /* Parameter Reg. (wo) */
#define CD_TRANS  0x04c6
# define DMA_TRANS  0x10
# define SOFT_TRANS 0x08

struct cd_buffer {
  u_int lsn;
  u_char buf[2346];
};

#endif /* _TOWNS_CD_H */
