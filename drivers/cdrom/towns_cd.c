// SPDX-License-Identifier: GPL-2.0-only
/*
 *  towns_cd.c -- TOWNS CD-ROM driver for LINUX
 *    Written by S.Nomura (GBB00111@niftyserve.or.jp)
 *    Now, MODE1 Only
 *     1992,12.14. ver0.01  beta release
 *     1992,12.21. ver0.02  add debug message
 *     1992,12.28. ver0.03  polling-mode trial
 *     1992,12.30. ver0.04  polling-mode full support
 *     1993,1.17.  ver0.06  public release of ver0.04
 *     1996,5.1.   ver1.0   modularize
 *                          variable "polling"
 *                          ioctl added
 *     1996,5.15.  ver1.1   blksize_size[] added for setting blocksize.(max=2048byte)
 *                          detect bit24 carry on DMA.
 *                          ioctl fix.
 *     1996,6.9.   ver1.2   bugfix: cur_toc invalidate, ioctl return value
 */

#include <linux/module.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/string.h>
#include <linux/delay.h>
#include <linux/major.h>
#include <linux/ioport.h>
#include <linux/buffer_head.h>
#include <linux/spinlock.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/wait.h>
#include <linux/blk-mq.h>
#include <asm/io.h>
#include <asm/dma.h>

#define DEVICE_NAME "TOWNS-CD"
#define DEVICE_NR(device) (minor(device) >> 6)

#define REGIST_NAME "towns-cd"
#define MAJOR_NR TOWNS_CD_MAJOR
#include <linux/blkdev.h>
#include <linux/blkpg.h>
#include "towns_cd.h"
#include "towns_cdioc.h"
#include <linux/cdrom.h>
#define TRUE (1)
#define FALSE (0)

#define MAXRETRY	(10)

#if 0
static struct resource townscd_resource =
    { REGIST_NAME, CD_MCTRL, CD_MCTRL + CD_IOLEN - 1};
#endif

#define TOWNSCD_MINOR_COUNT 0

#undef DEBUG
#undef TEST_MODE2
#undef TEST_RAW
#define cd_inb   inb
#define cd_outb  outb

struct cmdpkt {
    u_char command;
    u_char param[8];
    int event_mask;
    void *rtn;
    int (*event_handler)(u_char);
};

static int polling = FALSE;
static volatile int changed; /* error occur (include media-change) */
static struct cd_toc2 cur_toc;
static int cdda_state = CDDA_IDLE;
static unsigned long cd_busy;

/*---------------------- block device request -------------------------*/
static struct cd_buffer *cdbuf;
static u_long n_sector;
static u_int cur_lsn, offset;
static int direct;
static int retry = -1;

static DEFINE_SPINLOCK(townscd_lock);

static struct block_device_operations townscd_fops;
static struct gendisk *townscd_gendisk;

static struct request_queue *townscd_queue;

static struct request *current_req = NULL;

static DECLARE_WAIT_QUEUE_HEAD(exec_wait);
static DECLARE_WAIT_QUEUE_HEAD(cd_wait);

static int lock_cd(void);
static int cdrom_read(u_int, u_int, u_char *);
static int cmd_exec(struct cmdpkt *);
static int cmd_exec2(struct cmdpkt *);
static int lock_cd(void);
static int poll_events(void);
static int play_handler(u_char);
static int read_cmd_exec(struct cmdpkt *);
static int read_handler(u_char);
static int send_param(u_char *);
static int subq_handler(u_char);
static u_char bin2bcd(u_int);
static void cdrom_wait(void);
static void chk_events(void);
static void lsn2time(u_int, u_char *);
static void process_event(u_char);
static void process_events(u_char);
static void unlock_cd(void);

static struct blk_mq_tag_set townscd_tag_set;

static void cd_end_request_cur(blk_status_t sts)
{
    unsigned int bytes;

    if (sts != BLK_STS_OK)
	bytes = blk_rq_bytes(current_req); /* fail the whole request */
    else
	bytes = n_sector << 9;

    if (!blk_update_request(current_req, sts, bytes)){
	__blk_mq_end_request(current_req, sts);
	current_req = NULL;
    }
}

/*
 * Called with the drive locked (cd_busy set).  Completes the current
 * request chunk by chunk; returns with the drive still locked if an
 * asynchronous read was started, otherwise releases it.
 */
static void do_towns_cd_request(void)
{
    u_int lsn, end_lsn;
    u_char *buffer;
    struct request *req;

    for (;;){
	req = current_req;
	if (!req)
	    break;

	if (!(req->q->disk->major == MAJOR_NR &&
	      rq_data_dir(req) == READ &&
	      blk_rq_pos(req) != -1)){
	    blk_mq_end_request(req, BLK_STS_IOERR);
	    current_req = NULL;
	    continue;
	}

	if (changed){
	    changed = FALSE;
	    printk(DEVICE_NAME ":CD-ROM has been changed.  Prohibiting further I/O.\n");
	    cd_end_request_cur(BLK_STS_IOERR);
	    continue;
	}

	lsn = blk_rq_pos(req);
	offset = lsn & 3;
	lsn >>= 2;

	n_sector = blk_rq_sectors(req)>4?4:blk_rq_sectors(req);

	if (offset + n_sector > 4){
	    printk(DEVICE_NAME ": Error: offset=%d, n_sector=%ld\n", offset, n_sector);
	    cd_end_request_cur(BLK_STS_IOERR);
	    continue;
	}
	if (cdbuf->lsn == lsn){ /* hit ? */
#ifdef TEST_RAW
	    memcpy((char *)bio_data(req->bio),
		   cdbuf->buf+4+(offset<<9), n_sector<<9);
#else
	    memcpy((char *)bio_data(req->bio),
		   cdbuf->buf+(offset<<9), n_sector<<9);
#endif
	    cd_end_request_cur(BLK_STS_OK);
	    continue; /* maybe more data in this request */
	}
	if (n_sector == 4  &&
	    (((long)bio_data(req->bio)^((long)bio_data(req->bio)+2047)) >> 24) == 0){
	    /* direct transfer into the buffer */
	    direct = TRUE;
	    buffer = bio_data(req->bio);
	} else {
	    direct = FALSE;
	    buffer = cdbuf->buf;
	    cur_lsn = lsn;
	    cdbuf->lsn = -1;
	}
	end_lsn = lsn + (n_sector + 3) / 4 - 1;

	if (cdrom_read(lsn, end_lsn, buffer) < 0){
	    retry = -1;
	    printk(DEVICE_NAME ":Can't issue READ COMMAND\r\n");
	    cd_end_request_cur(BLK_STS_IOERR);
	    continue;
	}

	if (!polling)
	    return; /* wait for read done, drive stays locked */
	/* polling: read_done() has already completed this chunk */
    }

    unlock_cd();
    retry = -1;
}

