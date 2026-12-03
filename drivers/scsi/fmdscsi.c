// SPDX-License-Identifier: GPL-2.0-only
/*
 *  fmdscsi.c	FM-TOWNS DMA SCSI Driver
 *
 *  Copyright (C) 1992		TECO (TOWNS version patch) from fmscsi.c
 *  Copyright (C) 1993	K.Fukuchi
 *	rewrite for linux v0.99p6 scsi structure & FM DMA transfer
 *	based on fmscsi.c & seagate.c & fdomain.c
 *  Copyright (C) 1994  A.Ito
 *      rewrite for queue command driving.
 *  Copyright (C) 1994	K.Fukuchi for queue_command full support
 *
 *  1995/07/12 modified by M.Murakami mah02663@niftyserve.or.jp
 *	changed restore_flags() to sti() in fm_scsi_queue_command().
 *  1998/03/02 modified by T.Shinagawa gfd04031@niftyserve.or.jp
 *	modified to use 1byte DMA when not word-align.
 *
 */

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/string.h>
#include <linux/sched.h>
#include <linux/proc_fs.h>
#include <linux/interrupt.h>
#include <linux/version.h>
#include <linux/major.h>
#include <linux/blkdev.h>
#include <linux/workqueue.h>
#include <linux/stat.h>
#include <linux/module.h>
#include <asm/dma.h>
#define extern
#include <asm/io.h>
#undef extern

#include <scsi/scsi.h>
#include <scsi/scsi_cmnd.h>
#include <scsi/scsi_dbg.h>
#include <scsi/scsi_device.h>
#include <scsi/scsi_eh.h>
#include <scsi/scsi_host.h>

#ifndef RESERVE_6
#define RESERVE_6 0x16
#endif

#undef DEBUG

#ifdef DEBUG
#define DBG(x) x
#else
#define DBG(x)
#endif

#ifdef CONFIG_SCSI_FM_DEMAND
# define DEMAND_READ     /* DISK READ : use DMAC in demand mode */
# define DEMAND_WRITE    /* DISK WRITE: use DMAC in demand mode */
#endif
#ifdef CONFIG_SCSI_FM_SORT
# define LBA_SORT       /* DISK access scheduling: sector# sorting */
# define LBA_SORT_AGING 100 /* 1000ms */
#endif

#define FM_SCSI_NEW_EH
#define FM_SCSI_SR_SIZE 2048
#define DO_FM_AUTOSENSE
#undef DO_FM_WAIT

#undef PROF_SORT
#undef PROFILE

#ifndef NULL
        #define NULL 0
#endif
#define FM_SCSI_MAILBOXES	32
#define FM_SCSI_HOST_ID		7
#define FM_SCSI_SCATTER		1
#define FM_SCSI_CMD_PER_LUN	8

/*      defining PARITY causes parity data to be checked                */
#define PARITY

/*      defining ARBITRATE causes the arbitration sequence to be used.
        And speed to drop by a factor of ten.                           */
#undef ARBITRATE

/*	CONTROL defines		*/
#define CMD_RST 		0x01
#define CMD_DMAE		0x02
#define CMD_SEL 		0x04
#define CMD_WRD 		0x08
#define CMD_ATTN		0x10
#define CMD_RMSK		0x20
#define CMD_IMSK		0x40
#define CMD_WEN			0x80

/* WEN */
#define BASE_CMD        (CMD_WEN | CMD_IMSK | CMD_DMAE)

/*	STATUS			*/
#define STAT_PARITY		0x01
#define STAT_INT		0x02
#define STAT_EX			0x04
#define STAT_BSY		0x08
#define STAT_CD			0x10
#define STAT_MSG		0x20
#define STAT_IO			0x40
#define STAT_REQ		0x80

/*      REQUESTS                */
#define REQ_MASK   (STAT_REQ | STAT_CD |  STAT_IO | STAT_MSG)
#define REQ_DATAOUT STAT_REQ
#define REQ_DATAIN (STAT_REQ | STAT_IO)
#define REQ_CMDOUT (STAT_REQ | STAT_CD)
#define REQ_STATIN (STAT_REQ | STAT_CD | STAT_IO)
#define REQ_MSGOUT (STAT_REQ | STAT_MSG | STAT_CD)
#define REQ_MSGIN  (STAT_REQ | STAT_MSG | STAT_CD | STAT_IO)

/* Original linux SCSI status codes */
#define CHECK_CONDITION      0x01
#define COMMAND_TERMINATED   0x11


extern volatile int fm_scsi_timeout;

/*      Debugging code          */
#define PHASE_BUS_FREE    1
#define PHASE_ARBITRATION 2
#define PHASE_SELECTION   4
#define PHASE_DATAIN      8
#define PHASE_DATAOUT  0x10
#define PHASE_CMDOUT   0x20
#define PHASE_MSGIN    0x40
#define PHASE_MSGOUT   0x80
#define PHASE_STATUSIN 0x100
#define PHASE_ETC (PHASE_DATAIN | PHASE_DATA_OUT | PHASE_CMDOUT | PHASE_MSGIN | PHASE_MSGOUT | PHASE_STATUSIN)
#define PRINT_COMMAND  0x200
#define PHASE_EXIT     0x400

/*      Control options - these are timeouts specified in .01 seconds.  */
#define SCSI_BUS_FREE_DELAY    125      /* 1.25 sec */
				/* edit by CMX */
#define SCSI_SELECTION_DELAY   200      /* 2.00 sec */
				/* edit by CMX */

#define SCSI_PRE_SELECTION_DELAY_LOOP	100

#define SCSI_DECHAINING_LOOP 80000
#define SCSI_DECHAINING_JIFFIES	1	/* .01 sec */

#define SCSI_DONE_LOOP 40000
#define SCSI_DONE_JIFFIES	1

/*      control register write, status register read.   256 bytes in length.
        Read is status of SCSI BUS, as per STAT masks.                  */
