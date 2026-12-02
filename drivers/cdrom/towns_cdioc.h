// SPDX-License-Identifier: GPL-2.0-only
/*
 *  towns_cdioc.h -- TOWNS CD-ROM IOCTL header file
 *    Written by S.Nomura, NIFTY:GBB00111
 */
#ifndef _TOWNS_CDIOC_H
#define _TOWNS_CDIOC_H

struct cd_time {
  u_char minute, second, frame;
};

struct cdda_play {
  struct cd_time start;
  struct cd_time end;
  int count;
};

struct cd_toc {
  int type;
  int s_track, e_track;
  struct cd_time total;
  struct cd_time track[100];
};

struct cd_toc2 {
  int type;
  int s_track, e_track;
  struct cd_time total;
  struct cd_time track[100];
  u_char mode[100];
};

struct cd_subq {
  int playing; /* specify channel# */
  u_char ctladr;
  u_char track;
  u_char index;
  struct cd_time offset; /* from begining of the track */
  u_char reserv3;
  struct cd_time time; /* absolute */
};

#define CDIOCBLOCK              0x40000000

#define CDIOCDOOR		0x4301		/* door control */
# define CDIOCDOOR_UNLOCK	 0x00
# define CDIOCDOOR_LOCK		 0x01
# define CDIOCDOOR_OPEN		 0x02
# define CDIOCDOOR_CLOSE	 0x04
#define CDIOCINFO               0x4302          /* get drive capability info */
# define CDIOCINFO_DOOR          0x0001           /* door ctrl available */

#define	CDIOCPLAY		0x4310		/* play */
#define	CDIOCPAUSE		0x4311		/* pause */
#define	CDIOCRESUME		0x4312		/* resume */
#define	CDIOCSTOP		0x4313		/* stop */
#define CDIOCDELAY              0x4314          /* set stop-delay */

#define	CDIOCTOC		0x4320		/* read TOC */
#define CDIOCSUBQ		0x4321		/* read SUBQ */


#endif /* _TOWNS_CDIOC_H */
