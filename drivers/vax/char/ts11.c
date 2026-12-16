// SPDX-License-Identifier: GPL-2.0
/*
 * TS11/TSV05 Q-bus tape controller.
 *
 * The TS11 has a data buffer address register and a status register, and
 * the controller does not transfer anything out of them.  Instead the host
 * builds a four word command packet in memory and writes its Q-bus address
 * to the data buffer register.  The controller reads the packet, does the
 * work and writes an eight word message packet back to an address that was
 * set up beforehand by a "write characteristics" packet, which also says
 * how long the message is.
 *
 * So bringing the controller up means sending one write characteristics
 * command, and every command after that is a packet at a fixed address.
 *
 * The tape is one character device that moves one record per read and one
 * record per write, with the usual ioctls for rewinding and spacing.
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

#define TS11_CSR_ADDR	0772520		/* the registers are at 0o772520 */
#define TS11_VECTOR	0224		/* 0o224, as wired on the board */

/* The three words of the register set */
#define TS11_REG_TSDB	0		/* data buffer address, word */
#define TS11_REG_TSSR	2		/* status, word */
#define TS11_REG_TSDBX	3		/* extended address, byte */

/* TSSR */
#define TS11_TSSR_SC	0x8000		/* special condition */
#define TS11_TSSR_RMR	0x1000		/* register modification refused */
#define TS11_TSSR_NXM	0x0400
#define TS11_TSSR_SSR	0x0080		/* subsystem ready */
#define TS11_TSSR_OFL	0x0040		/* offline */

/* TSSR termination class, bits 1 to 3 */
#define TS11_TC_SHIFT	1
#define TS11_TC_MASK	7
#define TS11_TC_OK	0
#define TS11_TC_ATTENTION 1
#define TS11_TC_ALERT	2
#define TS11_TC_REJECT	3

/* Command packet */
#define TS11_CMD_ACK	0x8000		/* this is a real command */
#define TS11_CMD_CVC	0x4000		/* clear the volume check flag */
#define TS11_CMD_IE	0x0080		/* interrupt when done */
#define TS11_CMD_MODE_SHIFT 8
#define TS11_CMD_FNC_MASK 0x1f

#define TS11_FNC_READ	001
#define TS11_FNC_WRCHAR	004
#define TS11_FNC_WRITE	005
#define TS11_FNC_POS	010
#define TS11_FNC_FORMAT	011
#define TS11_FNC_CONTROL 012
#define TS11_FNC_GETSTAT 017

#define TS11_WCHAR_WORDS 5		/* the packet, in words */
#define TS11_CMD_WORDS	4
#define TS11_MSG_WORDS	8

/* Message packet */
#define TS11_MSG_HDR	0
#define TS11_MSG_LNT	1
#define TS11_MSG_RFC	2		/* residual frame count */
#define TS11_MSG_XS0	3		/* extended status 0 */
#define TS11_MSG_XS1	4

#define TS11_HDR_ACK	0x8000
#define TS11_HDR_CEND	0000020		/* command ended well */
#define TS11_HDR_CFAIL	0000021
#define TS11_HDR_CERR	0000022
#define TS11_HDR_MASK	0x007f

/* Extended status 0 */
#define TS11_XS0_TMK	0x8000		/* tape mark */
#define TS11_XS0_RLS	0x4000		/* record longer than the buffer */
#define TS11_XS0_LET	0x2000		/* logical end of tape */
#define TS11_XS0_WLE	0x1000		/* write lock */
#define TS11_XS0_NEF	0x0800		/* function will not execute */
#define TS11_XS0_ILC	0x0400		/* illegal command */
#define TS11_XS0_ILA	0x0200		/* illegal address */
#define TS11_XS0_MOT	0x0100		/* the tape moved */
#define TS11_XS0_ONL	0x0080		/* online */
#define TS11_XS0_BOT	0x0002		/* beginning of tape */
#define TS11_XS0_EOT	0x0001		/* end of tape */

/* The longest record the controller can move in one command, in bytes */
#define TS11_MAX_RECORD	0xfffe

struct ts11 {
	struct device		*parent;
	void __iomem		*regs;
	unsigned int		vector;
	int			irq;

	struct mutex		lock;		/* one command at a time */
	struct completion	done;

	u16			*command;	/* the packet we send */
	struct vax_dmamap	*command_map;
	unsigned int		command_addr;

	u16			*message;	/* where the answer lands */
	struct vax_dmamap	*message_map;
	unsigned int		message_addr;

	u8			*data;		/* the record buffer */
	struct vax_dmamap	*data_map;
	unsigned int		data_addr;

	struct miscdevice	misc;
	bool			open;
};

/* Read a register of the controller */
static inline u16 ts11_in_w(struct ts11 *ts, unsigned int reg)
{
	return *(volatile u16 *)(ts->regs + reg);
}

