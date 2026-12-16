// SPDX-License-Identifier: GPL-2.0
/*
 * TQK50 (TK50) TMSCP tape controller.
 *
 * The TK50 is driven by a TMSCP controller, which is the magazine tape
 * sibling of the MSCP disk controller: the same two registers, the same
 * four step initialization handshake and the same pair of rings in a
 * communication region in host memory.  Only the packets differ, and the
 * connection identifier that says a packet belongs to a tape.
 *
 * The tape is a character device that moves one record per read and one
 * record per write, and takes MTIOCTOP for rewinding and spacing.
 */

#include <linux/blkdev.h>
#include <linux/completion.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mtio.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#include <asm/bus/qbus.h>

#define TQ_CSR_ADDR	0774500		/* the registers are at 0o774500 */

/* Register numbers; the Q-bus puts the 16-bit registers two bytes apart */
#define TQ_REG_IP	0		/* interrupt poll */
#define TQ_REG_SA	1		/* status and address */

/* SA, controller to host: the initialization stage */
#define SA_ERR		0x8000
#define SA_STAGE	0x7800
#define SA_S1		0x0800
#define SA_S2		0x1000
#define SA_S3		0x2000
#define SA_S4		0x4000

/* SA, host to controller */
#define SA_S1H_VALID	0x8000
#define SA_S1H_CQ_SHIFT	11
#define SA_S1H_RQ_SHIFT	8
#define SA_S1H_IE	0x0080
#define SA_S1H_VEC	0x007f
#define SA_S2H_ADDR	0xfffe
#define SA_S3H_ADDR	0x7fff
#define SA_S4H_GO	0x0001

/* Ring descriptor */
#define UQ_DESC_OWN	0x80000000
#define UQ_DESC_F	0x40000000
#define UQ_ADDR		0x003ffffe

/* A packet is the four byte UQSSP header and then the message */
#define UQ_TYPE_SEQUENTIAL	(0 << 4)
#define UQ_CID_TMSCP		(1 << 8)

#define TQ_PACKET_WORDS	32

#define TQ_CMD_LEN	(4 + 16)
#define TQ_RW_LEN	(4 + 32)
#define TQ_POS_LEN	(4 + 32)

/*
 * Word numbers, the way the TMSCP specification does it: the two header
 * words come first and the message starts at word two.
 */
#define P_LNT		0
#define P_HCTC		1
#define P_UNIT		4
#define P_OPCODE	6
#define P_MODIFIER	7

/* Data transfer parameters and their answer */
#define P_RW_BCL	8
#define P_RW_BCH	9
#define P_RW_BAL	10
#define P_RW_BAH	11
#define P_RW_RSZL	18		/* record size the controller saw */
#define P_RW_RSZH	19

/* Reposition parameters */
#define P_POS_RCL	8		/* records to skip */
#define P_POS_RCH	9
#define P_POS_TMCL	10		/* tape marks to skip */
#define P_POS_TMCH	11

/* Answer */
#define P_RSP_OPCODE	6
#define P_RSP_STATUS	7

/* Unit status and online answers */
#define P_UN_UID	12
#define P_UN_UID_D	15
#define P_UN_MEDIA_L	16
#define P_ONL_FMT	18		/* tape format */
#define P_ONL_MAXL	20		/* largest record the tape takes */
#define P_ONL_MAXH	21

/* Operation codes, the ones a tape has */
#define OP_GETUNIT	3
#define OP_ONLINE	9
#define OP_READ		33
#define OP_WRITE	34
#define OP_WTM		36		/* write tape mark */
#define OP_POS		37		/* reposition */
#define OP_END		0x80

/* Modifiers */
#define MD_CSE		0x2000		/* clear the serious exception flag */
#define MD_RWD		0x0002		/* reposition: rewind */
#define MD_OBC		0x0004		/* reposition: object count */
#define MD_REV		0x0008		/* read and reposition: reverse */
#define MD_DLE		0x0080		/* reposition: detect LEOT */

