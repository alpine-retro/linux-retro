// SPDX-License-Identifier: GPL-2.0
/*
 * CR11 card reader.
 *
 * The reader has four registers, one word apart, at 0o773160: the control
 * and status register, the two column buffers and the maintenance register.
 * A card is handed over one column at a time.  Writing the status register
 * with the go bit starts the card, every column then raises an interrupt
 * and sets the column ready bit, and reading the compressed column buffer
 * takes that column and asks for the next one.
 *
 * The next column only moves once the interrupt has been acknowledged, so
 * this driver lets the interrupts happen even though there is nothing else
 * to do in them, and the card is collected one column per interrupt.
 *
 * A card is eighty columns and the reader hands over the punched holes, the
 * twelve rows of a column as twelve bits.  The driver decodes the punch
 * pattern into a character of DEC's 029 card code, trims the trailing blanks
 * of the card, and hands the card out as a line, so a deck of cards reads
 * like a text file and an empty hopper reads as end of file.
 */

#include <linux/fs.h>
#include <linux/io.h>
#include <linux/irqreturn.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#include <asm/bus/qbus.h>

#define CR11_CSR_ADDR	0777160		/* the registers are at 0o777160 */
#define CR11_VECTOR	0230		/* 0o230, as wired on the board */

#define CR11_REG_CSR	0		/* status, word */
#define CR11_REG_COL	2		/* 12-bit Hollerith column */
#define CR11_REG_CHR	4		/* 8-bit compressed column */
#define CR11_REG_MAINT	6		/* maintenance register */

#define CR11_CSR_ERR	0x8000		/* something went wrong */
#define CR11_CSR_DONE	0x4000		/* the card has been read */
#define CR11_CSR_SUPPLY	0x2000		/* the hopper is empty */
#define CR11_CSR_ONLINE	0x0400		/* the reader is on line */
#define CR11_CSR_OFFLINE 0x0100		/* the reader is off line */
#define CR11_CSR_COLRDY	0x0080		/* a column is waiting */
#define CR11_CSR_IE	0x0040		/* interrupt enable */
#define CR11_CSR_GO	0x0001		/* read a card */

#define CR11_COLUMNS	80

/*
 * The twelve rows of a column, as the card code of DEC's 029 keypunch.
 * Bits 11 and 10 are the twelve and eleven rows, bit 9 is the zero row and
 * bits 8 to 0 are the rows one to nine, so a blank column is zero.
 */
#define CR11_ROW_12	0x800
#define CR11_ROW_11	0x400
#define CR11_ROW_0	0x200
#define CR11_ROWS_1_9	0x1ff

static const struct {
	u16		punch;
	unsigned char	character;
} cr11_codes[] = {
	{ 0x000, ' ' }, { 0x806, '!' }, { 0x006, '"' }, { 0x042, '#' },
	{ 0x442, '$' }, { 0x222, '%' }, { 0x800, '&' }, { 0x012, '\'' },
	{ 0x812, '(' }, { 0x412, ')' }, { 0x422, '*' }, { 0x80a, '+' },
	{ 0x242, ',' }, { 0x400, '-' }, { 0x842, '.' }, { 0x600, '/' },
	{ 0x200, '0' }, { 0x100, '1' }, { 0x080, '2' }, { 0x040, '3' },
	{ 0x020, '4' }, { 0x010, '5' }, { 0x008, '6' }, { 0x004, '7' },
	{ 0x002, '8' }, { 0x001, '9' }, { 0x082, ':' }, { 0x40a, ';' },
	{ 0x822, '<' }, { 0x00a, '=' }, { 0x20a, '>' }, { 0x206, '?' },
	{ 0x022, '@' },
	{ 0x900, 'A' }, { 0x880, 'B' }, { 0x840, 'C' }, { 0x820, 'D' },
	{ 0x810, 'E' }, { 0x808, 'F' }, { 0x804, 'G' }, { 0x802, 'H' },
	{ 0x801, 'I' }, { 0x500, 'J' }, { 0x480, 'K' }, { 0x440, 'L' },
	{ 0x420, 'M' }, { 0x410, 'N' }, { 0x408, 'O' }, { 0x404, 'P' },
	{ 0x402, 'Q' }, { 0x401, 'R' }, { 0x280, 'S' }, { 0x240, 'T' },
	{ 0x220, 'U' }, { 0x210, 'V' }, { 0x208, 'W' }, { 0x204, 'X' },
	{ 0x202, 'Y' }, { 0x201, 'Z' },
	{ 0x602, '[' }, { 0x406, '\\' }, { 0x502, ']' }, { 0x212, '_' },
};