static inline void ts11_out_w(struct ts11 *ts, unsigned int reg, u16 value)
{
	*(volatile u16 *)(ts->regs + reg) = value;
}

static inline void ts11_out_b(struct ts11 *ts, unsigned int reg, u8 value)
{
	*(volatile u8 *)(ts->regs + reg) = value;
}

/*
 * The interrupt only tells us that the controller has finished with the
 * command packet; what it did is in the message packet.
 */
static irqreturn_t ts11_interrupt(int irq, void *dev_id)
{
	struct ts11 *ts = dev_id;

	ts11_in_w(ts, TS11_REG_TSSR);
	complete(&ts->done);

	return IRQ_HANDLED;
}

/*
 * Hand one command packet to the controller and wait for it to be done.
 * Returns the termination class of the status register, or a negative
 * error if the controller never answered.
 */
static int ts11_command(struct ts11 *ts, unsigned int function,
			unsigned int mode, unsigned int adl, unsigned int adh,
			unsigned int length)
{
	unsigned int address = ts->command_addr;
	unsigned long timeout;
	int tc;

	ts->command[0] = TS11_CMD_ACK | TS11_CMD_CVC | TS11_CMD_IE |
			 ((mode << TS11_CMD_MODE_SHIFT) & 0xf00) |
			 (function & TS11_CMD_FNC_MASK);
	ts->command[1] = adl & 0xffff;
	ts->command[2] = adh & 0xffff;
	ts->command[3] = length & 0xffff;

	memset(ts->message, 0, TS11_MSG_WORDS * 2);

	/* The extended address goes first, the low half last */
	ts11_out_b(ts, TS11_REG_TSDBX, (address >> 18) & 0x1f);

	reinit_completion(&ts->done);
	ts11_out_w(ts, TS11_REG_TSDB,
		   ((address >> 16) & 3) | (address & 0xfffc));

	timeout = wait_for_completion_timeout(&ts->done, 5 * HZ);
	if (timeout == 0) {
		dev_err(ts->parent, "timeout on function %u\n", function);
		return -ETIMEDOUT;
	}

	tc = (ts11_in_w(ts, TS11_REG_TSSR) >> TS11_TC_SHIFT) & TS11_TC_MASK;

	return tc;
}

/* Is the tape that this controller drives there at all? */
static bool ts11_online(struct ts11 *ts)
{
	return !(ts11_in_w(ts, TS11_REG_TSSR) & TS11_TSSR_OFL);
}

/*
 * Send the write characteristics packet, which tells the controller where
 * to put the message packets.  Until this has happened the controller
 * refuses every other command.
 */
static int ts11_write_characteristics(struct ts11 *ts)
{
	u16 *wchar = (u16 *)ts->command;
	unsigned int address = ts->command_addr;
	int ret;

	/* The packet itself sits right behind the command packet */
	wchar[TS11_CMD_WORDS + 0] = ts->message_addr & 0xfffe;
	wchar[TS11_CMD_WORDS + 1] = ts->message_addr >> 16;
	wchar[TS11_CMD_WORDS + 2] = TS11_MSG_WORDS * 2;
	wchar[TS11_CMD_WORDS + 3] = 0;		/* no attention interrupts */
	wchar[TS11_CMD_WORDS + 4] = 0;		/* not high density */

	ret = ts11_command(ts, TS11_FNC_WRCHAR, 0,
			   (address + TS11_CMD_WORDS * 2) & 0xffff,
			   (address + TS11_CMD_WORDS * 2) >> 16,
			   TS11_WCHAR_WORDS * 2);
	if (ret < 0)
		return ret;

	if (ret != TS11_TC_OK) {
		dev_err(ts->parent, "write characteristics failed, class %d\n",
			ret);
		return -EIO;
	}

	return 0;
}

/* Decode the message packet of the command that has just finished */
static int ts11_result(struct ts11 *ts, unsigned int requested,
		       unsigned int *moved)
{
	u16 header = ts->message[TS11_MSG_HDR];
	u16 status = ts->message[TS11_MSG_XS0];

	if ((header & TS11_HDR_MASK) != TS11_HDR_CEND || (status & TS11_XS0_NEF)) {
		dev_err(ts->parent, "command failed, header %04x status %04x\n",
			header, status);
		return -EIO;
	}

	if (moved)
		*moved = (requested - ts->message[TS11_MSG_RFC]) & 0xffff;

	return 0;
}

/*
 * Read one record.  A record that is longer than TS11_MAX_RECORD is
 * truncated by the controller, and a tape mark comes back as zero bytes
 * with the tape mark bit set.
 */