/* Status codes */
#define ST_SUCCESS	0
#define ST_OFFLINE	3
#define ST_AVAILABLE	4
#define ST_WRITEPROT	6
#define ST_FMT		12
#define ST_BOT		13		/* beginning of tape */
#define ST_TMK		14		/* tape mark */
#define ST_RDT		16		/* the record did not fit */
#define ST_LED		19		/* logical end of tape */
#define ST_STATUS	0x1f

#define TQ_NUM_UNITS	4

/* The TK50 takes records of up to 64KB, one per command */
#define TQ_MAX_RECORD	65534

#define TQ_RING_ENTRIES	4
#define TQ_RING_BYTES	(TQ_RING_ENTRIES * sizeof(u32))

struct tq_ctlr {
	struct device		*parent;
	unsigned int		csr;
	void __iomem		*regs;
	unsigned int		vector;
	int			irq;

	struct mutex		lock;
	struct completion	done;

	u16			*comm;
	struct vax_dmamap	*comm_map;
	unsigned int		comm_addr;
	u32			*response_ring;
	u32			*command_ring;

	u16			*packet;
	struct vax_dmamap	*packet_map;
	unsigned int		packet_addr;

	u16			*answer;
	struct vax_dmamap	*answer_map;
	unsigned int		answer_addr;

	u8			*data;
	struct vax_dmamap	*data_map;
	unsigned int		data_addr;

	unsigned int		next_response;
	unsigned int		next_command;

	unsigned int		unit;
	unsigned int		max_record;

	struct miscdevice	misc;
	bool			open;
};

static inline u16 tq_in(struct tq_ctlr *tq, unsigned int reg)
{
	return *(volatile u16 *)(tq->regs + (reg << 1));
}

static inline void tq_out(struct tq_ctlr *tq, unsigned int reg, u16 value)
{
	*(volatile u16 *)(tq->regs + (reg << 1)) = value;
}

static int tq_wait_stage(struct tq_ctlr *tq, unsigned int stage)
{
	unsigned long timeout = jiffies + HZ / 10;
	u16 sa;

	do {
		sa = tq_in(tq, TQ_REG_SA);
		if (sa & SA_ERR)
			return -EIO;
		if ((sa & SA_STAGE) == stage)
			return 0;
	} while (time_before(jiffies, timeout));

	dev_err(tq->parent, "timeout waiting for stage %04x, SA %04x\n",
		stage, sa);

	return -ETIMEDOUT;
}

/* The same four steps that bring a MSCP controller on line */
static int tq_init_controller(struct tq_ctlr *tq)
{
	u16 step1;
	int ret;

	tq_out(tq, TQ_REG_IP, 0);

	ret = tq_wait_stage(tq, SA_S1);
	if (ret)
		return ret;

	step1 = SA_S1H_VALID | (2 << SA_S1H_CQ_SHIFT) | (2 << SA_S1H_RQ_SHIFT) |
		SA_S1H_IE | ((tq->vector >> 2) & SA_S1H_VEC);

	tq_out(tq, TQ_REG_SA, step1);
	ret = tq_wait_stage(tq, SA_S2);
	if (ret)
		return ret;

	tq_out(tq, TQ_REG_SA, tq->comm_addr & SA_S2H_ADDR);
	ret = tq_wait_stage(tq, SA_S3);
	if (ret)
		return ret;

	tq_out(tq, TQ_REG_SA, (tq->comm_addr >> 16) & SA_S3H_ADDR);
	ret = tq_wait_stage(tq, SA_S4);
	if (ret)
		return ret;

	tq_out(tq, TQ_REG_SA, SA_S4H_GO);
	ret = tq_wait_stage(tq, 0);
	if (ret)
		return ret;

	dev_info(tq->parent, "controller on line at %06o, region %06x\n",
		 QBUS_OCTAL_CSR(tq->csr), tq->comm_addr);

	return 0;
}

static irqreturn_t tq_interrupt(int irq, void *dev_id)
{
	struct tq_ctlr *tq = dev_id;

	tq->comm[3] = 0;		/* the response interrupt flag */
	complete(&tq->done);

	return IRQ_HANDLED;
}

/*
 * Hand a packet to the controller and wait for the answer.  Both rings
 * move on one entry per packet, so the driver keeps step with them.
 */