/* DEVICE_REQUEST (linux/blk.h) */
static blk_status_t townscd_queue_rq(struct blk_mq_hw_ctx *hctx,
			     const struct blk_mq_queue_data *bd)
{
    if (test_and_set_bit(0, &cd_busy))
	return BLK_STS_DEV_RESOURCE; /* retried after unlock_cd() */

    current_req = bd->rq;
    blk_mq_start_request(bd->rq);
    do_towns_cd_request();

    return BLK_STS_OK;
}

static const struct blk_mq_ops townscd_mq_ops = {
	.queue_rq	= townscd_queue_rq,
};

static void read_done(void) /* call from interrupt handler */
{
    struct request *req = current_req;

    if (!req)
	return;

    if (!direct){
	cdbuf->lsn = cur_lsn;
#ifdef TEST_RAW
	memcpy((char *)bio_data(req->bio), cdbuf->buf+4+(offset<<9), n_sector<<9);
#else
	memcpy((char *)bio_data(req->bio), cdbuf->buf+(offset<<9), n_sector<<9);
#endif
    }
    cd_end_request_cur(BLK_STS_OK);  /* this chunk done */
    if (!polling)
	do_towns_cd_request(); /* continue with the next chunk, if any */
}


/*------------------------- CD-ROM subsystem drivers -------------------------*/
static u_int drive_capability;
#define EN_DOOR    0x0010
#define EN_MULT    0x0020
#define EN_DBL     0x0040
#define EN_ADPCM   0x0080
#define EN_CACHE   0x8000

/* event */
#define EV_NULL    0x0000  /* initial state */
#define EV_ACCEPT  0x0001  /* command accept */
#define EV_DATA    0x0002  /* data ready */
#define EV_READ    0x0004  /* read done */
#define EV_PLAY    0x0008  /* play done */
#define EV_RESUME  0x0010  /* resume done */
#define EV_DOPEN   0x0020  /* door open done */
#define EV_DCLOSE  0x0040  /* door close done (media empty) */
#define EV_STOP    0x0080  /* stop done */
#define EV_PAUSE   0x0100  /* pause done */
#define EV_TOC     0x0200  /* TOC read done */
#define EV_SUBQ    0x0400  /* SUBQ read done */
#define EV_DMA     0x0800  /* DMA done */
#define EV_CHANGE  0x1000  /* door close done (media exists) */
#define EV_ERROR   0x8000  /* error occur */

#define ZERO8(x)  { ((int *)(x))[0] = 0; ((int *)(x))[1] = 0; }

static u_char stat[4];
static volatile int ready;

static u_long addr;

static int cdrom_read(u_int start, u_int end, u_char *buf)
{
    struct cmdpkt cmd;
    int err;

#ifdef DEBUG
    printk(DEVICE_NAME ": cdrom_read(start=%d, end=%d)\n", start, end);
#endif
    addr = (u_long)buf;
    cmd.command = MODE1READ;
#ifdef TEST_MODE2
    cmd.command = MODE2READ;
#endif
#ifdef TEST_RAW
    cmd.command = RAWREAD;
#endif
    lsn2time(start, &cmd.param[0]);
    lsn2time(end, &cmd.param[3]);
    cmd.param[6] = cmd.param[7] = 0;
    cmd.event_mask = EV_NULL;
    cmd.event_handler = read_handler;
 read_retry:
    if ((err = read_cmd_exec(&cmd)) < 0){
	if (err == -2)
	    goto read_retry;
	return (-1);
    }
    if (polling)
	read_done();
    return (0);
}

static int read_handler(u_char st)
{
    int result;

    result = 0;
    switch (st){
     case 0x00: /* accept */
	 cdda_state = CDDA_IDLE;
	 break;
     case 0x01: /* accept error */
	 if (polling)
	     result = -1;
	 else {
	     cd_end_request_cur(BLK_STS_IOERR);
	     do_towns_cd_request();
	 }
	 break;
     case 0x21: /* ABEND */
	 cdbuf->lsn = -1; /* invalidate */
	 if (polling)
	     result = (retry >= 0) ? -2 : -1;
	 else {
	     if (retry < 0)
		 cd_end_request_cur(BLK_STS_IOERR);
	     do_towns_cd_request();
	 }
	 break;
     default:
	 if (polling)
	     result = -1;
	 else {
	     cd_end_request_cur(BLK_STS_IOERR);
	     do_towns_cd_request();
	 }
    }
    return (result);
}

static int cdrom_play(struct cdda_play *playinfo, u_int block)
{
    struct cmdpkt cmd;

    if (playinfo->count == 0)
	return (0);
    cmd.command = CDDAPLAY;
    cmd.param[0] = bin2bcd(playinfo->start.minute);
    cmd.param[1] = bin2bcd(playinfo->start.second);
    cmd.param[2] = bin2bcd(playinfo->start.frame);
    cmd.param[3] = bin2bcd(playinfo->end.minute);
    cmd.param[4] = bin2bcd(playinfo->end.second);
    cmd.param[5] = bin2bcd(playinfo->end.frame);
    if (playinfo->count < 0){ /* infinity loop */
	cmd.param[6] = 1;
	cmd.param[7] = 0;
    } else {  /* N times */
	cmd.param[6] = 9;
	cmd.param[7] = playinfo->count - 1;
    }
    cmd.event_mask = block ? EV_PLAY : EV_ACCEPT;
    cmd.event_handler = play_handler;
    return (cmd_exec(&cmd));
}

static int play_handler(u_char st)
{
    if (st == 0x00) /* accept */
	cdda_state = CDDA_PLAY;
    else if (st != 0x01)
	cdda_state = CDDA_IDLE;
    return (0);
}

static int cdrom_pause(void)
{
    struct cmdpkt cmd;

    cmd.command = CMD_TYPE|CDDAPAUSE;
    ZERO8(cmd.param);
    cmd.event_mask = EV_PAUSE;
    cmd.event_handler = NULL;
    return (cmd_exec(&cmd));
}

