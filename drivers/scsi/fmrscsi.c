// SPDX-License-Identifier: GPL-2.0
/*
 * fmrscsi: Fujitsu FMR SCSI host adapter.
 *
 * The adapter is a byte-at-a-time initiator: 0xc30 is an eight bit data
 * register and 0xc32 carries the control bits when written and the SCSI bus
 * status when read.  Every access to the data register pulses ACK for the
 * byte just moved, so a command is run by polling REQ and handshaking one
 * byte at a time; the adapter raises IRQ8 on every REQ edge in the command,
 * status and message phases and has no acknowledge register, so this driver
 * masks the interrupt and stays polled.
 *
 * Control bits (write, 0xc32):
 *	0x80	WEN, enable the SEL/ATN/RST outputs and the data register
 *	0x40	interrupt mask
 *	0x10	ATN
 *	0x04	SEL
 *	0x02	DMAE, feed REQ to the uPD71071
 *	0x01	RST
 * Status bits (read, 0xc32):
 *	0x80	REQ	0x40 IO	0x20 MSG	0x10 CD
 *	0x08	BSY	0x02 INT	0x01 parity error
 *
 * A command is: put the target's id bit on the data register, assert
 * SEL, wait for BSY, drop SEL to enter the command phase, hand over the
 * CDB, then follow the phases (data out, data in, status, message in) until
 * the bus goes free again.
 *
 * Register numbers and handshake come from the cscp-linux fmr70 machine
 * (src/vm/fmr50/scsi.cpp, src/vm/scsi_host.cpp, src/vm/scsi_dev.cpp) and have
 * not been checked against FMR hardware documentation.
 */

#include <linux/delay.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/scatterlist.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>

#include <scsi/scsi.h>
#include <scsi/scsi_cmnd.h>
#include <scsi/scsi_device.h>
#include <scsi/scsi_host.h>

#include <asm/fmr.h>

#define FMR_SCSI_STATUS_REQ	0x80
#define FMR_SCSI_STATUS_IO	0x40
#define FMR_SCSI_STATUS_MSG	0x20
#define FMR_SCSI_STATUS_CD	0x10
#define FMR_SCSI_STATUS_BSY	0x08
#define FMR_SCSI_STATUS_INT	0x02
#define FMR_SCSI_STATUS_PERR	0x01

#define FMR_SCSI_CTRL_WEN	0x80
#define FMR_SCSI_CTRL_IMSK	0x40
#define FMR_SCSI_CTRL_ATN	0x10
#define FMR_SCSI_CTRL_SEL	0x04
#define FMR_SCSI_CTRL_DMAE	0x02
#define FMR_SCSI_CTRL_RST	0x01

#define FMR_SCSI_DRIVER_NAME	"fmrscsi"

/* Polls of the status register before a phase is declared stuck. */
#define FMR_SCSI_POLLS		200000

/* A target that is there answers the selection well inside 100 ms. */
#define FMR_SCSI_SELECT_POLLS	50000

/* The target needs SEL held for a while before it answers. */
#define FMR_SCSI_SELECT_US	30

struct fmr_scsi {
	struct Scsi_Host *shost;
	struct work_struct work;
	struct scsi_cmnd *cmd;
	spinlock_t lock;		/* protects cmd */
};

static struct workqueue_struct *fmr_scsi_wq;

static inline u8 fmr_scsi_status(void)
{
	return inb(FMR_SCSI_CTRL);
}

static inline void fmr_scsi_ctrl(u8 value)
{
	outb(value, FMR_SCSI_CTRL);
}

static inline u8 fmr_scsi_data_in(void)
{
	return inb(FMR_SCSI_DATA);
}

static inline void fmr_scsi_data_out(u8 value)
{
	outb(value, FMR_SCSI_DATA);
}

/*
 * Wait until the status register matches: @set bits must be set and @clear
 * bits must be clear.  Returns 0 and the last status read, or -ETIMEDOUT.
 */
static int fmr_scsi_wait_polls(int polls, u8 set, u8 clear, u8 *status)
{
	int i;

	for (i = 0; i < polls; i++) {
		u8 st = fmr_scsi_status();

		if ((st & set) == set && (st & clear) == 0) {
			if (status)
				*status = st;
			return 0;
		}
		cpu_relax();
	}

	if (status)
		*status = fmr_scsi_status();
	return -ETIMEDOUT;
}