static int tq_command(struct tq_ctlr *tq, u16 *pkt, unsigned int length,
		      u16 *status)
{
	unsigned int answer_length;
	unsigned long timeout;

	memcpy(tq->packet, pkt, length);
	tq->packet[P_LNT] = length;
	tq->packet[P_HCTC] = UQ_TYPE_SEQUENTIAL | UQ_CID_TMSCP;

	WRITE_ONCE(tq->command_ring[tq->next_command],
		   UQ_DESC_OWN | (tq->packet_addr & UQ_ADDR));
	reinit_completion(&tq->done);
	tq_in(tq, TQ_REG_IP);

	timeout = wait_for_completion_timeout(&tq->done, 10 * HZ);
	if (timeout == 0) {
		dev_err(tq->parent, "timeout on opcode %u\n",
			pkt[P_OPCODE] & 0xff);
		return -ETIMEDOUT;
	}

	if (READ_ONCE(tq->response_ring[tq->next_response]) & UQ_DESC_OWN) {
		dev_err(tq->parent, "interrupt without an answer\n");
		return -EIO;
	}

	answer_length = tq->answer[P_LNT] + 4;
	if (answer_length > TQ_PACKET_WORDS * 2)
		answer_length = TQ_PACKET_WORDS * 2;

	memcpy(pkt, tq->answer, answer_length);

	WRITE_ONCE(tq->response_ring[tq->next_response],
		   UQ_DESC_OWN | UQ_DESC_F | (tq->answer_addr & UQ_ADDR));

	tq->next_response = (tq->next_response + 1) & (TQ_RING_ENTRIES - 1);
	tq->next_command = (tq->next_command + 1) & (TQ_RING_ENTRIES - 1);

	if (status)
		*status = pkt[P_RSP_STATUS];

	return 0;
}

static void tq_packet_init(struct tq_ctlr *tq, u16 *pkt, unsigned int opcode,
			   unsigned int length)
{
	memset(pkt, 0, TQ_PACKET_WORDS * 2);
	pkt[P_LNT] = length;
	pkt[P_UNIT] = tq->unit;
	pkt[P_OPCODE] = opcode;
	/*
	 * A tape mark, a truncated record or a write protect sets the
	 * unit's serious exception flag, and while it is set every
	 * motion command is refused.  Asking for it to be cleared with
	 * every command is how the host gets past that.
	 */
	pkt[P_MODIFIER] = MD_CSE;
}

/* Read one record; a tape mark comes back as a status, not as data */
static int tq_read_record(struct tq_ctlr *tq, unsigned int *length, bool *mark)
{
	u16 pkt[TQ_PACKET_WORDS];
	u16 status;
	int ret;

	mutex_lock(&tq->lock);

	tq_packet_init(tq, pkt, OP_READ, TQ_RW_LEN);
	pkt[P_RW_BCL] = TQ_MAX_RECORD & 0xffff;
	pkt[P_RW_BCH] = TQ_MAX_RECORD >> 16;
	pkt[P_RW_BAL] = tq->data_addr & 0xffff;
	pkt[P_RW_BAH] = tq->data_addr >> 16;

	ret = tq_command(tq, pkt, TQ_RW_LEN, &status);
	mutex_unlock(&tq->lock);

	if (ret)
		return ret;

	*mark = (status & ST_STATUS) == ST_TMK;

	switch (status & ST_STATUS) {
	case ST_SUCCESS:
	case ST_RDT:			/* the record was longer than that */
	case ST_BOT:
	case ST_LED:
		*length = pkt[P_RW_BCL] | (pkt[P_RW_BCH] << 16);
		return 0;
	case ST_TMK:
		*length = 0;
		return 0;
	default:
		dev_err(tq->parent, "read failed, status %04x\n", status);
		return -EIO;
	}
}