#define SCSI_CR_SR      0xc32

/*      data register, read write 256 bytes in length. */
#define SCSI_DR         0xc30

#define FM_SCSI_IRQ     8
#define FM_SCSI_CH      1


typedef struct scb {
    struct scsi_cmnd *SCpnt;             /* Scsi_Cmnd using this SCB */
    struct scb *next;             /* for lists of scbs */
#ifdef LBA_SORT
    struct scb *prev;
    u_int lba, next_lba;
    u_int type; /* 0:isn't rw, 1:6byte, 2:10byte */
    u_long stamp;
#endif /* LBA_SORT */
} Scb;

static struct scsi_cmnd *curSC = NULL;
enum { non_queueing   = 0x01,
       in_arbitration = 0x02,
       in_selection   = 0x04,
       in_other       = 0x08,
       disconnect     = 0x10,
       aborted        = 0x20,
       sent_ident     = 0x40,
     };

static Scb scbs[FM_SCSI_MAILBOXES];
static Scb *scbnext = NULL;
static Scb *scblast = NULL;
static Scb *scbfree = NULL;

/* set if arbitration has finished and we are in some command phase. */
static volatile int command_len;
static volatile int linked_flag;
static volatile int in_command;
static volatile int fm_done_flag;

static int scsi_cr = 0;

#ifdef DO_FM_AUTOSENSE
static int in_sense = 0;
static struct scsi_cmnd *saveSC;
static struct scsi_cmnd *senseSC;
static u8 *sense_buffer;
//, *sense_cmd;
#endif /* DO_FM_AUTOSENSE */

static DEFINE_SPINLOCK(fmdscsi_lock);

/* In theory, we have a nice auto detect routine - but this overides it. */
#define RETCODE(ptr,res) {\
	struct fmdscsi_cmd_priv *fmscp = fmdscsi_priv(ptr);\
	ptr->result=(((res) << 16) | (fmscp->Message << 8) | fmscp->Status);\
	}
#define STATUS (inb_p(SCSI_CR_SR))
#define CONTROL(data) outb_p(data | scsi_cr,SCSI_CR_SR)
#define DATA_IN (inb_p(SCSI_DR))
#define DATA_OUT(data) outb_p(data,SCSI_DR)

#ifdef PROFILE
static int dma_elaps1 = -1, dma_elaps2 = -1, cmd_elaps = -1, data_elaps = -1;
static int cmd_elaps2 = -1;
static int statin_cnt = 0, msgin_cnt = 0, cmdout_cnt = 0;
static int prof_rw = -1, prof_count, prof_LBA, prof_size;
#endif /* PROFILE */
#ifdef PROF_SORT
static int sort_cnt = 0,  sort_cnt_d = 0, sort_cnt2 = 0, sort_cnt2_d = 0;
#endif /* PROF_SORT */
#if defined(LBA_SORT) || defined(PROFILE)
#define LBA6(x) ((((x)->cmnd[1]&0xf)<<16)|((x)->cmnd[2]<<8)|((x)->cmnd[3]))
#define RWSIZE6(x) ((x)->cmnd[4])
#define LBA10(x) (((x)->cmnd[2]<<24)|((x)->cmnd[3]<<16)|((x)->cmnd[4]<<8)|((x)->cmnd[5]))
#define RWSIZE10(x) (((x)->cmnd[7]<<8)|((x)->cmnd[8]))
#endif /* LBA_SORT || PROFILE */

static DECLARE_WORK(fmdscsi_work, NULL);

struct fmdscsi_cmd_priv {
    char *ptr;
    int this_residual;
    struct scatterlist *buffer;
    int buffers_residual;
    int Status;
    int Message;
    int have_data_in;
    int sent_command;
    int phase;
    char *dma_ptr;
    char *bounce_alloc[2];
    char *copy_dst;
    int copy_len;
};

static struct fmdscsi_cmd_priv *fmdscsi_priv(struct scsi_cmnd *cmd)
{
    return scsi_cmd_priv(cmd);
}

static void fm_scsi_dma_reset(struct fmdscsi_cmd_priv *fmscp)
{
    fmscp->dma_ptr = NULL;
    fmscp->bounce_alloc[0] = NULL;
    fmscp->bounce_alloc[1] = NULL;
    fmscp->copy_dst = NULL;
    fmscp->copy_len = 0;
}

/* The bounce buffers must stay alive until the DMA has actually finished,
 * which is only known when the target enters the status phase. */
static void fm_scsi_dma_finish(struct fmdscsi_cmd_priv *fmscp)
{
    if (fmscp->copy_dst && fmscp->dma_ptr != fmscp->copy_dst)
	memcpy(fmscp->copy_dst, fmscp->dma_ptr, fmscp->copy_len);
    kfree(fmscp->bounce_alloc[0]);
    kfree(fmscp->bounce_alloc[1]);
    fm_scsi_dma_reset(fmscp);
}

/*****************************************************************************/
static inline Scb *alloc_scb(void)
{
    Scb *scb;
    unsigned long flags;

    spin_lock_irqsave(&fmdscsi_lock, flags);
    if (scbfree == NULL)  {
        panic("FM SCSI: can't allocate free SCB.\n");
	spin_unlock_irqrestore(&fmdscsi_lock, flags);
	return NULL;
    }
    scb = scbfree;  scbfree = scb->next;
    memset(scb, 0, sizeof(Scb));  scb->next = NULL;
    spin_unlock_irqrestore(&fmdscsi_lock, flags);
    return scb;
}

/*****************************************************************************/
static inline void free_scb( Scb *scb )
{
    unsigned long flags;

    spin_lock_irqsave(&fmdscsi_lock, flags);
    memset(scb, 0, sizeof(Scb));
    scb->next = scbfree;  scbfree = scb;
    spin_unlock_irqrestore(&fmdscsi_lock, flags);
}