/* Turn one column of the card into the character it holds */
static unsigned char cr11_decode(u16 punch)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(cr11_codes); i++)
		if (cr11_codes[i].punch == punch)
			return cr11_codes[i].character;

	/* An end of deck card, or something the table does not know */
	return '?';
}

/* A card takes a fifth of a second; allow for a stopped reader */
#define CR11_TIMEOUT	(5 * HZ)

struct cr11 {
	struct device		*parent;
	void __iomem		*regs;
	struct miscdevice	misc;

	struct mutex		mutex;		/* one card at a time */
	spinlock_t		lock;
	wait_queue_head_t	wait;

	u16			card[CR11_COLUMNS];	/* twelve rows of a column */
	unsigned int		columns;	/* columns collected so far */
	bool			card_done;	/* the card is complete */
	bool			empty;		/* the hopper is empty */
	bool			started;
};

static inline u16 cr11_in(struct cr11 *cr, unsigned int reg)
{
	return *(volatile u16 *)(cr->regs + reg);
}

static inline void cr11_out(struct cr11 *cr, unsigned int reg, u16 value)
{
	*(volatile u16 *)(cr->regs + reg) = value;
}

/* Ask the reader for the next card */
static void cr11_start(struct cr11 *cr)
{
	cr->columns = 0;
	cr->card_done = false;
	cr11_out(cr, CR11_REG_CSR, CR11_CSR_IE | CR11_CSR_GO);
}

static irqreturn_t cr11_interrupt(int irq, void *dev_id)
{
	struct cr11 *cr = dev_id;
	unsigned long flags;
	u16 csr;

	spin_lock_irqsave(&cr->lock, flags);
	csr = cr11_in(cr, CR11_REG_CSR);

	if (csr & CR11_CSR_COLRDY) {
		u16 column = cr11_in(cr, CR11_REG_COL) & 0xfff;

		if (cr->columns < CR11_COLUMNS)
			cr->card[cr->columns++] = column;
	}

	if (csr & (CR11_CSR_SUPPLY | CR11_CSR_OFFLINE))
		cr->empty = true;

	if (csr & CR11_CSR_DONE)
		cr->card_done = true;

	spin_unlock_irqrestore(&cr->lock, flags);

	if (cr->card_done || cr->empty)
		wake_up_interruptible(&cr->wait);

	return IRQ_HANDLED;
}

/* Hand one card to the reader of the device, as a line of text */
static ssize_t cr11_read(struct file *file, char __user *buf, size_t count,
			 loff_t *ppos)
{
	struct cr11 *cr = file->private_data;
	unsigned char card[CR11_COLUMNS + 1];
	unsigned int columns, len, i;
	long wait;

	if (mutex_lock_interruptible(&cr->mutex))
		return -ERESTARTSYS;

	if (!cr->started) {
		cr11_start(cr);
		cr->started = true;
	}

	wait = wait_event_interruptible_timeout(cr->wait,
						cr->card_done || cr->empty,
						CR11_TIMEOUT);
	if (wait == 0) {
		/*
		 * Nothing came out of the reader.  If it has gone off line the
		 * hopper ran out before an interrupt could say so, which is the
		 * end of the deck rather than an error.
		 */
		if (cr11_in(cr, CR11_REG_CSR) & (CR11_CSR_SUPPLY | CR11_CSR_OFFLINE))
			cr->empty = true;

		cr->started = false;
		mutex_unlock(&cr->mutex);

		return cr->empty ? 0 : -EIO;
	}

	if (!cr->card_done) {
		/* The hopper is empty: the deck has been read */
		mutex_unlock(&cr->mutex);
		return 0;
	}

	spin_lock_irq(&cr->lock);
	columns = cr->columns;
	for (i = 0; i < columns; i++)
		card[i] = cr11_decode(cr->card[i]);
	spin_unlock_irq(&cr->lock);

	/* Columns past the last punch are blanks */
	while (columns && card[columns - 1] == ' ')
		columns--;

	len = columns;
	card[len++] = '\n';
	if (len > count)
		len = count;

	if (copy_to_user(buf, card, len)) {
		mutex_unlock(&cr->mutex);
		return -EFAULT;
	}

	/* Fetch the next card while the hopper is still full */
	if (!cr->empty)
		cr11_start(cr);

	mutex_unlock(&cr->mutex);

	return len;
}

