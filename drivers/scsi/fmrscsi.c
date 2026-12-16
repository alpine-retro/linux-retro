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
#include <linux/completion.h>
#include <linux/interrupt.h>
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

/* The adapter's request line is wired to DMA channel 1. */
#define FMR_SCSI_DMA_CHANNEL	1
#define FMR_SCSI_DMA_MAX	(64 * 1024)
#define FMR_SCSI_IRQ		8

/* A seek on an FMR-era disk is not fast; the midlayer allows 30 s. */
#define FMR_SCSI_PHASE_TIMEOUT_MS	10000

/* A target that is there answers the selection well inside 200 ms. */
#define FMR_SCSI_SELECT_TIMEOUT_MS	200

/* How long a byte wait trusts the interrupt before it polls. */
#define FMR_SCSI_BYTE_SLICE_MS		20

/* Gap after a byte, so REQ is high for the next one and not the last. */
#define FMR_SCSI_BYTE_US	2

/* The target needs SEL held for a while before it answers. */
#define FMR_SCSI_SELECT_US	30

struct fmr_scsi {
	struct Scsi_Host *shost;
	struct work_struct work;
	struct scsi_cmnd *cmd;
	spinlock_t lock;		/* protects cmd and the pumped byte */
	struct completion byte_done;
	u8 byte;			/* status or message byte, one at a time */
	bool byte_valid;
	const u8 *pump_out;		/* CDB being handed to the target */
	unsigned int pump_len, pump_pos;
	void *dma_buf;			/* bounce buffer below 16 MiB */
	dma_addr_t dma_addr;
	unsigned int dma_size;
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

/*
 * The adapter latches a request edge for the DMA controller and only passes
 * it on while DMAE is set, so DMAE has to be on before a phase starts, not
 * when the transfer is set up.  The controller's channel stays masked until
 * fmr_dma_start() gives it a buffer, so an enabled request line does nothing
 * while the driver is handshaking bytes itself.
 */
static inline void fmr_scsi_ctrl_enable(void)
{
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN | FMR_SCSI_CTRL_DMAE);
}

/*
 * Same, with the adapter's interrupt let through.  Only the status and
 * message phases raise it - a data phase asserts DRQ instead - so the line
 * is armed for exactly the stretch that ends a command.  The command phase
 * stays muted: its request wants a byte *written*, which the handler has no
 * state to do.
 */
static inline void fmr_scsi_ctrl_armed(void)
{
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN | FMR_SCSI_CTRL_DMAE |
		      FMR_SCSI_CTRL_IMSK);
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
 *
 * The timeout is wall time, not a poll count: a data phase starts only after
 * the drive has finished seeking, and the emulated drive models a few
 * milliseconds per cylinder.
 */
static int fmr_scsi_wait(unsigned long timeout_ms, u8 set, u8 clear,
			 u8 *status)
{
	unsigned long deadline = jiffies + msecs_to_jiffies(timeout_ms);

	for (;;) {
		u8 st = fmr_scsi_status();

		if ((st & set) == set && (st & clear) == 0) {
			if (status)
				*status = st;
			return 0;
		}
		if (time_after_eq(jiffies, deadline))
			break;
		cpu_relax();
	}

	if (status)
		*status = fmr_scsi_status();
	return -ETIMEDOUT;
}

/*
 * REQ only drops for about one clock after the acknowledge and rises again a
 * microsecond later, so a poll of the status register cannot see the low
 * level.  Space the bytes instead: writing the next one while the target
 * still holds REQ high from the byte before makes it swallow that byte and
 * the phase loses sync.
 */
static inline void fmr_scsi_byte_gap(void)
{
	udelay(FMR_SCSI_BYTE_US);
}