/*****************************************************************************/
static inline void init_scbs(void)
{
    int i;
    unsigned long flags;

    spin_lock_irqsave(&fmdscsi_lock, flags);
    scbfree = &(scbs[0]);
    for (i = 0;  i < FM_SCSI_MAILBOXES-1;  i++)  scbs[i].next = &(scbs[i+1]);
    scbs[FM_SCSI_MAILBOXES-1].next = NULL;
    spin_unlock_irqrestore(&fmdscsi_lock, flags);
}

/*****************************************************************************/
static inline void enq_scb( Scb *scb )
{
    unsigned long flags;
#ifdef LBA_SORT
    int type;
    u_int lba=0, next_lba=0;
    struct scsi_device *dev;
    Scb *p;
    u_long t;
#endif /* LBA_SORT */

    spin_lock_irqsave(&fmdscsi_lock, flags);
#ifdef LBA_SORT
    scb->stamp = t = jiffies;
    switch (scb->SCpnt->cmnd[0]){
    case READ_6: case WRITE_6:
	type = 1;
	scb->lba = lba = LBA6(scb->SCpnt);
	scb->next_lba = next_lba = lba + RWSIZE6(scb->SCpnt);
	break;
    case READ_10: case WRITE_10:
	type = 2;
	scb->lba = lba = LBA10(scb->SCpnt);
	scb->next_lba = next_lba = lba + RWSIZE10(scb->SCpnt);
	break;
    default:
	type = 0;
    }
    if ((scb->type = type) != 0){
	dev = scb->SCpnt->device;
	/* search */
	t -= LBA_SORT_AGING;
	for (p = scblast; p != NULL; p = p->prev){
	    if (p->stamp < t)
		break;
	    if (p->SCpnt->device != dev)
		continue;
	    if (p->type == 0)
		break;
	    if (p->lba < next_lba  &&  p->next_lba > lba) /* overlap */
		break;
	    if (p->lba <= lba) /* found */
		break;
	}
	if (p){
	    if (p->type != 0){
		/* insert at next of p */
		scb->prev = p;
		if ((scb->next = p->next) == NULL) /* tail */
		    scblast = scb;
		else {
		    p->next->prev = scb;
#ifdef PROF_SORT
		    sort_cnt++;
#endif
		}
		p->next = scb;
		spin_unlock_irqrestore(&fmdscsi_lock, flags);
		return;
	    }
	} else if (curSC  &&  curSC->device == dev
		   && (((curSC->cmnd[0] == READ_6 || curSC->cmnd[0] == WRITE_6)
			&&  LBA6(curSC) <= lba)
		       || ((curSC->cmnd[0] == READ_10 || curSC->cmnd[0] == WRITE_10)
			   &&  LBA10(curSC) <= lba))){
	    /* insert at head */
	    if ((scb->next = scbnext) == NULL) /* tail */
		scblast = scb;
	    else {
		scbnext->prev = scb;
#ifdef PROF_SORT
		sort_cnt2++;
#endif
	    }
	    scbnext = scb;
	    spin_unlock_irqrestore(&fmdscsi_lock, flags);
	    return;
	}
    }
    /* insert at tail */
    if ((scb->prev = scblast) == NULL) /* head */
	scbnext = scb;
    else
	scblast->next = scb;
    scblast = scb;

#else /* LBA_SORT */
    if (scblast) {
	scblast->next = scb; scblast = scb;
    } else {
	scbnext = scb;  scblast = scb;
    }
#endif /* LBA_SORT */
    spin_unlock_irqrestore(&fmdscsi_lock, flags);
}

/*****************************************************************************/
static inline Scb *deq_scb( void )
{
    Scb *scb;
    unsigned long flags;

    spin_lock_irqsave(&fmdscsi_lock, flags);
    scb = scbnext;
    if (scb) {
	scbnext = scb->next;
	if (scbnext == NULL) {
	    scblast = NULL;
	}
#ifdef LBA_SORT
	else
	  scbnext->prev = NULL;
#endif /* LBA_SORT */
    }
    spin_unlock_irqrestore(&fmdscsi_lock, flags);
    return scb;
}

/*****************************************************************************/
static int fm_scsi_dechaining(void)
{
	Scb *scb;
	unsigned long flags;
	int ret;

	spin_lock_irqsave(&fmdscsi_lock, flags);
	in_command = 0;
	scb = deq_scb();
	if (scb) {
DBG(printk("fm_scsi_dechaining1: scb=%08x SCpnt=%08x\n",
	   (unsigned int) scb,(unsigned int)scb->SCpnt);)
		curSC = scb->SCpnt;
		command_len = COMMAND_SIZE(curSC->cmnd[0]);
		free_scb( scb );
		ret = 0;
	}
	else {
DBG(printk("fm_scsi_dechaining2: end of queue\n");)
		curSC = NULL;
		ret = -1;
	}
	spin_unlock_irqrestore(&fmdscsi_lock, flags);
	return ret;
}