static int ts11_read_record(struct ts11 *ts, unsigned int *length, bool *mark)
{
	unsigned int moved;
	int tc;

	mutex_lock(&ts->lock);

	tc = ts11_command(ts, TS11_FNC_READ, 0,
			  ts->data_addr & 0xffff, ts->data_addr >> 16,
			  TS11_MAX_RECORD);
	if (tc < 0) {
		mutex_unlock(&ts->lock);
		return tc;
	}

	*mark = (ts->message[TS11_MSG_XS0] & TS11_XS0_TMK) != 0;
	*length = 0;

	if (!*mark) {
		int ret = ts11_result(ts, TS11_MAX_RECORD, &moved);

		if (ret == 0)
			*length = moved;
		mutex_unlock(&ts->lock);
		return ret;
	}

	mutex_unlock(&ts->lock);
	return 0;
}

static int ts11_write_record(struct ts11 *ts, unsigned int length)
{
	int tc, ret = 0;

	mutex_lock(&ts->lock);

	tc = ts11_command(ts, TS11_FNC_WRITE, 0,
			  ts->data_addr & 0xffff, ts->data_addr >> 16, length);
	if (tc < 0)
		ret = tc;
	else if (tc != TS11_TC_OK)
		ret = ts11_result(ts, length, NULL);

	mutex_unlock(&ts->lock);

	return ret;
}

static int ts11_write_tape_mark(struct ts11 *ts)
{
	int tc, ret = 0;

	mutex_lock(&ts->lock);

	tc = ts11_command(ts, TS11_FNC_FORMAT, 0, 0, 0, 0);
	if (tc < 0)
		ret = tc;
	else if (tc != TS11_TC_OK)
		ret = ts11_result(ts, 0, NULL);

	mutex_unlock(&ts->lock);

	return ret;
}

static int ts11_rewind(struct ts11 *ts)
{
	int tc, ret = 0;

	mutex_lock(&ts->lock);

	tc = ts11_command(ts, TS11_FNC_CONTROL, 4 /* rewind */, 0, 0, 0);
	if (tc < 0)
		ret = tc;
	else if (tc != TS11_TC_OK)
		ret = -EIO;

	mutex_unlock(&ts->lock);

	return ret;
}

/*
 * Space over a number of records or tape marks.  Mode 0 and 1 move over
 * records forwards and backwards, mode 2 and 3 over tape marks.
 */
static int ts11_space(struct ts11 *ts, unsigned int count, unsigned int mode)
{
	int tc, ret = 0;

	mutex_lock(&ts->lock);

	tc = ts11_command(ts, TS11_FNC_POS, mode, count, 0, 0);
	if (tc < 0)
		ret = tc;
	else if (tc != TS11_TC_OK)
		ret = ts11_result(ts, count, NULL);

	mutex_unlock(&ts->lock);

	return ret;
}

/*
 * The character device: one record per read and per write, which is what
 * a tape is.
 */
static int ts11_open(struct inode *inode, struct file *file)
{
	struct ts11 *ts = container_of(file->private_data, struct ts11, misc);

	if (!ts11_online(ts))
		return -ENODEV;

	if (ts->open)
		return -EBUSY;

	ts->open = true;
	file->private_data = ts;

	return 0;
}

static int ts11_release(struct inode *inode, struct file *file)
{
	struct ts11 *ts = file->private_data;

	ts->open = false;

	return 0;
}

static ssize_t ts11_read(struct file *file, char __user *buffer, size_t length,
			 loff_t *offset)
{
	struct ts11 *ts = file->private_data;
	unsigned int moved;
	bool mark;
	int ret;

	ret = ts11_read_record(ts, &moved, &mark);
	if (ret)
		return ret;

	/* A tape mark ends the file that was being read */
	if (mark)
		return 0;

	if (moved > length)
		moved = length;

	if (copy_to_user(buffer, ts->data, moved))
		return -EFAULT;

	return moved;
}

static ssize_t ts11_write(struct file *file, const char __user *buffer,
			  size_t length, loff_t *offset)
{
	struct ts11 *ts = file->private_data;
	int ret;

	if (length > TS11_MAX_RECORD)
		return -EINVAL;

	if (copy_from_user(ts->data, buffer, length))
		return -EFAULT;

	ret = ts11_write_record(ts, length);
	if (ret)
		return ret;

	return length;
}

static long ts11_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct ts11 *ts = file->private_data;
	struct mtop top;
	int ret;

	switch (cmd) {
	case MTIOCTOP:
		if (copy_from_user(&top, (void __user *)arg, sizeof(top)))
			return -EFAULT;

		switch (top.mt_op) {
		case MTREW:
			return ts11_rewind(ts);
		case MTWEOF: {
			int i;

			for (i = 0; i < top.mt_count; i++) {
				ret = ts11_write_tape_mark(ts);
				if (ret)
					return ret;
			}
			return 0;
		}
		case MTFSR:
			return ts11_space(ts, top.mt_count, 0);
		case MTBSR:
			return ts11_space(ts, top.mt_count, 1);
		case MTFSF:
			return ts11_space(ts, top.mt_count, 2);
		case MTBSF:
			return ts11_space(ts, top.mt_count, 3);
		case MTNOP:
			return 0;
		default:
			return -ENOTTY;
		}

	case MTIOCGET:
		/* Nothing to report yet; say so instead of guessing */
		return -ENOTTY;

	default:
		return -ENOTTY;
	}
}