static int cdrom_resume(u_int block)
{
    struct cmdpkt cmd;

    cmd.command = CMD_TYPE|CDDARESUME;
    ZERO8(cmd.param);
    cmd.event_mask = block ? EV_RESUME : EV_ACCEPT;
    cmd.event_handler = play_handler;
    return (cmd_exec(&cmd));
}

static int cdrom_stop(void)
{
    struct cmdpkt cmd;

    cmd.command = CMD_TYPE|CDDASTOP;
    ZERO8(cmd.param);
    cmd.event_mask = EV_STOP;
    cmd.event_handler = NULL;
    return (cmd_exec(&cmd));
}

static int cdrom_delay(int arg)
{
    struct cmdpkt cmd;
  
    cmd.command = CMD_TYPE|CDDASET;
    ZERO8(cmd.param);
    cmd.param[0] = CTRL_DELAY;
    cmd.param[1] = arg;
    cmd.event_mask = EV_ACCEPT;
    cmd.event_handler = NULL;
    return (cmd_exec(&cmd));
}

static int cdrom_door(u_long arg)
{
    struct cmdpkt cmd;

    if (drive_capability & EN_DOOR) /* door ctrl not available ? */
	return (-EPERM);
    cmd.command = CMD_TYPE|CDDASET;
    ZERO8(cmd.param);
    cmd.param[0] = CTRL_DOOR;
    cmd.param[1] = arg;
    if (arg == CDIOCDOOR_OPEN){
	cmd.event_mask = EV_DOPEN;
	cur_toc.type = 0;
    } else if (arg == CDIOCDOOR_CLOSE){
	cmd.event_mask = EV_DCLOSE|EV_CHANGE;
    } else /* DOOR LOCK/UNLOCK */
	cmd.event_mask = EV_ACCEPT;
    cmd.event_handler = NULL;
    return (cmd_exec(&cmd));
}

static int cdrom_toc(struct cd_toc2 *toc)
{
    struct cmdpkt cmd;

    cmd.command = TOCREAD;
    ZERO8(cmd.param);
#if 0
    cmd.param[0] = 0xaa; /* --> HANG */
#endif
    cmd.event_mask = EV_TOC;
    cmd.event_handler = NULL;
    cmd.rtn = (void *)toc;
    return (cmd_exec(&cmd));
}

static int cdrom_subq(int n, struct cd_subq *subq)
{
    int err;
    struct cmdpkt cmd;

    cmd.command = SUBQREAD;
    ZERO8(cmd.param);
    cmd.param[0] = n;
    cmd.event_mask = EV_SUBQ;
    cmd.event_handler = subq_handler;
    cmd.rtn = (void *)subq;
    subq->playing = FALSE;
    err = cmd_exec(&cmd);
    if ((err & 0xff00) == 0x0100){ /* accept error occur */
	if ((err & 0xff) == 0x09)
	    err = -1;
    }
    return (err);
}

static int subq_handler(u_char st)
{
    if (st == 0x01){ /* accept error */
	return (0x0100 | stat[1]);
    }
    return (0);
}

/* polling only */
static int cdrom_setstate(void)
{
    struct cmdpkt cmd;

    cmd.command = CMD_TYPE|SETSTATE;
    ZERO8(cmd.param);
    cmd.param[0] = 8;
    cmd.param[1] = 1;
    cmd.event_mask = EV_ACCEPT;
    cmd.event_handler = NULL;
    return (cmd_exec2(&cmd));
}


/*------------------------- CD-ROM subsystem I/F ----------------------------*/
struct DriveState {
    u_int state, state_d;
    u_int event_mask;
    u_int error;
    void *rtn;
    int (*event_handler)(u_char);
    /* for TOC read, SUBQ read sequencer */
    u_int state2;
    u_int n_track, track;
};
static volatile struct DriveState drv_state;
static u_char ctrl_code = 0x00;
static u_char cmd_code = CMD_STAT;

static int cmd_exec(struct cmdpkt *cmd)
{
    unsigned long flags;
    int err;

    if (lock_cd() < 0)
	return (-EINTR);
    if (polling)
	chk_events();
    if (send_param(cmd->param) < 0){
	unlock_cd();
	return (-EIO);
    }
    drv_state.state = drv_state.state_d = EV_NULL;
    drv_state.event_mask = cmd->event_mask | EV_ERROR;
    drv_state.state2 = 0;
    drv_state.error = 0;
    drv_state.event_handler = cmd->event_handler;
    drv_state.rtn = cmd->rtn;
    cd_outb(cmd_code|cmd->command, CD_CMD); /* issue */
    /* wait until done */
    if (polling){
	while (!(drv_state.state & drv_state.event_mask)){
	    if (poll_events() < 0){
		drv_state.event_mask = EV_NULL;
		unlock_cd();
		return (-EIO);
	    }
	}
    } else {
	spin_lock_irqsave(&townscd_lock, flags);
	wait_event_timeout(exec_wait, drv_state.state & drv_state.event_mask,
			   MAX_SCHEDULE_TIMEOUT);
	spin_unlock_irqrestore(&townscd_lock, flags);
    }
    drv_state.event_mask = EV_NULL;
    err = 0;
    if (drv_state.state & EV_ERROR){
	if ((err = drv_state.error) == 0)
	    err = -EIO;
    }
    unlock_cd();
    return (err);
}

static int cmd_exec2(struct cmdpkt *cmd)
{
    int err;

    if (lock_cd() < 0)
	return (-EINTR);
    if (polling)
	chk_events();
    if (send_param(cmd->param) < 0){
	unlock_cd();
	return (-EIO);
    }
    drv_state.state = drv_state.state_d = EV_NULL;
    drv_state.event_mask = cmd->event_mask | EV_ERROR;
    drv_state.state2 = 0;
    drv_state.error = 0;
    drv_state.event_handler = cmd->event_handler;
    drv_state.rtn = cmd->rtn;
    cd_outb(CMD_STAT|cmd->command, CD_CMD); /* issue, polling mode */
    /* wait until done */
    while (!(drv_state.state & drv_state.event_mask)){
	if (poll_events() < 0){
	    drv_state.event_mask = EV_NULL;
	    unlock_cd();
	    return (-EIO);
	}
    }
    drv_state.event_mask = EV_NULL;
    err = (drv_state.state & EV_ERROR) ? -EIO : 0;
    unlock_cd();
    return (err);
}