/*****************************************************************************/
static irqreturn_t fm_scsi_interrupt(int irq, void *dev_id)
{
	struct scsi_cmnd *wrkSC;
	unsigned char tmpstat;
	struct fmdscsi_cmd_priv *fmscp;

DBG(printk("Interrupt(%x). ",inb(SCSI_CR_SR)&0xff);)
	if ( !in_command || !curSC ){
		return IRQ_NONE;
	}
	fmscp = fmdscsi_priv(curSC);
	tmpstat = STATUS;
#ifdef	PARITY
	if (tmpstat & STAT_PARITY){
		disable_dma(FM_SCSI_CH);
		RETCODE(curSC, DID_PARITY);
		scsi_done(curSC);
		schedule_work(&fmdscsi_work);
	}
#endif
	switch (tmpstat & REQ_MASK){
		case REQ_DATAOUT :
DBG(printk("REQ_DATAOUT   ");)
			break;
		case REQ_DATAIN :
DBG(printk("REQ_DATAIN   ");)
			break;
		case REQ_CMDOUT :
DBG(printk("Command[%02x]=%02x  ",fmscp->sent_command,curSC->cmnd[fmscp->sent_command]);)
			DATA_OUT( curSC->cmnd[fmscp->sent_command++] );
#ifdef PROFILE
			if (cmd_elaps2 < 0)
				cmd_elaps2 = inw(0x26) & 0xffff;
			cmdout_cnt++;
			if (fmscp->sent_command == command_len)
				cmd_elaps2= (inw(0x26)-cmd_elaps2)&0xffff;
#endif /* PROFILE */
			break;
		case REQ_STATIN :
			disable_dma(FM_SCSI_CH);
			fm_scsi_dma_finish(fmscp);
			fmscp->Status = DATA_IN;
DBG(printk("Status_In: %02x  ",fmscp->Status);)
#ifdef PROFILE
			statin_cnt++;
			if (dma_elaps1 >= 0)
				dma_elaps1 = (inw(0x26)-dma_elaps1)&0xffff;
#endif /* PROFILE */
			break;
		case REQ_MSGOUT :
			disable_dma(FM_SCSI_CH);
			DATA_OUT(MESSAGE_REJECT);
DBG(printk("Message_Out\n");)
			break;
		case REQ_MSGIN :
			disable_dma(FM_SCSI_CH);
			fmscp->Message = DATA_IN;
DBG(printk("Message_In: %02x\n",fmscp->Message);)
#ifdef PROFILE
			msgin_cnt++;
#endif /* PROFILE */
			wrkSC = curSC;
			if( !(fmscp->phase & aborted)){
				if (fmscp->Message == COMMAND_COMPLETE) {
#ifdef PROF_SORT
					if (sort_cnt != sort_cnt_d  ||  sort_cnt2 != sort_cnt2_d){
						printk("sort1=%d,sort2=%d\n", sort_cnt, sort_cnt2);
						sort_cnt_d = sort_cnt;
						sort_cnt2_d = sort_cnt2;
					}
#endif /* PROF_SORT */
#ifdef PROFILE
					if (data_elaps >= 0)
						data_elaps= (inw(0x26)-data_elaps)&0xffff;
					if (dma_elaps2 >= 0)
						dma_elaps2= (inw(0x26)-dma_elaps2)&0xffff;
					if (prof_rw >= 0){
						printk("%c %d(%d,%d):", prof_rw ? 'R':'W', prof_count, prof_LBA, prof_size);
						printk("cmd1=%d, cmd2=%d, ", cmd_elaps, cmd_elaps2);
						if (dma_elaps1 >= 0)
							printk("dma1=%d, ", dma_elaps1);
						if (dma_elaps2 >= 0)
							printk("dma2=%d, ", dma_elaps2);
						if (data_elaps >= 0)
							printk("data=%d, ", data_elaps);
						printk("cmdout=%d,statin=%d,msgin=%d\n",
							cmdout_cnt, statin_cnt, msgin_cnt);
					}
					dma_elaps1 = -1;
					dma_elaps2 = -1;
					data_elaps = -1;
					prof_rw = -1;
#endif /* PROFILE */
					RETCODE(curSC, DID_OK);
				}
				else if ((fmscp->Message == LINKED_CMD_COMPLETE) ||
					 (fmscp->Message == LINKED_FLG_CMD_COMPLETE)) {
					curSC->result = DID_OK<<16;
					linked_flag = 1;
					fm_scsi_dechaining();
				}
				else {
					RETCODE(curSC,DID_ABORT);
				}
			}
#ifdef DO_FM_WAIT
			{
			    unsigned int timeout,i=0;
			    timeout = jiffies + SCSI_DONE_JIFFIES;
			    while (jiffies <= timeout && i<SCSI_DONE_LOOP) {
				i++;
			    }
			}
#endif
			scsi_done(wrkSC);
			schedule_work(&fmdscsi_work);
			break;
		default :
DBG(printk("DEFAULT   ");)
			disable_dma(FM_SCSI_CH);
			printk(" UNKNOWN PHASE\n");
			RETCODE(curSC, DID_ERROR);
			scsi_done(curSC);
			schedule_work(&fmdscsi_work);
	}

	return IRQ_HANDLED;
}

#if 0
/*****************************************************************************/
static const char *fm_scsi_info(struct Scsi_Host *dummy)
{
	static const char buffer[]=
		"FM DMA SCSI driver by K.Fukuchi ver 1.0";
	return buffer;
}
#endif

/*****************************************************************************/
static int fm_scsi_bus_free(struct scsi_cmnd *SCpnt)
{
	unsigned timeout;

DBG(printk("Scsi_Bus_Free  ");)
	timeout = jiffies + SCSI_BUS_FREE_DELAY;
	while ((STATUS & STAT_BSY)) {
		if (jiffies > timeout) {
			RETCODE(SCpnt, DID_BUS_BUSY);
			break;
		}else if (fmdscsi_priv(SCpnt)->phase & aborted) {
			break;
		}
	}
	return SCpnt->result;
}

/*****************************************************************************/
static int fm_scsi_selection(struct scsi_cmnd *SCpnt)
{
	unsigned timeout;

DBG(printk("Scsi_Select. Target=%d  ",SCpnt->device->id);)
	timeout = jiffies + SCSI_SELECTION_DELAY;
	DATA_OUT(0x80 | (unsigned char)(1 << SCpnt->device->id));
	CONTROL(CMD_WEN | CMD_SEL);

	while (!(STATUS & STAT_BSY)) {
DBG(printk("Scsi_Select. WAITING\n");)
		if (jiffies > timeout) {
DBG(printk("Scsi_Select. TIME_OUT\n");)
			RETCODE(SCpnt, DID_NO_CONNECT);
			break;
		} else if (fmdscsi_priv(SCpnt)->phase & aborted) {
			break;
		}
	}
DBG(printk("Scsi_Select. Status=%02x\n",STATUS);)
    local_irq_disable(); // ###1
	in_command = 1;
	CONTROL(BASE_CMD);

	return SCpnt->result;
}