static int fmr_scsi_wait(u8 set, u8 clear, u8 *status)
{
	return fmr_scsi_wait_polls(FMR_SCSI_POLLS, set, clear, status);
}

static void fmr_scsi_reset_bus(void)
{
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN | FMR_SCSI_CTRL_RST);
	udelay(10);
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN);
	udelay(10);
}

static int fmr_scsi_select(struct scsi_cmnd *cmd)
{
	u8 status;

	/*
	 * Address the target: one bit, no initiator id on this bus.  The
	 * data register only reaches the bus while WEN is set, so it has to
	 * be turned on before the id byte, not with SEL.
	 */
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN);
	fmr_scsi_data_out(1 << cmd->device->id);
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN | FMR_SCSI_CTRL_SEL);

	udelay(FMR_SCSI_SELECT_US);
	if (fmr_scsi_wait_polls(FMR_SCSI_SELECT_POLLS, FMR_SCSI_STATUS_BSY, 0,
				&status))
		return -ENODEV;

	/* Dropping SEL starts the command phase. */
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN);

	return 0;
}

static int fmr_scsi_send_cdb(struct scsi_cmnd *cmd)
{
	int i;

	for (i = 0; i < cmd->cmd_len; i++) {
		u8 status;

		if (fmr_scsi_wait(FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD,
				  FMR_SCSI_STATUS_IO, &status))
			return -ETIMEDOUT;
		fmr_scsi_data_out(cmd->cmnd[i]);
	}

	return 0;
}

/*
 * Follow the data phase until it ends, moving whatever the target asks for.
 * Returns the number of bytes moved and the status of the transition, or a
 * negative error if a byte never arrived.
 */
static int fmr_scsi_data_phase(struct scsi_cmnd *cmd, unsigned int *moved,
			       u8 *status)
{
	unsigned int left = scsi_bufflen(cmd);
	unsigned int done = 0;
	struct scatterlist *sg;
	bool finished = false;
	int i;

	*moved = 0;

	scsi_for_each_sg(cmd, sg, scsi_sg_count(cmd), i) {
		unsigned int len = min_t(unsigned int, sg->length, left - done);
		char *base, *p;

		if (!len)
			break;

		base = kmap_local_page(sg_page(sg));
		p = base + sg->offset;

		while (len--) {
			u8 st;

			if (fmr_scsi_wait(FMR_SCSI_STATUS_REQ, 0, &st)) {
				kunmap_local(base);
				*moved = done;
				return -ETIMEDOUT;
			}

			/* A short transfer turns into the status phase. */
			if (st & FMR_SCSI_STATUS_CD) {
				*status = st;
				finished = true;
				break;
			}

			if (st & FMR_SCSI_STATUS_IO)
				*p = fmr_scsi_data_in();
			else
				fmr_scsi_data_out(*p);
			p++;
			done++;
		}

		kunmap_local(base);
		if (finished)
			break;
	}

	*moved = done;
	return 0;
}

static int fmr_scsi_status_phase(u8 *status)
{
	u8 st;

	/* Either the data phase ended on its own or it stopped early. */
	if (fmr_scsi_wait(FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD,
			  FMR_SCSI_STATUS_MSG, &st))
		return -ETIMEDOUT;
	if (!(st & FMR_SCSI_STATUS_IO))
		return -EPROTO;

	*status = fmr_scsi_data_in();

	/* Command complete message, then the bus goes free. */
	if (fmr_scsi_wait(FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD |
			  FMR_SCSI_STATUS_MSG, 0, &st))
		return -ETIMEDOUT;
	if (!(st & FMR_SCSI_STATUS_IO))
		return -EPROTO;
	fmr_scsi_data_in();

	if (fmr_scsi_wait(0, FMR_SCSI_STATUS_BSY, &st))
		return -ETIMEDOUT;

	return 0;
}