static void fmr_scsi_reset_bus(void)
{
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN | FMR_SCSI_CTRL_DMAE |
		      FMR_SCSI_CTRL_RST);
	udelay(10);
	fmr_scsi_ctrl_enable();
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
	fmr_scsi_ctrl_enable();
	fmr_scsi_data_out(1 << cmd->device->id);
	fmr_scsi_ctrl(FMR_SCSI_CTRL_WEN | FMR_SCSI_CTRL_DMAE |
		      FMR_SCSI_CTRL_SEL);

	udelay(FMR_SCSI_SELECT_US);
	if (fmr_scsi_wait(FMR_SCSI_SELECT_TIMEOUT_MS, FMR_SCSI_STATUS_BSY, 0,
			  &status))
		return -ENODEV;

	/* Dropping SEL starts the command phase. */
	fmr_scsi_ctrl_enable();

	return 0;
}

/*
 * Hand the CDB over one byte at a time.  The handler takes the byte as soon
 * as the target asks for it, which is the same handshake the poll does; the
 * poll is what covers the first byte, whose request usually rises before the
 * line is armed.
 */
static int fmr_scsi_send_cdb(struct fmr_scsi *host, struct scsi_cmnd *cmd)
{
	unsigned long deadline = jiffies + msecs_to_jiffies(FMR_SCSI_PHASE_TIMEOUT_MS);
	unsigned long flags;

	spin_lock_irqsave(&host->lock, flags);
	host->pump_out = cmd->cmnd;
	host->pump_len = cmd->cmd_len;
	host->pump_pos = 0;
	spin_unlock_irqrestore(&host->lock, flags);

	fmr_scsi_ctrl_armed();

	for (;;) {
		u8 st;

		wait_for_completion_timeout(&host->byte_done,
					    msecs_to_jiffies(FMR_SCSI_BYTE_SLICE_MS));

		spin_lock_irqsave(&host->lock, flags);
		if (host->pump_pos >= host->pump_len) {
			spin_unlock_irqrestore(&host->lock, flags);
			return 0;
		}
		st = fmr_scsi_status();
		if ((st & (FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD)) ==
		    (FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD) &&
		    !(st & FMR_SCSI_STATUS_IO)) {
			fmr_scsi_data_out(host->pump_out[host->pump_pos++]);
			if (host->pump_pos >= host->pump_len) {
				spin_unlock_irqrestore(&host->lock, flags);
				return 0;
			}
		}
		spin_unlock_irqrestore(&host->lock, flags);

		if (time_after_eq(jiffies, deadline))
			return -ETIMEDOUT;
	}
}

/*
 * Follow the data phase until it ends, moving whatever the target asks for.
 * Returns the number of bytes moved and the status of the transition, or a
 * negative error if a byte never arrived.
 */