#ifdef DO_FM_AUTOSENSE
static void fm_scsi_internal(void);

static void fm_scsi_autosense (void)
{
    int st;
    Scb *scb;

    if (in_sense) {
	memcpy(saveSC->sense_buffer, sense_buffer, SCSI_SENSE_BUFFERSIZE);
    sense_end:
	/* restore */
	in_sense = 0;

	curSC = saveSC;

	if (sense_buffer) kfree(sense_buffer);
	//	if (sense_cmd) kfree(sense_cmd);
	if (senseSC) kfree(senseSC);

    } else {
	struct fmdscsi_cmd_priv *curscp = fmdscsi_priv(curSC);
	struct fmdscsi_cmd_priv *sensescp;

	st = curscp->Status & 0xff;
	if (st == CHECK_CONDITION ||
	    st == COMMAND_TERMINATED) {

	    saveSC = curSC;

	    sense_buffer = kzalloc(SCSI_SENSE_BUFFERSIZE, GFP_ATOMIC);
	    if (!sense_buffer) {
		printk("Can't allocate buffer for sense.\n");
		goto sense_end;
	    }

	    command_len = COMMAND_SIZE(REQUEST_SENSE);

	    senseSC = kzalloc(sizeof(struct scsi_cmnd) +
			      sizeof(struct fmdscsi_cmd_priv)
			      , GFP_ATOMIC);
	    if (!senseSC) {
		printk("Can't allocate senseSC for sense.\n");
		goto sense_end;
	    }

	    in_sense = 1;

	    //	memcpy(senseSC, curSC, sizeof(curSC)); // duplicate curSC
	    senseSC->device = curSC->device;
	    //	senseSC->request = curSC->request;
	    //  senseSC->request = NULL;

	    sensescp = fmdscsi_priv(senseSC);

	    sensescp->ptr = sense_buffer;
	    sensescp->this_residual = SCSI_SENSE_BUFFERSIZE;
	    sensescp->buffer = NULL;
	    sensescp->buffers_residual = 0;

	    //	    sense_cmd = kzalloc(command_len, GFP_ATOMIC);
	    //	    if (!sense_cmd) {
	    //		printk("Can't allocate cmd for sense.\n");
	    //		goto sense_end;
	    //	    }
	    //sense_cmd[0] = REQUEST_SENSE;
	    //sense_cmd[4] = SCSI_SENSE_BUFFERSIZE;
	    //senseSC->cmnd = sense_cmd;
	    senseSC->cmnd[0] = REQUEST_SENSE;
	    senseSC->cmnd[4] = SCSI_SENSE_BUFFERSIZE;

	    senseSC->cmd_len = command_len;

	    sensescp->Status       = 0;
	    sensescp->Message      = 0;
	    sensescp->have_data_in = 0;
	    sensescp->sent_command = 0;
	    sensescp->phase = non_queueing;

	    senseSC->result = DID_OK<<16;

	    curSC = senseSC;

	    /* insert senseSC at the head of queue */
	    scb = alloc_scb();
	    if (scb) {
		scb->SCpnt = senseSC;
		scb->next = scbnext;
#ifdef LBA_SORT
		scb->prev = NULL;
		if (scbnext) {
		    scbnext->prev = scb;
		}
		/* temporary scb type <- 0 */
		scb->type = 0;
		scb->stamp = jiffies;
#endif
		scbnext = scb;

		//	    spin_unlock_irqrestore(&fmdscsi_lock, flags);
		//	    printk("senseSC=%x\n",(unsigned int) senseSC);
	    } else {
		//	    spin_unlock_irqrestore(&fmdscsi_lock, flags);
		printk("fm_autosense: cannot allocate scb\n");
		goto sense_end;
	    }

	    (void) fm_scsi_internal();
	}
    }
}
#endif /* DO_FM_AUTOSENSE */

