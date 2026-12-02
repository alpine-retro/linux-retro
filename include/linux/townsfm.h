// SPDX-License-Identifier: GPL-2.0-only
#ifndef _TOWNS_FM_H
#define _TOWNS_FM_H

#include <linux/ioctl.h>

#define FMINIT            (0x01)
#define FMTIMERON         (0x03)
#define FMTIMEROFF        (0x04)
#define FMSETCOUNT        (0x05)
#define FMDECCOUNT        (0x06)
#define FMGETCOUNT        (0x07)
#define FMSLEEP           (0x08)
#define FMADDQUE          (0x09)
#define FMDISCARDQUE      (0x0a)
#define FMGETMC           (0x0b)
#define FMSLEEPMC         (0x0c)
#define FMSYNC            (0x0d)

#define FMSETTIMER        (0x41)
#define FMSETFMREG        (0x42)
#define FMSETPCMREG       (0x43)
#define FMPCMSTART        (0x81)
#define FMPCMSTOP         (0x82)
#define FMPCMCHON         (0x83)
#define FMPCMCHOFF        (0x84)
#define FMPCMSETST        (0x85)
#define FMPCMSETFD        (0x86)
#define FMPCMSETLS        (0x87)
#define FMPCMSETENV       (0x88)
#define FMPCMSETPAN       (0x89)

#define FMIOCINIT         _IO ('F', FMINIT)
#define FMIOCTIMERON      _IO ('F', FMTIMERON)
#define FMIOCTIMEROFF     _IO ('F', FMTIMEROFF)
#define FMIOCSETCOUNT     _IOW('F', FMSETCOUNT, int)
#define FMIOCDECCOUNT     _IOW('F', FMDECCOUNT, int)
#define FMIOCGETCOUNT     _IOR('F', FMGETCOUNT, unsigned int *)
#define FMIOCSLEEP        _IOW('F', FMSLEEP, int)
#define FMIOCADDQUE       _IOW('F', FMADDQUE, unsigned int *)
#define FMIOCDISCARDQUE   _IO ('F', FMDISCARDQUE)
#define FMIOCGETMC        _IOR('F', FMGETMC, unsigned int *)
#define FMIOCSLEEPMC      _IOW('F', FMSLEEPMC, int)
#define FMIOCSYNC         _IO ('F', FMSYNC)

#define FMIOCSETTIMER     _IOW('F', FMSETTIMER, short)    /* 0   0   h   l */
#define FMIOCSETFMREG     _IOW('F', FMSETFMREG, int)      /* 0 num adr dat */
#define FMIOCSETPCMREG    _IOW('F', FMSETPCMREG, short)   /* 0   0 adr dat */
#define FMIOCPCMSTART     _IO('F', FMPCMSTART)
#define FMIOCPCMSTOP      _IO('F', FMPCMSTOP)
#define FMIOCPCMCHON      _IOW('F', FMPCMCHON, int)       /* 0  ch   0   0 */
#define FMIOCPCMCHOFF     _IOW('F', FMPCMCHOFF, int)      /* 0  ch   0   0 */
#define FMIOCPCMSETST     _IOW('F', FMPCMSETST, int)      /* 0  ch   0  st */
#define FMIOCPCMSETFD     _IOW('F', FMPCMSETFD, int)      /* 0  ch fdh fdl */
#define FMIOCPCMSETLS     _IOW('F', FMPCMSETLS, int)      /* 0  ch lsh lsl */
#define FMIOCPCMSETENV    _IOW('F', FMPCMSETENV, int)     /* 0  ch   0 env */
#define FMIOCPCMSETPAN    _IOW('F', FMPCMSETPAN, int)     /* 0  ch   0 pan */

#define FMIOCTEST1        _IOW('F', 0x30, char)
#define FMIOCTEST2        _IOW('F', 0x31, char)

#define FMQSETTIMER(d)     ((FMSETTIMER<<24) | (d))
#define FMQSETFMREG(n,a,d) ((FMSETFMREG<<24) | ((n)<<16) | ((a)<<8) | (d))
#define FMQSETPCMREG(a,d)  ((FMSETPCMREG<<24) | ((a)<<8) | (d))
#define FMQPCMSTART        ((FMPCMSTART<<24))
#define FMQPCMSTOP         ((FMPCMSTOP<<24))
#define FMQPCMCHON(c)      ((FMPCMCHON<<24) | ((c)<<16))
#define FMQPCMCHOFF(c)     ((FMPCMCHOFF<<24) | ((c)<<16))
#define FMQPCMSETST(c,d)   ((FMPCMSETST<<24) | ((c)<<16) | (d))
#define FMQPCMSETFD(c,d)   ((FMPCMSETFD<<24) | ((c)<<16) | (d))
#define FMQPCMSETLS(c,d)   ((FMPCMSETLS<<24) | ((c)<<16) | (d))
#define FMQPCMSETENV(c,d)  ((FMPCMSETENV<<24) | ((c)<<16) | (d))
#define FMQPCMSETPAN(c,d)  ((FMPCMSETPAN<<24) | ((c)<<16) | (d))

#endif /* _TOWNS_FM_H */