static int tq_write_record(struct tq_ctlr *tq, unsigned int length)
{
	u16 pkt[TQ_PACKET_WORDS];
	u16 status;
	int ret;

	mutex_lock(&tq->lock);

	tq_packet_init(tq, pkt, OP_WRITE, TQ_RW_LEN);
	pkt[P_RW_BCL] = length & 0xffff;
	pkt[P_RW_BCH] = length >> 16;
	pkt[P_RW_BAL] = tq->data_addr & 0xffff;
	pkt[P_RW_BAH] = tq->data_addr >> 16;

	ret = tq_command(tq, pkt, TQ_RW_LEN, &status);
	mutex_unlock(&tq->lock);

	if (ret)
		return ret;

	if ((status & ST_STATUS) != ST_SUCCESS) {
		dev_err(tq->parent, "write failed, status %04x\n", status);
		return -EIO;
	}

	return 0;
}

static int tq_write_tape_mark(struct tq_ctlr *tq)
{
	u16 pkt[TQ_PACKET_WORDS];
	u16 status;
	int ret;

	mutex_lock(&tq->lock);

	tq_packet_init(tq, pkt, OP_WTM, TQ_CMD_LEN);

	ret = tq_command(tq, pkt, TQ_CMD_LEN, &status);
	mutex_unlock(&tq->lock);

	if (ret)
		return ret;

	if ((status & ST_STATUS) != ST_SUCCESS &&
	    (status & ST_STATUS) != ST_TMK) {
		dev_err(tq->parent, "tape mark failed, status %04x\n", status);
		return -EIO;
	}

	return 0;
}

/*
 * Reposition.  A tape is positioned either by counting records or by
 * counting tape marks, and either forwards or backwards.
 */
static int tq_position(struct tq_ctlr *tq, unsigned int records,
		       unsigned int marks, bool forward)
{
	u16 pkt[TQ_PACKET_WORDS];
	u16 status;
	int ret;

	mutex_lock(&tq->lock);

	tq_packet_init(tq, pkt, OP_POS, TQ_POS_LEN);
	pkt[P_POS_RCL] = records & 0xffff;
	pkt[P_POS_RCH] = records >> 16;
	pkt[P_POS_TMCL] = marks & 0xffff;
	pkt[P_POS_TMCH] = marks >> 16;
	if (!forward)
		pkt[P_MODIFIER] |= MD_REV;

	ret = tq_command(tq, pkt, TQ_POS_LEN, &status);
	mutex_unlock(&tq->lock);

	if (ret)
		return ret;

	switch (status & ST_STATUS) {
	case ST_SUCCESS:
	case ST_BOT:			/* backed into the beginning */
	case ST_TMK:
	case ST_LED:
		return 0;
	default:
		dev_err(tq->parent, "reposition failed, status %04x\n",
			status);
		return -EIO;
	}
}

static int tq_rewind(struct tq_ctlr *tq)
{
	u16 pkt[TQ_PACKET_WORDS];
	u16 status;
	int ret;

	mutex_lock(&tq->lock);

	tq_packet_init(tq, pkt, OP_POS, TQ_POS_LEN);
	pkt[P_MODIFIER] |= MD_RWD;

	ret = tq_command(tq, pkt, TQ_POS_LEN, &status);
	mutex_unlock(&tq->lock);

	if (ret)
		return ret;

	if ((status & ST_STATUS) != ST_SUCCESS) {
		dev_err(tq->parent, "rewind failed, status %04x\n", status);
		return -EIO;
	}

	return 0;
}

/* Is there a tape in the drive, and can we use it? */
static int tq_online(struct tq_ctlr *tq)
{
	u16 pkt[TQ_PACKET_WORDS];
	u16 status;
	int ret;

	mutex_lock(&tq->lock);

	tq_packet_init(tq, pkt, OP_ONLINE, TQ_CMD_LEN);

	ret = tq_command(tq, pkt, TQ_CMD_LEN, &status);
	mutex_unlock(&tq->lock);

	if (ret)
		return ret;

	if ((status & ST_STATUS) != ST_SUCCESS)
		return -ENODEV;

	tq->max_record = (pkt[P_ONL_MAXH] << 16) | pkt[P_ONL_MAXL];
	if (tq->max_record == 0 || tq->max_record > TQ_MAX_RECORD)
		tq->max_record = TQ_MAX_RECORD;

	dev_info(tq->parent, "unit %u is online, format %u, records up to %u\n",
		 tq->unit, pkt[P_ONL_FMT], tq->max_record);

	return 0;
}