static int read_cmd_exec(struct cmdpkt *cmd)
{

    if (polling)
	chk_events();
    if (send_param(cmd->param) < 0)
	return (-1);
    drv_state.state = drv_state.state_d = EV_NULL;
    drv_state.event_mask = cmd->event_mask;
    drv_state.state2 = 0;
    drv_state.error = 0;
    drv_state.event_handler = cmd->event_handler;
    cd_outb(cmd_code|cmd->command, CD_CMD); /* issue */
    if (polling){
	/* wait until done */
	while (!(drv_state.state & EV_ERROR)
	       && (drv_state.state & (EV_READ|EV_DMA)) != (EV_READ|EV_DMA)){
	    if (poll_events() < 0){
		drv_state.event_mask = EV_NULL;
		drv_state.event_handler = NULL;
		return (-1);
	    }
	}
	drv_state.event_mask = EV_NULL;
	drv_state.event_handler = NULL;
	if ((drv_state.state & (EV_READ|EV_DMA)) == (EV_READ|EV_DMA))
	    return (0);
	return (drv_state.error);
    }
    return (0);
}

static int send_param(u_char *p)
{
    int n;

#ifdef DEBUG
    printk(DEVICE_NAME ": send_param()\n");
#endif
    /* wait for ready */
    n = 10000;
    while (--n >= 0){
	if (cd_inb(CD_MSTAT) & M_RDY){
	    cd_outb(p[0], CD_PARAM);
	    cd_outb(p[1], CD_PARAM);
	    cd_outb(p[2], CD_PARAM);
	    cd_outb(p[3], CD_PARAM);
	    cd_outb(p[4], CD_PARAM);
	    cd_outb(p[5], CD_PARAM);
	    cd_outb(p[6], CD_PARAM);
	    cd_outb(p[7], CD_PARAM);
	    return (0);
	}
	cdrom_wait();
    }
    return (-1);
}

static void setup_DMA(u_long addr)
{
    unsigned long flags;

    spin_lock_irqsave(&townscd_lock, flags);
    disable_dma(CDROM_DMA);  /* Mask CD-ROM DMA */
    dma_select_ch(CDROM_DMA); /* select CD-ROM DMA chan */
    set_dma_mode(CDROM_DMA, 0x54); /* single, inc, auto, read, byte */
    set_dma_addr(CDROM_DMA, virt_to_phys((void *)addr)); /* set Transfer address */
    set_dma_count(CDROM_DMA, 2048);/* set Transfer count */
#ifdef TEST_MODE2
    set_dma_count(CDROM_DMA, 2336);/* set Transfer count */
#endif
#ifdef TEST_RAW
    set_dma_count(CDROM_DMA, 2340);/* set Transfer count */
#endif
#if 1 /* 1995/09/25 added Cyrix code by hisamitsu(pcs50107@asciinet.or.jp) */
    enable_dma(CDROM_DMA);  /* Enable CD-ROM DMA */
#else
    outb(inb(DMA_MASK) & ~(1 << CDROM_DMA), DMA_MASK);
#endif
    spin_unlock_irqrestore(&townscd_lock, flags);
}

static void cdrom_wait(void)
{
    udelay(300);
}

static int lock_cd(void)
{
    return wait_event_interruptible(cd_wait, !test_and_set_bit(0, &cd_busy));
}

static void unlock_cd(void)
{
    clear_bit(0, &cd_busy);
    wake_up(&cd_wait);
    if (townscd_queue)
	blk_mq_run_hw_queues(townscd_queue, true);
}

static u_char bin2bcd(u_int n)
{
    u_char bcd;

    bcd = (u_char)((n / 10) << 4);
    return (bcd | (u_char)(n % 10));
}

static int bcd2bin(u_char bcd)
{
    return ((bcd >> 4) * 10 + (bcd & 0x0f));
}

static void lsn2time(u_int lsn, u_char *time)
{
    lsn += 150;   /* offset of lsn 0 */
    time[0] = bin2bcd(lsn / 4500); /* minute */
    lsn %= 4500;
    time[1] = bin2bcd(lsn / 75); /* second */
    time[2] = bin2bcd(lsn % 75); /* sector */
}

static u_int time2lsn(struct cd_time *t)
{
    return ((t->minute & 0x7f) * 4500 + t->second * 75 + t->frame - 150);
}

static u_int time2frame(struct cd_time *msf)
{
    return (((msf->minute & 0x7f) * 60 + msf->second) * 75 + msf->frame);
}

static void frame2time(u_int t, struct cd_time *msf)
{
    msf->minute = t / (60 * 75);
    t %= (60 * 75);
    msf->second = t / 75;
    msf->frame = t % 75;
}    
/*---------------------- event handler ----------------------*/

static irqreturn_t on_cdrom_intr(int irq, void *dev_id)
{
    u_char st;

    st = cd_inb(CD_MSTAT);
#ifdef DEBUG
    printk(DEVICE_NAME ": on_cdrom_intr() MSTAT=0x%02x\n", st);
#endif
    if ((st & (M_SIRQ|M_DEI)) == 0){
	printk(DEVICE_NAME "on_cdrom_intr: stray intr. MSTAT=0x%02x\n", st);
	return IRQ_NONE;
    }
    process_events(st);
    return IRQ_HANDLED;
}

static void process_events(u_char st)
{

    while (st & (M_SRQ|M_DEI)){
	process_event(st);
	st = cd_inb(CD_MSTAT);
    }
}