/*****************************************************************************/
static void fm_scsi_internal(void)
{
    char mode, *ptr;
    int count;
    unsigned char tmpstat;
    unsigned long flags;
    unsigned int i;
    char *tmpptr = NULL;
    char *buf16m;
    char *cdbuf;
    int count2;
    int done;
    struct request *rq;
    struct fmdscsi_cmd_priv *fmscp;


    if (!linked_flag) {
    error_restart:
#ifdef PROFILE
	cmdout_cnt = statin_cnt = msgin_cnt = 0;
	cmd_elaps2 = -1;
#endif /* PROFILE */
	if (fm_scsi_dechaining()) {
#ifdef DO_FM_WAIT
	    {
		unsigned int timeout;
		timeout = jiffies + SCSI_DECHAINING_JIFFIES;
		i=0;
		while (jiffies <= timeout && i<SCSI_DECHAINING_LOOP) {
		    i++;
		}
	    }
#endif
	    return;
	}
	if (fm_scsi_bus_free(curSC)){
	    scsi_done(curSC);
	    goto error_restart;
	}

	for (i=0; i<SCSI_PRE_SELECTION_DELAY_LOOP; i++)
	    ;

	fmscp = fmdscsi_priv(curSC);
	fmscp->phase = in_selection;
	local_save_flags(flags); /* local_irq_disable() in fm_scsi_selection() */
	if (fm_scsi_selection(curSC)){
	    local_irq_restore(flags);
	    scsi_done(curSC);
	    goto error_restart;
	}
	local_irq_restore(flags);
	if (fmscp->this_residual == 0){
	    return;
	}
    }
    else {
	linked_flag = 0;
    }

    fmscp = fmdscsi_priv(curSC);
#ifdef PROFILE
    cmd_elaps=inw(0x26);
#endif /* PROFILE */
    switch (curSC->cmnd[0]) {
     case CHANGE_DEFINITION: case COMPARE:         case COPY:
     case COPY_VERIFY:       case LOG_SELECT:      case MODE_SELECT:
     case MODE_SELECT_10:    case SEND_DIAGNOSTIC: case WRITE_BUFFER:

     case FORMAT_UNIT:       case REASSIGN_BLOCKS: case RESERVE_6:
     case SEARCH_EQUAL:      case SEARCH_HIGH:     case SEARCH_LOW:
     case WRITE_6:           case WRITE_10:        case WRITE_VERIFY:
     case SEEK_6:            case SEEK_10:         case SET_LIMITS:
     case SET_WINDOW:        case MEDIUM_SCAN:     case UPDATE_BLOCK:
     case WRITE_LONG:        case WRITE_SAME:

     case WRITE_12:          case WRITE_VERIFY_12:
     case SEARCH_EQUAL_12:   case SEARCH_HIGH_12:  case SEARCH_LOW_12:
     case SEND_VOLUME_TAG:
     case WRITE_LONG_2:		/* alternate number for WRITE LONG */
     case 0x5d:		/* SEND_CUE_SHEET */
     case WRITE_16:
	 fmscp->have_data_in = -1;
	 break;
     case TEST_UNIT_READY:   case REQUEST_SENSE:   case READ_BLOCK_LIMITS:
     case READ_6:            case READ_REVERSE:    case INQUIRY:
     case RECOVER_BUFFERED_DATA:                   case MODE_SENSE:
     case READ_CAPACITY:     case READ_10:         case READ_POSITION:
     case READ_16:	     case READ_12:
     default:
	 fmscp->have_data_in = 1;
	 break;
    }

    if (command_len != -1) {
	while (fmdscsi_priv(curSC)->sent_command < command_len) {
	    local_save_flags(flags); // prevent to disable interrupt
	    if (fmdscsi_priv(curSC)->phase & aborted) {
		printk("fm_scsi_internal:error_restart\n");
		goto error_restart;
	    }
	}
#ifdef PROFILE
	cmd_elaps= (inw(0x26)-cmd_elaps)&0xffff;
	if (command_len == 6){
	    prof_LBA = LBA6(curSC);
	    prof_size = RWSIZE6(curSC);
	} else if (command_len == 10){
	    prof_LBA = LBA10(curSC);
	    prof_size = RWSIZE10(curSC);
	}
#endif /* PROFILE */
    }
    else {
	while ((tmpstat = STATUS) & STAT_BSY) {
	    if( (fmdscsi_priv(curSC)->phase & aborted)) {
		goto error_restart;
	    }
#ifdef	PARITY
	    if (tmpstat & STAT_PARITY){
		RETCODE(curSC,DID_PARITY);
		scsi_done(curSC);
		goto error_restart;
	    }
#endif
	    if (!(tmpstat & (STAT_MSG|STAT_CD)) && (tmpstat & STAT_REQ)){
		break;
	    }
	}
    }
#ifdef PROFILE
    data_elaps=inw(0x26);
#endif /* PROFILE */

    DBG(printk("Scsi Setup DMA transfer\n"););

    spin_lock_irqsave(&fmdscsi_lock, flags);

    done = 0;
    while (!done) {
	fmscp = fmdscsi_priv(curSC);
	ptr   = fmscp->ptr;
	count = fmscp->this_residual;
	count2 = count;

	/* CDROM hack */
	cdbuf = NULL;
	rq = scsi_cmd_to_rq(curSC);
	if (count &&
	    rq &&
	    rq->q->disk &&
	    rq->q->disk->major == SCSI_CDROM_MAJOR) {
DBG(printk("fm_scsi_internal:use cdrom\n"););
	    if (count < FM_SCSI_SR_SIZE) {
		if ((cdbuf = kzalloc(FM_SCSI_SR_SIZE, GFP_ATOMIC)) == NULL){
		    printk("fm_scsi_internal:cannot allocate enough memory for CDROM buffer\n");
		    goto error_exit;
		}
		if (fmscp->have_data_in == -1) {
		    memcpy(cdbuf, ptr, count);
		}
		ptr = cdbuf;
		switch (curSC->cmnd[0]){
		 case READ_6:
		 case READ_10:
		 case READ_12:
		 case READ_16:
		 case READ_LONG:
		 case READ_REVERSE:
		 case WRITE_6:
		 case WRITE_10:
		 case WRITE_12:
		 case WRITE_16:
		 case WRITE_VERIFY:
		 case WRITE_VERIFY_12:
		 case WRITE_LONG:
		 case WRITE_LONG_2:
		     count = FM_SCSI_SR_SIZE;
		     break;
		}
	    }
	}

	/* 16MB boundary */
	buf16m = NULL;
	if ((count != 0) &&
	    (((int)ptr >> 24) !=
	     ((int)(ptr+count-1) >> 24))) {
	    printk("fm_scsi_internal: step over 16MB boundary.\n");

	    if ((count>>24) == 0) {
		printk("fm_scsi_internal: buffer size is less than 16MB(%d)\n",
		       count);
		if (!(buf16m = kzalloc(count*2, GFP_ATOMIC))) {
		    printk("fm_scsi_internal: can't allocate memory for buf16m.\n");
		    kfree(cdbuf);
		    RETCODE(curSC,DID_ERROR);
		    goto error_exit;
		}
		tmpptr = buf16m;
		if ((((int) buf16m)>>24) !=
		    (((int) buf16m + count -1)>>24)) {
		    tmpptr = (char *) (((((long) buf16m) >> 24) +1)<< 24);
		}
		if (fmscp->have_data_in == -1) {
		    memcpy(tmpptr, ptr, count);
		}
		ptr = tmpptr;
	    } else {
		printk("fm_scsi_internal: buffer size is greater than 16MB(%d)\n",
		       count);
		kfree(cdbuf);
		RETCODE(curSC,DID_ERROR);
		goto error_exit;
	    }
	}

	if (fmscp->have_data_in == 1) {
#ifdef DEMAND_READ
	    mode = DMA_MODE_DEMAND_READ;
#else
	    mode = DMA_MODE_READ;
#endif
#ifdef PROFILE
	    prof_rw = 1;
	    prof_count = count;
#endif /* PROFILE */
	} else {
#ifdef DEMAND_WRITE
	    mode = DMA_MODE_DEMAND_WRITE;
#else
	    mode = DMA_MODE_WRITE;
#endif
#ifdef PROFILE
	    prof_rw = 0;
	    prof_count = count;
#endif /* PROFILE */
	}

#ifdef CONFIG_SCSI_FM_2BYTE_DMA
	if(scsi_cr & CMD_WRD){
	    if((unsigned int)ptr & 1 || count & 1)
		printk("FM SCSI: DMA not word-align(Command=%02x ,Addr=%p, Count=%04x), use 1byte DMA.\n", curSC->cmnd[0], ptr, count);
	    else{
		mode |= DMA_MODE_WORD;
		count >>= 1;
	    }
	}
#endif
	dma_select_ch(FM_SCSI_CH);
	set_dma_mode(FM_SCSI_CH, mode);
	set_dma_addr(FM_SCSI_CH, virt_to_phys(ptr));
	set_dma_count(FM_SCSI_CH, count);
	enable_dma(FM_SCSI_CH);
#ifdef PROFILE
	dma_elaps1=dma_elaps2=inw(0x26) & 0xffff;
#endif /* PROFILE */

	fmscp = fmdscsi_priv(curSC);
	if (fmscp->have_data_in == 1 && ptr != fmscp->ptr) {
	    fmscp->copy_dst = fmscp->ptr;
	    fmscp->copy_len = count2;
	}
	fmscp->dma_ptr = ptr;
	fmscp->bounce_alloc[0] = cdbuf;
	fmscp->bounce_alloc[1] = buf16m;

	done = 1;
	if (fmscp->buffer) {
	    /* if scatter/gather, advance to the next segment */
	    if (fmscp->buffers_residual--) {
		fmscp->buffer++;
		fmscp->this_residual = fmscp->buffer->length;
		fmscp->ptr = sg_virt(fmscp->buffer);
		done = 0;
	    }
	}
    }

 error_exit:
    spin_unlock_irqrestore(&fmdscsi_lock, flags);
    DBG(fmscp = fmdscsi_priv(curSC); printk("Direc=%s , Addr=%08x , Count=%04x\n",((fmscp->have_data_in == 1)?"read":"write"),(unsigned int) fmscp->ptr,fmscp->this_residual););
#ifdef DO_FM_AUTOSENSE
    fm_scsi_autosense();
#endif /* DO_FM_AUTOSENSE */
}