/*
 * The character device: one record per read and per write, like the
 * TS11 tape.
 */
static int tq_open(struct inode *inode, struct file *file)
{
	struct tq_ctlr *tq = container_of(file->private_data, struct tq_ctlr,
					  misc);

	if (tq->open)
		return -EBUSY;

	tq->open = true;
	file->private_data = tq;

	return 0;
}

static int tq_release(struct inode *inode, struct file *file)
{
	struct tq_ctlr *tq = file->private_data;

	tq->open = false;

	return 0;
}

static ssize_t tq_read(struct file *file, char __user *buffer, size_t length,
		       loff_t *offset)
{
	struct tq_ctlr *tq = file->private_data;
	unsigned int moved;
	bool mark;
	int ret;

	ret = tq_read_record(tq, &moved, &mark);
	if (ret)
		return ret;

	if (mark)
		return 0;

	if (moved > length)
		moved = length;

	if (copy_to_user(buffer, tq->data, moved))
		return -EFAULT;

	return moved;
}

static ssize_t tq_write(struct file *file, const char __user *buffer,
			size_t length, loff_t *offset)
{
	struct tq_ctlr *tq = file->private_data;
	int ret;

	if (length > tq->max_record)
		return -EINVAL;

	if (copy_from_user(tq->data, buffer, length))
		return -EFAULT;

	ret = tq_write_record(tq, length);
	if (ret)
		return ret;

	return length;
}

static long tq_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct tq_ctlr *tq = file->private_data;
	struct mtop top;
	int i, ret;

	switch (cmd) {
	case MTIOCTOP:
		if (copy_from_user(&top, (void __user *)arg, sizeof(top)))
			return -EFAULT;

		switch (top.mt_op) {
		case MTREW:
			return tq_rewind(tq);
		case MTWEOF:
			for (i = 0; i < top.mt_count; i++) {
				ret = tq_write_tape_mark(tq);
				if (ret)
					return ret;
			}
			return 0;
		case MTFSR:
			return tq_position(tq, top.mt_count, 0, true);
		case MTBSR:
			return tq_position(tq, top.mt_count, 0, false);
		case MTFSF:
			return tq_position(tq, 0, top.mt_count, true);
		case MTBSF:
			return tq_position(tq, 0, top.mt_count, false);
		case MTNOP:
			return 0;
		default:
			return -ENOTTY;
		}

	default:
		return -ENOTTY;
	}
}

static const struct file_operations tq_fops = {
	.owner		= THIS_MODULE,
	.open		= tq_open,
	.release	= tq_release,
	.read		= tq_read,
	.write		= tq_write,
	.unlocked_ioctl	= tq_ioctl,
	.llseek		= noop_llseek,
};