static const struct file_operations ts11_fops = {
	.owner		= THIS_MODULE,
	.open		= ts11_open,
	.release	= ts11_release,
	.read		= ts11_read,
	.write		= ts11_write,
	.unlocked_ioctl	= ts11_ioctl,
	.llseek		= noop_llseek,
};

static int ts11_probe(struct qbus_device *qbus_dev)
{
	struct device *parent = qbus_dev->dev.parent;
	struct ts11 *ts;
	int ret;

	if (QBUS_OCTAL_CSR(qbus_dev->csr) != TS11_CSR_ADDR)
		return 1;

	ts = kzalloc(sizeof(*ts), GFP_KERNEL);
	if (ts == NULL)
		return -ENOMEM;

	ts->parent = &qbus_dev->dev;
	ts->vector = qbus_dev->vector;
	mutex_init(&ts->lock);
	init_completion(&ts->done);

	ts->regs = qbus_ioremap(parent, qbus_dev->csr, 4);
	if (ts->regs == NULL) {
		ret = -ENOMEM;
		goto out_free;
	}

	ts->irq = qbus_vector_to_irq(parent, ts->vector);
	ret = qbus_request_irq(parent, ts->vector, ts11_interrupt, 0, "ts11",
			       ts);
	if (ret) {
		dev_err(ts->parent, "cannot get irq %d\n", ts->irq);
		goto out_unmap;
	}

	/*
	 * The command packet, the write characteristics packet that
	 * follows it, the message packet and the record buffer.
	 */
	ts->command = kzalloc((TS11_CMD_WORDS + TS11_WCHAR_WORDS) * 2,
			      GFP_KERNEL);
	ts->message = kzalloc(TS11_MSG_WORDS * 2, GFP_KERNEL);
	ts->data = kmalloc(TS11_MAX_RECORD, GFP_KERNEL);
	if (ts->command == NULL || ts->message == NULL || ts->data == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ts->command_map = qbus_alloc_mapregs(parent, ts->command,
					     (TS11_CMD_WORDS +
					      TS11_WCHAR_WORDS) * 2);
	ts->message_map = qbus_alloc_mapregs(parent, ts->message,
					     TS11_MSG_WORDS * 2);
	ts->data_map = qbus_alloc_mapregs(parent, ts->data, TS11_MAX_RECORD);
	if (ts->command_map == NULL || ts->message_map == NULL ||
	    ts->data_map == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ts->command_addr = ts->command_map->busaddr;
	ts->message_addr = ts->message_map->busaddr;
	ts->data_addr = ts->data_map->busaddr;

	/* A write to the status register resets the controller */
	ts11_out_w(ts, TS11_REG_TSSR, 0);

	if (!ts11_online(ts)) {
		dev_info(ts->parent, "no tape in the drive\n");
		ret = -ENODEV;
		goto out_unwind;
	}

	ret = ts11_write_characteristics(ts);
	if (ret)
		goto out_unwind;

	ts->misc.minor = MISC_DYNAMIC_MINOR;
	ts->misc.name = "tsa0";
	ts->misc.fops = &ts11_fops;

	ret = misc_register(&ts->misc);
	if (ret) {
		dev_err(ts->parent, "cannot register the tape device\n");
		goto out_unwind;
	}

	dev_info(ts->parent, "tape at %06o, vector 0%03o, irq %d\n",
		 QBUS_OCTAL_CSR(qbus_dev->csr), ts->vector, ts->irq);

	return 0;

out_unwind:
	free_irq(ts->irq, ts);
	if (ts->command_map)
		qbus_unmap(parent, ts->command_map);
	if (ts->message_map)
		qbus_unmap(parent, ts->message_map);
	if (ts->data_map)
		qbus_unmap(parent, ts->data_map);
	kfree(ts->command);
	kfree(ts->message);
	kfree(ts->data);
out_unmap:
	qbus_iounmap(ts->regs);
out_free:
	kfree(ts);

	return ret;
}

static struct qbus_driver ts11_driver = {
	.probe	= ts11_probe,
	.drv	= {
		.name	= "ts11",
	},
};

static int __init ts11_init(void)
{
	return qbus_register_driver(&ts11_driver);
}

module_init(ts11_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("TS11/TSV05 Q-bus tape controller");