static void fmr_scsi_run_command(struct fmr_scsi *host, struct scsi_cmnd *cmd)
{
	unsigned int moved = 0;
	u8 status = 0;
	const char *phase;
	int err;

	err = fmr_scsi_select(cmd);
	if (err) {
		/* Nothing is listening on that id; that is not an error. */
		scsi_set_resid(cmd, scsi_bufflen(cmd));
		cmd->result = DID_NO_CONNECT << 16;
		return;
	}

	phase = "command";
	err = fmr_scsi_send_cdb(cmd);
	if (err)
		goto stuck;

	phase = "data";
	err = fmr_scsi_data_phase(cmd, &moved, &status);
	if (err)
		goto stuck;

	phase = "status";
	err = fmr_scsi_status_phase(&status);
	if (err)
		goto stuck;

	scsi_set_resid(cmd, scsi_bufflen(cmd) - moved);
	cmd->result = (DID_OK << 16) | status;

	return;

stuck:
	dev_warn(&host->shost->shost_gendev,
		 "stuck in the %s phase, status 0x%02x, %u bytes moved\n",
		 phase, fmr_scsi_status(), moved);
	dev_warn(&host->shost->shost_gendev, "cdb %*phN\n",
		 cmd->cmd_len, cmd->cmnd);
}

static void fmr_scsi_work(struct work_struct *work)
{
	struct fmr_scsi *host = container_of(work, struct fmr_scsi, work);
	struct scsi_cmnd *cmd;
	unsigned long flags;

	spin_lock_irqsave(&host->lock, flags);
	cmd = host->cmd;
	host->cmd = NULL;
	spin_unlock_irqrestore(&host->lock, flags);

	if (!cmd)
		return;

	fmr_scsi_run_command(host, cmd);
	scsi_done(cmd);
}

static int fmr_scsi_queuecommand(struct Scsi_Host *shost,
				 struct scsi_cmnd *cmd)
{
	struct fmr_scsi *host = shost_priv(shost);
	unsigned long flags;

	spin_lock_irqsave(&host->lock, flags);
	if (host->cmd) {
		spin_unlock_irqrestore(&host->lock, flags);
		return SCSI_MLQUEUE_HOST_BUSY;
	}
	host->cmd = cmd;
	spin_unlock_irqrestore(&host->lock, flags);

	queue_work(fmr_scsi_wq, &host->work);

	return 0;
}

static int fmr_scsi_abort(struct scsi_cmnd *cmd)
{
	return SUCCESS;
}

static int fmr_scsi_device_reset(struct scsi_cmnd *cmd)
{
	fmr_scsi_reset_bus();

	return SUCCESS;
}

static int fmr_scsi_host_reset(struct scsi_cmnd *cmd)
{
	fmr_scsi_reset_bus();

	return SUCCESS;
}

static const char *fmr_scsi_info(struct Scsi_Host *shost)
{
	return "Fujitsu FMR SCSI interface (polled, 8 bit)";
}

static struct scsi_host_template fmr_scsi_template = {
	.module			= THIS_MODULE,
	.proc_name		= FMR_SCSI_DRIVER_NAME,
	.name			= "FMR SCSI",
	.info			= fmr_scsi_info,
	.queuecommand		= fmr_scsi_queuecommand,
	.eh_abort_handler	= fmr_scsi_abort,
	.eh_device_reset_handler = fmr_scsi_device_reset,
	.eh_host_reset_handler	= fmr_scsi_host_reset,
	.can_queue		= 1,
	.this_id		= 7,
	.sg_tablesize		= 32,
	.cmd_per_lun		= 1,
	.max_sectors		= 128,
};

static int __init fmr_scsi_init(void)
{
	struct fmr_scsi *host;
	struct Scsi_Host *shost;

	shost = scsi_host_alloc(&fmr_scsi_template, sizeof(*host));
	if (!shost)
		return -ENOMEM;

	host = shost_priv(shost);
	spin_lock_init(&host->lock);
	INIT_WORK(&host->work, fmr_scsi_work);
	host->shost = shost;

	fmr_scsi_wq = alloc_ordered_workqueue(FMR_SCSI_DRIVER_NAME, 0);
	if (!fmr_scsi_wq) {
		scsi_host_put(shost);
		return -ENOMEM;
	}

	/* Mask the interrupt: this driver polls instead. */
	fmr_scsi_reset_bus();
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN);

	shost->irq = 0;
	shost->max_lun = 1;
	shost->max_id = 7;

	if (scsi_add_host(shost, NULL)) {
		destroy_workqueue(fmr_scsi_wq);
		scsi_host_put(shost);
		return -ENODEV;
	}

	scsi_scan_host(shost);

	return 0;
}

device_initcall(fmr_scsi_init);

MODULE_DESCRIPTION("Fujitsu FMR SCSI host adapter");
MODULE_LICENSE("GPL");