static void process_event(u_char st)
{
    u_char st0;
    u_int mode;
    int (*event_handler)(u_char);
    struct cd_toc2 *toc;
    struct cd_subq *subq;

    cd_outb((st & (M_SIRQ|M_DEI))|ctrl_code, CD_MCTRL); /* clear interrupt */
    if (st & M_DEI){
#ifdef DEBUG
	printk(DEVICE_NAME ": DMA done.\n");
#endif
	drv_state.state |= EV_DMA;
    }
    if (st & M_SRQ){
	stat[0] = st0 = cd_inb(CD_STAT);
	stat[1] = cd_inb(CD_STAT);
	stat[2] = cd_inb(CD_STAT);
	stat[3] = cd_inb(CD_STAT);
#ifdef DEBUG
	printk(DEVICE_NAME ": st = 0x%02x, stat[] = 0x%02x, 0x%02x\n", st, stat[0], stat[1]);
#endif
	switch (st0){
	 case 0x00: /* command accepted */
	     drv_state.state |= EV_ACCEPT;
	     if (stat[1] == 0x09){
		 changed = TRUE;
		 cur_toc.type = 0;
	     }
	     if (drv_state.event_handler)
		 (*drv_state.event_handler)(st0);
	     break;
	 case 0x01: /* command accept error */
#ifdef DEBUG
	     printk(DEVICE_NAME ": command accept error.\n");
#endif
	     drv_state.state |= EV_ERROR;
	     cur_toc.type = 0;
	     if ((event_handler = drv_state.event_handler) != NULL){
		 drv_state.event_handler = NULL;
		 drv_state.error = (*event_handler)(st0);
	     }
	     break;
	 case 0x22: /* data ready */
	     drv_state.state |= EV_DATA;
	     setup_DMA(addr);
	     addr += 2048;
	     cd_outb(DMA_TRANS, CD_TRANS);
	     break;
	 case 0x06: /* read done */
	     drv_state.state |= EV_READ;
	     break;
	 case 0x07: /* CD-DA Play done */
	     cdda_state = CDDA_IDLE;
	     if (drv_state.state & EV_ACCEPT) /* for my request ? */
		 drv_state.state |= EV_PLAY;
	     break;
	 case 0x09: /* Door open */
	     cur_toc.type = 0;
	     drv_state.state |= EV_DOPEN;
	     break;
	 case 0x10: /* Door close, media not exists */
	     cur_toc.type = 0;
	     drv_state.state |= EV_DCLOSE;
	     break;
	 case 0x11: /* Stop done */
	     cdda_state = CDDA_IDLE;
	     drv_state.state |= EV_STOP;
	     break;
	 case 0x12: /* Pause done */
	     cdda_state = CDDA_PAUSE;
	     drv_state.state |= EV_PAUSE;
	     break;
	 case 0x13: /* CD-DA Resume done */
	     cdda_state = CDDA_IDLE;
	     if (drv_state.state & EV_ACCEPT) /* for my request ? */
		 drv_state.state |= EV_RESUME;
	     break;
	 case 0x16: /* TOC read */
	     toc = (struct cd_toc2 *)drv_state.rtn;
	     switch (drv_state.state2){
	      case 0: case 1: case 2:
		  break;
	      default:
		  toc->mode[drv_state.track] = stat[1];
		  switch (stat[1] >> 4){
		   case 0: case 1:
		       mode = 1; break;
		   case 4:
		       mode = 2; break;
		   default:
		       mode = 0;
		  }
		  toc->type |= mode;
	     }
	     break;
	 case 0x17: /* TOC read2 */
	     toc = (struct cd_toc2 *)drv_state.rtn;
	     switch (drv_state.state2){
	      case 0:
		  toc->s_track = bcd2bin(stat[1]);
		  break;
	      case 1:
		  toc->e_track = bcd2bin(stat[1]);
		  drv_state.n_track = toc->e_track - toc->s_track + 1; /* N track */
		  break;
	      case 2:
		  toc->total.minute = bcd2bin(stat[1]);
		  toc->total.second = bcd2bin(stat[2]);
		  toc->total.frame  = bcd2bin(stat[3]);
		  toc->type = 0;
		  drv_state.track = 0; /* current track */
		  break;
	      default:
		  toc->track[drv_state.track].minute = bcd2bin(stat[1]);
		  toc->track[drv_state.track].second = bcd2bin(stat[2]);
		  toc->track[drv_state.track].frame  = bcd2bin(stat[3]);
		  if ((toc->mode[drv_state.track] >> 4) == 0x04) /* data track */
		      toc->track[drv_state.track].minute |= 0x80;
		  drv_state.track++;
	     }
	     if (drv_state.state2 > 2  &&  drv_state.track == drv_state.n_track)
		 drv_state.state |= EV_TOC;
	     drv_state.state2++;
	     break;
	 case 0x18: /* SUBQ read */
	     subq = (struct cd_subq *)drv_state.rtn;
	     subq->ctladr = bcd2bin(stat[1]);
	     subq->track = bcd2bin(stat[2]);
	     subq->index = bcd2bin(stat[3]);
	     break;
	 case 0x19: /* SUBQ read2 */
	     subq = (struct cd_subq *)drv_state.rtn;
	     if (drv_state.state2 == 0){
		 subq->offset.minute = bcd2bin(stat[1]);
		 subq->offset.second = bcd2bin(stat[2]);
		 subq->offset.frame  = bcd2bin(stat[3]);
	     } else {
		 subq->reserv3 = bcd2bin(stat[1]);
		 subq->time.minute = bcd2bin(stat[2]);
		 subq->time.second = bcd2bin(stat[3]);
	     }
	     drv_state.state2++;
	     break;
	 case 0x20: /* SUBQ read3 */
	     subq = (struct cd_subq *)drv_state.rtn;
	     subq->time.frame = bcd2bin(stat[1]);
	     subq->playing = (subq->track > 99) ? FALSE : TRUE;
	     drv_state.state |= EV_SUBQ;
	     break;
	 case 0x21: /* Error */
	     changed = TRUE;
	     cur_toc.type = 0;
	     if (stat[1] != 0x08) /* except media change */
		 drv_state.state |= EV_ERROR;
	     if (stat[1] & 0x80){
		 retry = -1;
	     } else if (stat[1] & 0x20){
		 retry = -1;
	     } else if (stat[1] & 0x40){
		 if (retry < 0)
		     retry = MAXRETRY;
		 else 
		     retry--;
		 if (retry < 0)
		     printk(DEVICE_NAME ":media error, give up\n");
		 else{
		     printk(DEVICE_NAME ":media error, retry.\n");
		     changed = FALSE; /* for retry */
		 }
	     }
	     switch (stat[1] & 0x0f){
	      case 0x05:
		  printk(DEVICE_NAME ":read audio track\n");
		  retry = -1;
		  break;
	      case 0x07:
		  ready = FALSE;
		  printk(DEVICE_NAME ":not ready.\n");
		  retry = -1;
		  break;
	      case 0x08: /* media change */
		  drv_state.state |= EV_CHANGE;
		  printk(KERN_INFO DEVICE_NAME ": media change.\n");
		  retry = -1;
		  break;
	      case 0x0f:
		  if (retry < 0)
		      retry = MAXRETRY;
		  else 
		      retry--;
		  if (retry < 0)
		      printk(DEVICE_NAME ":abend, give up\n");
		  else{
		      printk(DEVICE_NAME ":abend, retry.\n");
		      changed = FALSE; /* for retry */
		  }
		  break;
	      default:
		  if (!(stat[1] & 0xe0)){
		      printk(DEVICE_NAME ":Error, stat = 0x%02x 0x%02x 0x%02x 0x%02x\n", 
			     stat[0], stat[1], stat[2], stat[3]);
		      retry = -1;
		  }
	     }
	     if ((event_handler = drv_state.event_handler) != NULL){
		 drv_state.event_handler = NULL;
		 drv_state.error = (*event_handler)(st0);
	     }
	     break;
	 case 0xff: /* ? */
#ifdef DEBUG
	     printk(DEVICE_NAME ":0xff, stat = %02x %02x %02x %02x\n",
		    stat[0], stat[1], stat[2], stat[3]);
#endif
	     break;
	 default:
	     printk(DEVICE_NAME ": illegal data_intr stat = 0x%02x 0x%02x 0x%02x 0x%02x\n", 
		    stat[0], stat[1], stat[2], stat[3]);
	     if ((event_handler = drv_state.event_handler) != NULL){
		 drv_state.event_handler = NULL;
		 drv_state.error = (*event_handler)(st0);
	     }
	}
    }
    if (!polling){
	if ((drv_state.state & (EV_READ|EV_DMA)) == (EV_READ|EV_DMA)){
	    drv_state.state = drv_state.state_d = EV_NULL;
	    drv_state.event_handler = NULL;
	    read_done();
	}
	if ((drv_state.state_d ^ drv_state.state) & drv_state.event_mask){
	    drv_state.state_d = drv_state.state;
#if 0
	    if (exec_wait)
#endif
		wake_up(&exec_wait);
	}
    }
}