/*****************************************************************************/
static int fm_scsi_queue_command_lck(struct scsi_cmnd *SCpnt)
{
	Scb *scb;
#ifdef FM_SCSI_NEW_EH
	int ret;
#endif
	struct fmdscsi_cmd_priv *fmscp = fmdscsi_priv(SCpnt);
	unsigned long flags;

	if (scsi_bufflen(SCpnt)) {
	    fmscp->buffer = scsi_sglist(SCpnt);
	    fmscp->this_residual = fmscp->buffer->length;
	    fmscp->ptr = sg_virt(fmscp->buffer);
	    fmscp->buffers_residual = scsi_sg_count(SCpnt) - 1;
	} else {
	    fmscp->buffer           = NULL;
	    fmscp->this_residual = 0;
	    fmscp->ptr = NULL;
	    fmscp->buffers_residual = 0;
	}

	fmscp->Status       = 0;
	fmscp->Message      = 0;
	fmscp->have_data_in = 0;
	fmscp->sent_command = 0;
	fmscp->phase = non_queueing;
	fm_scsi_dma_reset(fmscp);

	SCpnt->result = DID_OK<<16;
#ifdef FM_SCSI_NEW_EH
	ret = 0;
#endif

	local_irq_save(flags);

	scb = alloc_scb();
	if (scb) {
DBG(printk("fm_scsi_Qcommand-1: scb=%08x SCpnt=%08x\n",
	   (unsigned int) scb,(unsigned int)SCpnt);)
		scb->SCpnt = SCpnt;
		enq_scb( scb );
		if ( curSC == NULL ) {
DBG(printk("fm_scsi_Qcommand-2: execute\n");)
			local_irq_enable();
			fm_scsi_internal();
		}
	}
	else {
DBG(printk("fm_scsi_Qcommand-3: scb empty\n");)
		RETCODE(SCpnt, DID_BUS_BUSY);
#ifdef FM_SCSI_NEW_EH
 printk("fm_scsi_Qcommand: new_eh:scb empty\n");
		ret = DID_BUS_BUSY;
#endif
	}
	local_irq_restore(flags);

#ifdef FM_SCSI_NEW_EH
	return 0;
#else
	return SCpnt->result;
#endif
}

static DEF_SCSI_QCMD(fm_scsi_queue_command)

#if 0
/*****************************************************************************/
static void fm_scsi_done(struct scsi_cmnd *SCpnt)
{
DBG(printk("fm_scsi_done: ptr=%08x\n",(unsigned int)SCpnt);)
	fm_done_flag++;
}

/*****************************************************************************/
int fm_scsi_command(struct scsi_cmnd *SCpnt)
{
	if (fm_done_flag != -1) {
		RETCODE(SCpnt, DID_BUS_BUSY);
		return SCpnt->result;
	}
	fm_done_flag = 0;
	if (fm_scsi_queue_command_lck(SCpnt, fm_scsi_done)){
		return SCpnt->result;
	}
DBG(printk("fm_scsi_command: waiting done\n");)
	while (fm_done_flag == 0)
		barrier();	/* wait loop until flag on */
DBG(printk("fm_scsi_command: done\n");)
	fm_done_flag = -1;
	return SCpnt->result;
}
#endif

