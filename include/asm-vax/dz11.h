#ifndef _VAX_DZ11_H_
#define _VAX_DZ11_H_

/*
 * $Id$
 *
 * Copyright 2000, Kenn Humborg <kenn@linux.ie>
 *
 * Definitions for DZ11-compatible RS232 I/O chips.  If all this
 * works, this will obsolete all the DC7085 stuff.
 * 
 * Jan 2001 atp -  updated to 2.4. 
 *
 * Reference:  DZQ11 Asynchronous Multiplexer Users Guide
 *             EK-DZQ11-UG-002
 *             August 1997
 *
 */

#include <linux/types.h>
#include <linux/serial.h>
#include <linux/serialP.h>

struct dz11_regs {
	u_short csr;           /* READ/WRITE: Control & status register */
	u_short padding1;
	union {
		u_short rbuf;  /* READ ONLY:  receiver buffer */
		u_short lpr;   /* WRITE ONLY: line parameter register */
	} rbuf_lpr;
	u_short padding2;
	ushort tcr;            /* READ/WRITE: transmitter control register */
	u_short padding3;
	union {
		u_short msr;   /* READ ONLY:  modem status register */
		u_short tdr;   /* WRITE ONLY: transmit data register */
	} msr_tdr;
	u_short padding4;
};

/* This gets set to non-NULL once the I/O page has been mapped */
extern volatile struct dz11_regs *dz11_addr;

/* Definitions of bits in CSR */
#define DZ11_CSR_MAINT  0x0008   /* read/write */
#define DZ11_CSR_CLR    0x0010   /* read/write */
#define DZ11_CSR_MSE    0x0020   /* read/write */
#define DZ11_CSR_RIE    0x0040   /* read/write */
#define DZ11_CSR_RDONE  0x0080   /* read only */
#define DZ11_CSR_TLINEA 0x0100   /* read only */
#define DZ11_CSR_TLINEB 0x0200   /* read only */
#define DZ11_CSR_SAE    0x1000   /* read/write */
#define DZ11_CSR_SA     0x2000   /* read only */
#define DZ11_CSR_TIE    0x4000   /* read/write */
#define DZ11_CSR_TRDY   0x8000   /* read only */

/* Definitions of bits in RBUF - all bits read only */
#define DZ11_RBUF_DATA_MASK 0x00ff
#define DZ11_RBUF_RXLINEA   0x0100
#define DZ11_RBUF_RXLINEB   0x0200
#define DZ11_RBUF_PARERR    0x1000
#define DZ11_RBUF_FRAMERR   0x2000
#define DZ11_RBUF_OVRNERR   0x4000
#define DZ11_RBUF_DATAVALID 0x8000

/* Definitions of bits in LPR - all bits write only */
#define DZ11_LPR_LINEA      0x0001
#define DZ11_LPR_LINEB      0x0002
#define DZ11_LPR_CHARLGTHA  0x0008
#define DZ11_LPR_CHARLGTHB  0x0010
#define DZ11_LPR_STOPCODE   0x0020
#define DZ11_LPR_PARENAB    0x0040
#define DZ11_LPR_ODDPAR     0x0080
#define DZ11_LPR_SPEEDCODEA 0x0100
#define DZ11_LPR_SPEEDCODEB 0x0200
#define DZ11_LPR_SPEEDCODEC 0x0400
#define DZ11_LPR_SPEEDCODED 0x0800
#define DZ11_LPR_RXENAB     0x1000

/* Line number definitions for LPR register */
#define DZ11_LPR_LINE0  0
#define DZ11_LPR_LINE1  1
#define DZ11_LPR_LINE2  2
#define DZ11_LPR_LINE3  3

/* Char length definitions for LPR register */
#define DZ11_CHARLGTH_5  0x0000
#define DZ11_CHARLGTH_6  0x0008
#define DZ11_CHARLGTH_7  0x0010
#define DZ11_CHARLGTH_8  0x0018

/* Speed code definitions for LPR register */
#define DZ11_SPEED_50     0x0000
#define DZ11_SPEED_75     0x0100
#define DZ11_SPEED_110    0x0200
#define DZ11_SPEED_134_5  0x0300
#define DZ11_SPEED_150    0x0400
#define DZ11_SPEED_300    0x0500
#define DZ11_SPEED_600    0x0600
#define DZ11_SPEED_1200   0x0700
#define DZ11_SPEED_1800   0x0800
#define DZ11_SPEED_2000   0x0900
#define DZ11_SPEED_2400   0x0a00
#define DZ11_SPEED_3600   0x0b00
#define DZ11_SPEED_4800   0x0c00
#define DZ11_SPEED_7200   0x0d00
#define DZ11_SPEED_9600   0x0e00
#define DZ11_SPEED_19800  0x0f00

/* Definitions of bits in TCR - all bits read/write */
#define DZ11_TCR_LINEENAB0  0x0001
#define DZ11_TCR_LINEENAB1  0x0002
#define DZ11_TCR_LINEENAB2  0x0004
#define DZ11_TCR_LINEENAB3  0x0008
#define DZ11_TCR_DTR0       0x0100
#define DZ11_TCR_DTR1       0x0200
#define DZ11_TCR_DTR2       0x0400
#define DZ11_TCR_DTR3       0x0800

/* Definitions of bits in MSR - all bits read only */
#define DZ11_MSR_RI0  0x0001
#define DZ11_MSR_RI1  0x0002
#define DZ11_MSR_RI2  0x0004
#define DZ11_MSR_RI3  0x0008
#define DZ11_MSR_CD0  0x0100
#define DZ11_MSR_CD1  0x0200
#define DZ11_MSR_CD2  0x0400
#define DZ11_MSR_CD3  0x0800

/* Definitions of bits in TDR - all bits write only */
#define DZ11_TDR_DATA_MASK 0x00ff
#define DZ11_TDR_BRK0      0x0100
#define DZ11_TDR_BRK1      0x0200
#define DZ11_TDR_BRK2      0x0400
#define DZ11_TDR_BRK3      0x0800


#endif /* _VAX_DZ11_H_ */