static int townscd_wait_event(void)
{
    u_char st;

    /* timeout check must be added. */
    while (!((st = cd_inb(CD_MSTAT)) & (M_SRQ|M_DEI)))
	;
    return (st);
}

static int poll_events(void)
{
    int st;

    if ((st = townscd_wait_event()) < 0)
	return (-1);
    process_events(st);
    return (0);
}

static void chk_events(void)
{
    process_events(cd_inb(CD_MSTAT));
}

static int cdrom_reset(void)
{  
    ctrl_code = 0x00;
    cd_outb(M_SMIC|M_DEIC|M_SRST, CD_MCTRL);
    cdrom_wait();
    cd_outb(0, CD_MCTRL);
    mdelay(2000); /* wait for drive ready, 2 sec */
    chk_events();
    cdrom_wait();
    cd_outb(M_SMIC|M_DEIC, CD_MCTRL);
    cdrom_wait();
    return (0);
}


/*------------------------------------------------------------------------*/

static int autolock = TRUE;
static int reset = TRUE;
static int open_count;

static struct cd_subq last_subq;

static int towns_cdrom_ioctl(struct block_device *bdev, blk_mode_t mode,
			     unsigned int cmd, unsigned long arg)
{
    void __user *argp = (void __user *)arg;
    int err, n;
    u_int info;
    struct cdda_play playinfo;
    struct cd_time *trk;
    struct cd_time end_time;
    /* for PC/AT API */
    int t;
    struct cdrom_msf msf;
    struct cdrom_ti ti;
    struct cdrom_tochdr tochdr;
    struct cdrom_tocentry tocentry;
    struct cdrom_subchnl subchnl;
    struct cdrom_volctrl volctrl;

    if (MINOR(bdev->bd_dev) != 0)
	return (-ENXIO);
    switch (cmd & 0xffff){
     case CDROMRESET:
	 return (cdrom_reset());
     case CDIOCPLAY:
	 if (!access_ok(argp, sizeof playinfo))
	     return -EFAULT;
	 if (copy_from_user(&playinfo, argp, sizeof playinfo))
	     return -EFAULT;
	 return (cdrom_play(&playinfo, cmd & CDIOCBLOCK));
     case CDROMPLAYMSF:
	 if (!access_ok(argp, sizeof msf))
	     return -EFAULT;
	 if (copy_from_user(&msf, argp, sizeof msf))
	     return -EFAULT;
	 playinfo.start.minute = msf.cdmsf_min0;
	 playinfo.start.second = msf.cdmsf_sec0;
	 playinfo.start.frame = msf.cdmsf_frame0;
	 playinfo.end.minute = msf.cdmsf_min1;
	 playinfo.end.second = msf.cdmsf_sec1;
	 playinfo.end.frame  = msf.cdmsf_frame1;
	 playinfo.count = 1;
	 return (cdrom_play(&playinfo, 0));
     case CDROMPLAYTRKIND:
	 if (!access_ok(argp, sizeof ti))
	     return -EFAULT;
	 if (copy_from_user(&ti, argp, sizeof ti))
	     return -EFAULT;
	 cdrom_setstate();
	 if (cur_toc.type == 0  &&  (err = cdrom_toc(&cur_toc)) != 0)
	     return (err);
	 if (ti.cdti_trk0 < cur_toc.s_track  ||  cur_toc.e_track < ti.cdti_trk1)
	     return (-EINVAL);
	 playinfo.start = cur_toc.track[ti.cdti_trk0 - cur_toc.s_track];
	 playinfo.start.minute &= 0x7f;
	 if (ti.cdti_trk1 < cur_toc.e_track)
	     frame2time(time2frame(&cur_toc.track[ti.cdti_trk1-cur_toc.s_track+1])-1, &end_time);
	 else
	     frame2time(time2frame(&cur_toc.total)-1, &end_time);
	 playinfo.end = end_time;
	 playinfo.count = 1;
	 return (cdrom_play(&playinfo, 0));
     case CDIOCPAUSE:
     case CDROMPAUSE:
	 return (cdrom_pause());
     case CDIOCRESUME:
	 return (cdrom_resume(cmd & CDIOCBLOCK));
     case CDROMRESUME:
	 return (cdrom_resume(0));
     case CDIOCSTOP:
     case CDROMSTOP:
	 return (cdrom_stop());
     case CDROMSTART:
	 return (0);
     case CDROMEJECT:
	 arg = CDIOCDOOR_OPEN;
	 fallthrough;
     case CDIOCDOOR:
	 if (arg == CDIOCDOOR_OPEN  &&  open_count > 1) /* exclude myself */
	     return (-EBUSY);
	 return (cdrom_door(arg));
     case CDROMCLOSETRAY:
	 return (cdrom_door(CDIOCDOOR_CLOSE));
     case CDROMEJECT_SW:
	 return (cdrom_door(arg ? CDIOCDOOR_UNLOCK : CDIOCDOOR_LOCK));
     case CDIOCDELAY:
	 return (cdrom_delay(arg));
     case CDIOCTOC:
	 cdrom_setstate();
	 if (cur_toc.type == 0  &&  (err = cdrom_toc(&cur_toc)) != 0)
	     return (err);
	 if (!access_ok(argp, sizeof (struct cd_toc)))
	     return -EFAULT;
	 if (copy_to_user(argp, &cur_toc, sizeof (struct cd_toc)))
	     return -EFAULT;
	 return (0);
     case CDROMREADTOCHDR:
	 cdrom_setstate();
	 if (cur_toc.type == 0  &&  (err = cdrom_toc(&cur_toc)) != 0)
	     return (err);
	 tochdr.cdth_trk0 = cur_toc.s_track;
	 tochdr.cdth_trk1 = cur_toc.e_track;
	 if (!access_ok(argp, sizeof tochdr))
	     return -EFAULT;
	 if (copy_to_user(argp, &tochdr, sizeof tochdr))
	     return -EFAULT;
	 return (0);
     case CDROMREADTOCENTRY:
	 if (!access_ok(argp, sizeof tocentry))
	     return -EFAULT;
	 if (copy_from_user(&tocentry, argp, sizeof tocentry))
	     return -EFAULT;
	 if (cur_toc.type == 0  &&  (err = cdrom_toc(&cur_toc)) != 0)
	     return (err);
	 if (!access_ok(argp, sizeof tocentry))
	     return -EFAULT;
	 if (tocentry.cdte_track == CDROM_LEADOUT){
	     trk = &cur_toc.total;
	     tocentry.cdte_adr = 0;
	     tocentry.cdte_ctrl = 0;
	 } else {
	     if (tocentry.cdte_track < cur_toc.s_track  ||  cur_toc.e_track < tocentry.cdte_track)
		 return (-EINVAL);
	     t = tocentry.cdte_track - cur_toc.s_track;
	     trk = &cur_toc.track[t];
	     tocentry.cdte_adr = cur_toc.mode[t];
	     tocentry.cdte_ctrl = cur_toc.mode[t] >> 4;
	 }
	 if (tocentry.cdte_format == CDROM_LBA)
	     tocentry.cdte_addr.lba = time2lsn(trk);
	 else if (tocentry.cdte_format == CDROM_MSF){
	     tocentry.cdte_addr.msf.minute = trk->minute & 0x7f;
	     tocentry.cdte_addr.msf.second = trk->second;
	     tocentry.cdte_addr.msf.frame  = trk->frame;
	 } else
	     return (-EINVAL);
	 if (copy_to_user(argp, &tocentry, sizeof tocentry))
	     return -EFAULT;
	 return (0);
     case CDIOCSUBQ:
	 if (!access_ok(argp, sizeof n))
	     return -EFAULT;
	 if (copy_from_user(&n, argp, sizeof(int)))
	     return -EFAULT;
	 if (cdrom_subq(n, &last_subq) != 0)
	     return (-EIO);
	 if (!access_ok(argp, sizeof (struct cd_subq)))
	     return -EFAULT;
	 if (copy_to_user(argp, &last_subq, sizeof last_subq))
	     return -EFAULT;
	 return (0);
     case CDROMSUBCHNL:
	 if (!access_ok(argp, sizeof subchnl))
	     return -EFAULT;
	 if (copy_from_user(&subchnl, argp, sizeof subchnl))
	     return -EFAULT;
	 if (cdrom_subq(1 /* Q channel */, &last_subq) <  0)
	     return (-EIO);
	 if (last_subq.playing)
	     subchnl.cdsc_audiostatus = CDROM_AUDIO_PLAY;
	 else if (cdda_state == CDDA_PAUSE)
	     subchnl.cdsc_audiostatus = CDROM_AUDIO_PAUSED;
	 else 
	     subchnl.cdsc_audiostatus = CDROM_AUDIO_NO_STATUS;
	 subchnl.cdsc_adr = 0;
	 subchnl.cdsc_ctrl = 0;
	 subchnl.cdsc_trk = last_subq.track;
	 subchnl.cdsc_ind = 0;
	 if (subchnl.cdsc_format == CDROM_LBA){
	     subchnl.cdsc_absaddr.lba = time2lsn(&last_subq.time);
	     subchnl.cdsc_reladdr.lba = time2lsn(&last_subq.offset);
	 } else {
	     subchnl.cdsc_format = CDROM_MSF;
	     subchnl.cdsc_absaddr.msf.minute = last_subq.time.minute;
	     subchnl.cdsc_absaddr.msf.second = last_subq.time.second;
	     subchnl.cdsc_absaddr.msf.frame  = last_subq.time.frame;
	     subchnl.cdsc_reladdr.msf.minute = last_subq.offset.minute;
	     subchnl.cdsc_reladdr.msf.second = last_subq.offset.second;
	     subchnl.cdsc_reladdr.msf.frame  = last_subq.offset.frame;
	 }
	 if (!access_ok(argp, sizeof subchnl))
	     return -EFAULT;
	 if (copy_to_user(argp, &subchnl, sizeof subchnl))
	     return -EFAULT;
	 return (0);
     case CDIOCINFO:
	 info = 0x00;
	 if (!(drive_capability & EN_DOOR))
	     info |= CDIOCINFO_DOOR;
	 if (copy_to_user(argp, &info, sizeof(int)))
	     return -EFAULT;
	 return (0);
     case CDROMVOLCTRL:
	 if (!access_ok(argp, sizeof volctrl))
	     return -EFAULT;
	 if (copy_from_user(&volctrl, argp, sizeof volctrl))
	     return -EFAULT;
	 /* not implemented yet. */
	 return (0);
     case CDROMVOLREAD:
	 return (-EINVAL);
     case CDROMMULTISESSION:
     case CDROM_GET_UPC:
     case CDROMREADMODE1:
     case CDROMREADMODE2:
     case CDROMREADALL:
     case CDROMREADAUDIO:
     case CDROMPLAYBLK:
	 return (-EINVAL);
     default:
	 printk(DEVICE_NAME ":unknown IOCTL 0x%x\n", cmd);
	 return (-EINVAL);
    }
    return (0);
}