/*****************************************************************************/
static int fm_scsi_abort(struct scsi_cmnd *SCpnt)
{
	Scb *prevScb, *srchScb;
	unsigned long flags;

DBG(printk("fm_scsi_abort: ptr=%08x\n",(unsigned int) SCpnt);)
	spin_lock_irqsave(&fmdscsi_lock, flags);
	if (SCpnt == curSC) {
	    RETCODE(SCpnt, DID_ABORT);
	    fmdscsi_priv(SCpnt)->phase |= aborted;
	    fm_scsi_dma_finish(fmdscsi_priv(SCpnt));
	    spin_unlock_irqrestore(&fmdscsi_lock, flags);
	    return FAILED;
	}
	else if (scbnext != NULL) {
		prevScb = NULL;
		srchScb = scbnext;
		while (srchScb != NULL) {
			if (SCpnt == srchScb->SCpnt) {
				if (prevScb != NULL) {
					prevScb->next = srchScb->next;
				}
				else {
					scbnext = srchScb->next;
				}
				free_scb(srchScb);
				RETCODE(SCpnt, DID_ABORT);
				scsi_done(SCpnt);
				break;
			}
			prevScb = srchScb;
			srchScb = srchScb->next;
		}
		spin_unlock_irqrestore(&fmdscsi_lock, flags);
		return SUCCESS;
	}
	spin_unlock_irqrestore(&fmdscsi_lock, flags);
	return FAILED;
}

/*****************************************************************************/
static int fm_scsi_reset(struct scsi_cmnd *SCpnt)
{
	unsigned timeout;
	unsigned long flags;

DBG(printk("fm_scsi_reset\n");)
	CONTROL(BASE_CMD | CMD_RST);
	timeout=jiffies+2;
	while (jiffies < timeout) barrier();	/* Wait.  */
	CONTROL(BASE_CMD);
	spin_lock_irqsave(&fmdscsi_lock, flags);
	if (curSC){
	    RETCODE(curSC,DID_RESET);
	    fmdscsi_priv(curSC)->phase = aborted;
	    fm_scsi_dma_finish(fmdscsi_priv(curSC));
	}
	spin_unlock_irqrestore(&fmdscsi_lock, flags);

	return SUCCESS;
}

static struct scsi_host_template driver_template =
    {
	.proc_name		= "fmscsi",
	.show_info		= NULL,
	.name			= "FM SCSI",
	.queuecommand		= fm_scsi_queue_command,
	.eh_abort_handler	= fm_scsi_abort,
	.eh_bus_reset_handler	= fm_scsi_reset,
	.can_queue		= FM_SCSI_MAILBOXES,
	.this_id		= FM_SCSI_HOST_ID,
	.sg_tablesize		= FM_SCSI_SCATTER,
	.cmd_per_lun		= FM_SCSI_CMD_PER_LUN,
	.dma_boundary		= PAGE_SIZE - 1,
	.cmd_size		= sizeof(struct fmdscsi_cmd_priv),
};


static struct Scsi_Host *shost;

static int __init fm_scsi_init(void)
{
	unsigned long flags;
	int error = -ENOMEM;

DBG(printk("fm_scsi_init"););

	shost = scsi_host_alloc(&driver_template, 0);
	if (!shost) {
	    printk("fmdscsi:cannot alloc host.\n");
	    return -ENOMEM;
	}

	init_scbs();
	command_len = -1;
	linked_flag = 0;
	fm_done_flag = -1;
	shost->irq = FM_SCSI_IRQ;
	shost->dma_channel = FM_SCSI_CH;
	/* No IDENTIFY/LUN message is ever sent on this bus. */
	shost->max_lun = 1;
/* this is stupid check :-) */
	if (STATUS != 0xfb){
		disable_dma(FM_SCSI_CH);
		if (request_irq( FM_SCSI_IRQ, fm_scsi_interrupt, 0, "FM_SCSI", NULL) < 0) {
			printk("Unable to allocate IRQ for FM SCSI controller.\n");
			goto err_out;
		};
		if(request_dma(FM_SCSI_CH, "FM_SCSI")){
			printk("Unable to allocate DMA channel for FM SCSI.\n");
			free_irq(FM_SCSI_IRQ, NULL);
			goto err_out;
		};
DBG(printk("Scsi Init DMA  ");)
		spin_lock_irqsave(&fmdscsi_lock, flags);
		outb(2,0xA0);		/* dmac bus width 16bit */
		dma_select_ch(FM_SCSI_CH);
		outw(0x20, 0xA8);	/* dmac enable */
		disable_dma(FM_SCSI_CH);
#ifdef CONFIG_SCSI_FM_2BYTE_DMA
		if((!(inb(0xc34) & 0x80)) || (inb(0x31) == 0x05)){
			scsi_cr = CMD_WRD;
			printk(KERN_INFO "TOWNS SCSI 2byteDMA.\n");
		}
#endif
		spin_unlock_irqrestore(&fmdscsi_lock, flags);
		INIT_WORK(&fmdscsi_work, (void*)fm_scsi_internal);

		CONTROL(BASE_CMD);

		error = scsi_add_host(shost, NULL);
		if (error)
		    goto err_out;
		scsi_scan_host(shost);

		return 0;
	}
 err_out:
	scsi_host_put(shost);
	return -ENODEV;
}

static void __exit fm_scsi_exit(void)
{
	if (shost->irq)
		free_irq(shost->irq, NULL);
	if (shost->dma_channel != 0xff)
		free_dma(shost->dma_channel);
	scsi_host_put(shost);
}

module_init(fm_scsi_init);
module_exit(fm_scsi_exit);
MODULE_LICENSE("GPL");