static int cr11_open(struct inode *inode, struct file *file)
{
	struct miscdevice *misc = file->private_data;

	file->private_data = container_of(misc, struct cr11, misc);

	return 0;
}

static int cr11_release(struct inode *inode, struct file *file)
{
	return 0;
}

static const struct file_operations cr11_fops = {
	.owner		= THIS_MODULE,
	.read		= cr11_read,
	.open		= cr11_open,
	.release	= cr11_release,
	.llseek		= noop_llseek,
};

static int cr11_probe(struct qbus_device *qbus_dev)
{
	struct device *parent = qbus_dev->dev.parent;
	struct cr11 *cr;
	u16 csr;
	int ret;

	if (QBUS_OCTAL_CSR(qbus_dev->csr) != CR11_CSR_ADDR)
		return 1;

	cr = kzalloc(sizeof(*cr), GFP_KERNEL);
	if (cr == NULL)
		return -ENOMEM;

	cr->parent = &qbus_dev->dev;
	mutex_init(&cr->mutex);
	spin_lock_init(&cr->lock);
	init_waitqueue_head(&cr->wait);

	cr->regs = qbus_ioremap(parent, qbus_dev->csr, 8);
	if (cr->regs == NULL) {
		ret = -ENOMEM;
		goto out_free;
	}

	/*
	 * Loading the hopper leaves the reader off line until somebody
	 * presses its reset button; the simulator has a command for that.
	 * Writing the status register clears the error bits it can.
	 */
	cr11_out(cr, CR11_REG_CSR, 0);
	csr = cr11_in(cr, CR11_REG_CSR);
	if (csr & CR11_CSR_OFFLINE)
		dev_warn(cr->parent,
			 "the reader is off line, press its reset button\n");

	ret = qbus_request_irq(parent, qbus_dev->vector, cr11_interrupt, 0,
			       "cr11", cr);
	if (ret) {
		dev_err(cr->parent, "cannot get vector 0%03o\n",
			qbus_dev->vector);
		goto out_unmap;
	}

	cr->misc.minor = MISC_DYNAMIC_MINOR;
	cr->misc.name = "cr0";
	cr->misc.fops = &cr11_fops;
	cr->misc.parent = cr->parent;

	ret = misc_register(&cr->misc);
	if (ret) {
		dev_err(cr->parent, "cannot register the card reader\n");
		goto out_unmap;
	}

	dev_info(cr->parent, "card reader at %06o, vector 0%03o\n",
		 QBUS_OCTAL_CSR(qbus_dev->csr), qbus_dev->vector);

	return 0;

out_unmap:
	qbus_iounmap(cr->regs);
out_free:
	kfree(cr);

	return ret;
}

static struct qbus_driver cr11_driver = {
	.probe	= cr11_probe,
	.drv	= {
		.name	= "cr11",
	},
};

static int __init cr11_init(void)
{
	return qbus_register_driver(&cr11_driver);
}

static void __exit cr11_exit(void)
{
	qbus_unregister_driver(&cr11_driver);
}

module_init(cr11_init);
module_exit(cr11_exit);

MODULE_AUTHOR("Mistral Vibe");
MODULE_DESCRIPTION("CR11 card reader");
MODULE_LICENSE("GPL");