static void towns_cdrom_update_capacity(struct gendisk *disk)
{
    u_int frames;

    if (cur_toc.type == 0 && cdrom_toc(&cur_toc) != 0){
	set_capacity(disk, 0);
	return;
    }
    frames = time2frame(&cur_toc.total);
    if (frames > 150)   /* 150-frame (2 second) lead-in offset */
	set_capacity(disk, (frames - 150) * 4);  /* 2048B frame = 4 sectors */
    else
	set_capacity(disk, 0);
}

static int towns_cdrom_open(struct gendisk *disk, blk_mode_t mode)
{
    if (mode & BLK_OPEN_WRITE)
	return -EROFS;

    if (disk->first_minor != 0)
	return -ENXIO;

    ready = TRUE;
    disk_check_media_change(disk);
    towns_cdrom_update_capacity(disk);
    if (!ready)
	return -EBUSY;

    if (!open_count++){
	if (autolock)
	    cdrom_door(CDIOCDOOR_LOCK);
    }
    return 0;
}

static void towns_cdrom_release(struct gendisk *disk)
{
    if (--open_count == 0){
	if (autolock)
	    cdrom_door(CDIOCDOOR_UNLOCK);
    }
}

static unsigned int towns_cdrom_check_events(struct gendisk *disk, unsigned int clearing)
{
    if (cdrom_setstate() < 0){
	changed = TRUE;
	cur_toc.type = 0;
    }

    if (changed){
	changed = FALSE;
	towns_cdrom_update_capacity(disk);
	return DISK_EVENT_MEDIA_CHANGE;
    }
    return 0;
}