static int tq_probe(struct qbus_device *qbus_dev)
{
	struct device *parent = qbus_dev->dev.parent;
	struct tq_ctlr *tq;
	u16 pkt[TQ_PACKET_WORDS];
	u16 status;
	int ret;

	if (QBUS_OCTAL_CSR(qbus_dev->csr) != TQ_CSR_ADDR)
		return 1;

	tq = kzalloc(sizeof(*tq), GFP_KERNEL);
	if (tq == NULL)
		return -ENOMEM;

	tq->parent = &qbus_dev->dev;
	tq->csr = qbus_dev->csr;
	tq->unit = 0;
	mutex_init(&tq->lock);
	init_completion(&tq->done);

	tq->regs = qbus_ioremap(parent, qbus_dev->csr, 4);
	if (tq->regs == NULL) {
		ret = -ENOMEM;
		goto out_free;
	}

	tq->vector = qbus_alloc_vector(parent);
	if (tq->vector == 0) {
		ret = -ENODEV;
		goto out_unmap;
	}

	tq->irq = qbus_vector_to_irq(parent, tq->vector);
	ret = qbus_request_irq(parent, tq->vector, tq_interrupt, 0, "tq", tq);
	if (ret) {
		dev_err(tq->parent, "cannot get irq %d\n", tq->irq);
		goto out_free_vector;
	}

	tq->comm = kzalloc(8 + TQ_RING_BYTES * 2, GFP_KERNEL);
	tq->packet = kzalloc(TQ_PACKET_WORDS * 2, GFP_KERNEL);
	tq->answer = kzalloc(TQ_PACKET_WORDS * 2, GFP_KERNEL);
	tq->data = kmalloc(TQ_MAX_RECORD, GFP_KERNEL);
	if (tq->comm == NULL || tq->packet == NULL || tq->answer == NULL ||
	    tq->data == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	tq->comm_map = qbus_alloc_mapregs(parent, tq->comm,
					  8 + TQ_RING_BYTES * 2);
	tq->packet_map = qbus_alloc_mapregs(parent, tq->packet,
					    TQ_PACKET_WORDS * 2);
	tq->answer_map = qbus_alloc_mapregs(parent, tq->answer,
					    TQ_PACKET_WORDS * 2);
	tq->data_map = qbus_alloc_mapregs(parent, tq->data, TQ_MAX_RECORD);
	if (tq->comm_map == NULL || tq->packet_map == NULL ||
	    tq->answer_map == NULL || tq->data_map == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	tq->comm_addr = tq->comm_map->busaddr + 8;
	tq->response_ring = (u32 *)&tq->comm[4];
	tq->command_ring = (u32 *)&tq->comm[4 + TQ_RING_BYTES / 2];
	tq->packet_addr = tq->packet_map->busaddr + 4;
	tq->answer_addr = tq->answer_map->busaddr + 4;
	tq->data_addr = tq->data_map->busaddr;

	ret = tq_init_controller(tq);
	if (ret)
		goto out_unwind;

	for (ret = 0; ret < TQ_RING_ENTRIES; ret++)
		WRITE_ONCE(tq->response_ring[ret],
			   UQ_DESC_OWN | UQ_DESC_F |
			   (tq->answer_addr & UQ_ADDR));
	ret = 0;

	/* Ask whether there is a unit, then try to bring it on line */
	tq_packet_init(tq, pkt, OP_GETUNIT, TQ_CMD_LEN);
	ret = tq_command(tq, pkt, TQ_CMD_LEN, &status);
	if (ret == 0 && (status & ST_STATUS) == ST_OFFLINE) {
		dev_info(tq->parent, "no tape in the drive\n");
		ret = -ENODEV;
		goto out_unwind;
	}

	ret = tq_online(tq);
	if (ret) {
		dev_info(tq->parent, "the tape does not come online\n");
		goto out_unwind;
	}

	tq->misc.minor = MISC_DYNAMIC_MINOR;
	tq->misc.name = "tqa0";
	tq->misc.fops = &tq_fops;

	ret = misc_register(&tq->misc);
	if (ret) {
		dev_err(tq->parent, "cannot register the tape device\n");
		goto out_unwind;
	}

	dev_info(tq->parent, "tape at %06o, vector 0%03o, irq %d\n",
		 QBUS_OCTAL_CSR(qbus_dev->csr), tq->vector, tq->irq);

	return 0;

out_unwind:
	free_irq(tq->irq, tq);
	if (tq->comm_map)
		qbus_unmap(parent, tq->comm_map);
	if (tq->packet_map)
		qbus_unmap(parent, tq->packet_map);
	if (tq->answer_map)
		qbus_unmap(parent, tq->answer_map);
	if (tq->data_map)
		qbus_unmap(parent, tq->data_map);
	kfree(tq->comm);
	kfree(tq->packet);
	kfree(tq->answer);
	kfree(tq->data);
out_free_vector:
	qbus_free_vector(parent, tq->vector);
out_unmap:
	qbus_iounmap(tq->regs);
out_free:
	kfree(tq);

	return ret;
}

static struct qbus_driver tq_driver = {
	.probe	= tq_probe,
	.drv	= {
		.name	= "tq",
	},
};

static int __init tq_init(void)
{
	return qbus_register_driver(&tq_driver);
}

module_init(tq_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("TQK50 TMSCP Q-bus tape controller");