static int fmr_scsi_pio_data(struct scsi_cmnd *cmd, unsigned int *moved,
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

			if (fmr_scsi_wait(FMR_SCSI_PHASE_TIMEOUT_MS, FMR_SCSI_STATUS_REQ, 0,
				  &st)) {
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
			fmr_scsi_byte_gap();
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

/*
 * Move the data phase with the uPD71071: one chained setup, the adapter
 * feeds REQ to the controller, and the bounce buffer keeps the 24 bit
 * address limit out of the block layer.  Returns the number of bytes moved,
 * or -EAGAIN when this is not a DMA shaped transfer.
 */
static int fmr_scsi_dma_data(struct fmr_scsi *host, struct scsi_cmnd *cmd,
			     unsigned int *moved)
{
	if (!IS_ENABLED(CONFIG_SCSI_FMR_DMA))
		return -EAGAIN;

	unsigned int total = scsi_bufflen(cmd);
	unsigned int remaining;
	bool to_memory;
	int err;
	u8 st;

	*moved = 0;

	if (!host->dma_buf || !total || total > host->dma_size)
		return -EAGAIN;

	/* The direction comes from the phase the target is asking for. */
	if (fmr_scsi_wait(FMR_SCSI_PHASE_TIMEOUT_MS, FMR_SCSI_STATUS_REQ, 0, &st))
		return -ETIMEDOUT;
	if (st & FMR_SCSI_STATUS_CD)
		return -EAGAIN;		/* no data phase after all */

	to_memory = st & FMR_SCSI_STATUS_IO;

	if (!to_memory)
		sg_copy_to_buffer(scsi_sglist(cmd), scsi_sg_count(cmd),
				  host->dma_buf, total);

	err = fmr_dma_start(FMR_SCSI_DMA_CHANNEL, host->dma_addr, total,
			    to_memory);
	if (err)
		return -EAGAIN;

	fmr_scsi_ctrl_armed();
	err = fmr_dma_wait(FMR_SCSI_DMA_CHANNEL);
	fmr_scsi_ctrl_armed();

	if (err) {
		remaining = fmr_dma_remaining(FMR_SCSI_DMA_CHANNEL);
		*moved = remaining > total ? 0 : total - remaining;
	} else {
		*moved = total;
	}

	fmr_dma_stop(FMR_SCSI_DMA_CHANNEL);

	if (to_memory && *moved)
		sg_copy_from_buffer(scsi_sglist(cmd), scsi_sg_count(cmd),
				    host->dma_buf, *moved);

	return err;
}

static int fmr_scsi_data_phase(struct fmr_scsi *host, struct scsi_cmnd *cmd,
			       unsigned int *moved, u8 *status)
{
	int err;

	err = fmr_scsi_dma_data(host, cmd, moved);
	if (err != -EAGAIN)
		return err;

	return fmr_scsi_pio_data(cmd, moved, status);
}

static irqreturn_t fmr_scsi_irq(int irq, void *dev)
{
	struct fmr_scsi *host = dev;
	unsigned long flags;
	u8 st;

	/*
	 * The acknowledge is the handshake itself: reading the data register
	 * pulses ACK, the target drops REQ and with it the request line.  A
	 * byte that is not ours to take - a data phase hands out DRQ instead,
	 * and the command phase wants a byte written - is left alone, which is
	 * why the line is only armed after the CDB is out.
	 */
	spin_lock_irqsave(&host->lock, flags);
	st = fmr_scsi_status();
	if ((st & (FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD)) ==
	    (FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD)) {
		if (st & FMR_SCSI_STATUS_IO) {
			/* status or message phase: the target offers a byte */
			if (!host->byte_valid) {
				host->byte = fmr_scsi_data_in();
				host->byte_valid = true;
				complete(&host->byte_done);
			}
		} else if (host->pump_pos < host->pump_len) {
			/* command phase: it wants the next CDB byte */
			fmr_scsi_data_out(host->pump_out[host->pump_pos++]);
			if (host->pump_pos >= host->pump_len)
				complete(&host->byte_done);
		}
	}
	spin_unlock_irqrestore(&host->lock, flags);

	return IRQ_HANDLED;
}

/*
 * Take the one byte the target offers in the status or message phase.  The
 * handler is the fast path; the poll behind it is the same handshake under
 * the same lock, so whichever gets there first takes the byte and the other
 * finds REQ gone or the slot already full.  A wait that trusted only the
 * interrupt would hang on a request that rose while the line was muted.
 */
static int fmr_scsi_get_byte(struct fmr_scsi *host, u8 *out)
{
	unsigned long deadline = jiffies + msecs_to_jiffies(FMR_SCSI_PHASE_TIMEOUT_MS);

	for (;;) {
		unsigned long flags;

		wait_for_completion_timeout(&host->byte_done,
					    msecs_to_jiffies(FMR_SCSI_BYTE_SLICE_MS));

		spin_lock_irqsave(&host->lock, flags);
		if (!host->byte_valid) {
			u8 st = fmr_scsi_status();

			if ((st & (FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD |
				   FMR_SCSI_STATUS_IO)) ==
			    (FMR_SCSI_STATUS_REQ | FMR_SCSI_STATUS_CD |
			     FMR_SCSI_STATUS_IO)) {
				host->byte = fmr_scsi_data_in();
				host->byte_valid = true;
			}
		}
		if (host->byte_valid) {
			*out = host->byte;
			host->byte_valid = false;
			reinit_completion(&host->byte_done);
			spin_unlock_irqrestore(&host->lock, flags);
			return 0;
		}
		spin_unlock_irqrestore(&host->lock, flags);

		if (time_after_eq(jiffies, deadline))
			return -ETIMEDOUT;
	}
}

static int fmr_scsi_status_phase(struct fmr_scsi *host, u8 *status)
{
	u8 st, msg;
	int err;

	/* Arm the line before the target can ask to be read out. */
	fmr_scsi_ctrl_armed();

	err = fmr_scsi_get_byte(host, status);
	if (err)
		return err;

	/* Command complete message, then the bus goes free. */
	err = fmr_scsi_get_byte(host, &msg);
	if (err)
		return err;
	fmr_scsi_byte_gap();

	if (fmr_scsi_wait(FMR_SCSI_PHASE_TIMEOUT_MS, 0, FMR_SCSI_STATUS_BSY, &st))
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
	err = fmr_scsi_send_cdb(host, cmd);
	if (err)
		goto stuck;

	phase = "data";
	err = fmr_scsi_data_phase(host, cmd, &moved, &status);
	if (err)
		goto stuck;

	phase = "status";
	err = fmr_scsi_status_phase(host, &status);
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
	int error;

	shost = scsi_host_alloc(&fmr_scsi_template, sizeof(*host));
	if (!shost)
		return -ENOMEM;

	host = shost_priv(shost);
	spin_lock_init(&host->lock);
	init_completion(&host->byte_done);
	INIT_WORK(&host->work, fmr_scsi_work);
	host->shost = shost;

	fmr_scsi_wq = alloc_ordered_workqueue(FMR_SCSI_DRIVER_NAME, 0);
	if (!fmr_scsi_wq) {
		scsi_host_put(shost);
		return -ENOMEM;
	}

	/*
	 * Start muted.  The line is armed per command, once the CDB is out:
	 * the command phase's request wants a byte written and the data phase
	 * hands out DRQ, so an interrupt before that would be one the handler
	 * could not take.
	 */
	fmr_scsi_reset_bus();
	fmr_scsi_ctrl_enable();

	host->dma_size = FMR_SCSI_DMA_MAX;
	host->dma_buf = fmr_dma_alloc(&host->dma_size, &host->dma_addr);
	if (!host->dma_buf) {
		dev_info(&shost->shost_gendev,
			 "no buffer below 16 MiB, transfers stay polled\n");
		host->dma_size = 0;
	} else if (host->dma_size < FMR_SCSI_DMA_MAX) {
		dev_info(&shost->shost_gendev,
			 "only %u bytes of DMA buffer below 16 MiB\n",
			 host->dma_size);
	}

	error = request_irq(FMR_SCSI_IRQ, fmr_scsi_irq, IRQF_SHARED,
			   FMR_SCSI_DRIVER_NAME, host);
	if (error) {
		dev_err(&shost->shost_gendev, "IRQ %d is busy: %d\n",
			FMR_SCSI_IRQ, error);
		goto err_wq;
	}

	shost->irq = FMR_SCSI_IRQ;
	shost->max_lun = 1;
	shost->max_id = 7;

	if (scsi_add_host(shost, NULL)) {
		destroy_workqueue(fmr_scsi_wq);
		scsi_host_put(shost);
		return -ENODEV;
	}

	scsi_scan_host(shost);

	return 0;

err_wq:
	if (host->dma_buf)
		fmr_dma_free(host->dma_buf, host->dma_size);
	destroy_workqueue(fmr_scsi_wq);
	scsi_host_put(shost);

	return error;
}

device_initcall(fmr_scsi_init);

MODULE_DESCRIPTION("Fujitsu FMR SCSI host adapter");
MODULE_LICENSE("GPL");