static struct block_device_operations townscd_fops = {
    .owner		=	THIS_MODULE,
    .open		=	towns_cdrom_open,
    .release		=	towns_cdrom_release,
    .ioctl		=	towns_cdrom_ioctl,
    .check_events	=	towns_cdrom_check_events,
};

#ifndef MODULE
void townscd_setup(char *str, int *ints)
{
    char *p;

    while (str != NULL){
	if ((p = strchr(str, ',')) != NULL)
	    *p++ = '\0';
	if (strcmp(str, "polling") == 0)
	    polling = TRUE;
	else if (strcmp(str, "noreset") == 0)
	    reset = FALSE;
	else if (strcmp(str, "noautolock") == 0)
	    autolock = FALSE;
	str = p;
    }
}
#endif /* !MODULE */

static int towns_cd_init(void) /* from ll_rw_blk.c */
{
    int err;

    /* check I/O ports */
    if (!request_region(CD_MCTRL, CD_IOLEN, REGIST_NAME)){
	printk(DEVICE_NAME ":Can't use ioports\n");
	goto errout0;
    }

    /* alloc DMA buffer */
    if ((cdbuf = kzalloc(sizeof(*cdbuf), GFP_DMA)) == NULL){
	printk(DEVICE_NAME ":Can't alloc buffer.\n");
	goto errout1;
    }
    /* obtain IRQ */
    if (request_irq(CDROM_IRQ, on_cdrom_intr, 0x0, REGIST_NAME, NULL)){
	printk(DEVICE_NAME ":Can't use IRQ%d\n", CDROM_IRQ);
	goto errout2;
    }
    /* obtain DMA channel */
    if (request_dma(CDROM_DMA, REGIST_NAME)){
	printk(DEVICE_NAME ":Can't use DMA%d\n", CDROM_DMA);
	goto errout3;
    }

    /* reset CD-ROM sub system */
    if (reset)
	cdrom_reset();
    else {
	chk_events();
	cdrom_wait();
	cd_outb(M_SMIC|M_DEIC, CD_MCTRL);
	cdrom_wait();
    }

    /* setup controller */
    if (cdrom_setstate() < 0){  /* not found ? (probing in polling mode) */
	printk(DEVICE_NAME ": can't detect CD-ROM drive.\n");
	goto errout4;
    }

    if (polling){
	printk(KERN_INFO DEVICE_NAME ": detected, polling mode.\n");
	ctrl_code = 0x00;
	cmd_code = CMD_STAT;
    } else {
	printk(KERN_INFO DEVICE_NAME ": detected at IRQ%d\n", CDROM_IRQ);
	ctrl_code = M_SMIM|M_DEIM;
	cmd_code = CMD_IRQ|CMD_STAT;
    }
    drive_capability = ((inb(0x4c8) & 0xff) << 8) | (inb(0x4b0) & 0xff);
#ifdef DEBUG
    printk(DEVICE_NAME ":capability = 0x%04x\n", drive_capability);
#endif
    open_count = 0;
    changed = FALSE;
    cdbuf->lsn = -1; /* invalidate buffer */

    if (blk_mq_alloc_sq_tag_set(&townscd_tag_set, &townscd_mq_ops, 2,0)) {
	printk(DEVICE_NAME ": can't allocate tag set.\n");
	goto errout4;
    }

    townscd_gendisk = blk_mq_alloc_disk(&townscd_tag_set, NULL, NULL);
    if (IS_ERR(townscd_gendisk)) {
	printk(DEVICE_NAME ": can't allocate disk");
	goto out1;
    }

    townscd_gendisk->major = MAJOR_NR;
    townscd_gendisk->first_minor = 0;
    townscd_gendisk->minors = 1;
    townscd_gendisk->fops = &townscd_fops;
    townscd_gendisk->events |= DISK_EVENT_MEDIA_CHANGE;
    sprintf(townscd_gendisk->disk_name, REGIST_NAME);

    townscd_queue = townscd_gendisk->queue;

    err = add_disk(townscd_gendisk);
    if (err) {
	printk(DEVICE_NAME ": can't add disk (%d).\n", err);
	put_disk(townscd_gendisk);
	return err;
    }

    cd_outb(ctrl_code, CD_MCTRL);
    return 0;

 out1:
    unregister_blkdev(MAJOR_NR, REGIST_NAME);

 errout4:
    free_dma(CDROM_DMA);
 errout3:
    free_irq(CDROM_IRQ, NULL);
 errout2:
    kfree(cdbuf);
 errout1:
    release_region(CD_MCTRL, CD_IOLEN);
 errout0:
    return -EIO;
}

static void __exit towns_cd_exit(void)
{
    cd_outb(0, CD_MCTRL); /* disable interrupt */
    del_gendisk(townscd_gendisk);
    put_disk(townscd_gendisk);

    unregister_blkdev(MAJOR_NR, REGIST_NAME);

    free_dma(CDROM_DMA);
    free_irq(CDROM_IRQ, NULL);
    kfree(cdbuf);
    release_region(CD_MCTRL, CD_IOLEN);
    printk(KERN_INFO REGIST_NAME " module released.\n");
}

module_init(towns_cd_init);
module_exit(towns_cd_exit);

MODULE_DESCRIPTION("TOWNS CD-ROM driver for LINUX");
MODULE_LICENSE("GPL");
