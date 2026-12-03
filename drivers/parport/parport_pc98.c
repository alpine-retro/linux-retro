// SPDX-License-Identifier: GPL-2.0
/*
 * parport_pc98: parallel port driver for NEC PC-9800 series machines.
 *
 * Two register layouts exist.  Old-style machines drive an 8255 PPI:
 * data at 0x40, status at 0x42 (bit 2 is BUSY#) and the strobe through
 * the bit-set/reset form of the control register at 0x46.  New-style
 * machines have an IEEE 1284 port at 0x140 with the usual PC layout.
 * The new port is supported in SPP and PS/2 modes only.
 *
 * Based on the 2.4 parport_98 driver by the Linux/98 project.
 */

#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/module.h>
#include <linux/parport.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#include <asm/io.h>

#define PC98_OLDPORT_DATA	0x40
#define PC98_OLDPORT_STATUS	0x42
#define PC98_OLDPORT_CTRL	0x46
#define PC98_OLDPORT_SIZE	7

#define PC98_PPI_STROBE_ON	0x0e	/* PC7 reset: PSTB# asserted */
#define PC98_PPI_STROBE_OFF	0x0f

#define PC98_NEWPORT_BASE	0x140
#define PC98_NEWPORT_SIZE	3

#define PC98_PRINTER_MODE	0x149
#define PC98_PRINTER_MODE_1284	0x10

struct parport_pc98_private {
	unsigned char ctr;
	unsigned char ctr_writable;
	struct platform_device *pdev;
};

static int io = -1;
static int irq = -1;

module_param_hw(io, int, ioport, 0);
MODULE_PARM_DESC(io, "Base address of the port (0x40 or 0x140; -1 probes both)");
module_param_hw(irq, int, irq, 0);
MODULE_PARM_DESC(irq, "IRQ of the IEEE 1284 port (-1 for polled operation)");

/* --- Common accessors ------------------------------------ */

static void pc98_write_data(struct parport *p, unsigned char d)
{
	outb(d, p->base);
}

static unsigned char pc98_read_data(struct parport *p)
{
	return inb(p->base);
}

/* --- Old-style 8255 port --------------------------------- */

static void pc98_old_write_control(struct parport *p, unsigned char d)
{
	struct parport_pc98_private *priv = p->private_data;

	priv->ctr = d & PARPORT_CONTROL_STROBE;
	outb(priv->ctr ? PC98_PPI_STROBE_ON : PC98_PPI_STROBE_OFF,
	     PC98_OLDPORT_CTRL);
}

static unsigned char pc98_old_read_control(struct parport *p)
{
	struct parport_pc98_private *priv = p->private_data;

	return priv->ctr;
}

static unsigned char pc98_old_frob_control(struct parport *p,
					   unsigned char mask,
					   unsigned char val)
{
	struct parport_pc98_private *priv = p->private_data;

	pc98_old_write_control(p, (priv->ctr & ~mask) ^ val);
	return priv->ctr;
}

static unsigned char pc98_old_read_status(struct parport *p)
{
	unsigned char status = PARPORT_STATUS_ERROR | PARPORT_STATUS_SELECT;

	/* BUSY# (nBUSY: high means ready) is the only status input. */
	if (inb(PC98_OLDPORT_STATUS) & 0x04)
		status |= PARPORT_STATUS_BUSY;

	return status;
}

static void pc98_old_init_state(struct pardevice *dev,
				struct parport_state *s)
{
	s->u.pc.ctr = 0;
}

static void pc98_old_save_state(struct parport *p, struct parport_state *s)
{
	s->u.pc.ctr = pc98_old_read_control(p);
}

static void pc98_old_restore_state(struct parport *p, struct parport_state *s)
{
	pc98_old_write_control(p, s->u.pc.ctr);
}

static void pc98_no_irq(struct parport *p)
{
}

static void pc98_no_direction(struct parport *p)
{
}

static size_t pc98_old_write_compat(struct parport *port, const void *buffer,
				    size_t len, int flags)
{
	const unsigned char *addr = buffer;
	size_t written = 0;

	parport_write_control(port, 0);
	while (written < len) {
		if (parport_wait_peripheral(port, PARPORT_STATUS_BUSY,
					    PARPORT_STATUS_BUSY))
			break;

		parport_write_data(port, addr[written]);
		udelay(1);

		parport_write_control(port, PARPORT_CONTROL_STROBE);
		udelay(1);
		parport_write_control(port, 0);

		written++;
	}

	return written;
}

static size_t pc98_old_read_unavailable(struct parport *port, void *buf,
					size_t len, int flags)
{
	return 0;
}

/* --- New-style IEEE 1284 port ---------------------------- */

static unsigned char pc98_new_frob_control(struct parport *p,
					   unsigned char mask,
					   unsigned char val)
{
	struct parport_pc98_private *priv = p->private_data;

	priv->ctr = ((priv->ctr & ~mask) ^ val) & priv->ctr_writable;
	outb(priv->ctr, p->base + 2);
	return priv->ctr;
}

static void pc98_new_write_control(struct parport *p, unsigned char d)
{
	pc98_new_frob_control(p, 0x0f, d & 0x0f);
}

static unsigned char pc98_new_read_control(struct parport *p)
{
	struct parport_pc98_private *priv = p->private_data;

	return priv->ctr & 0x0f;
}

static unsigned char pc98_new_read_status(struct parport *p)
{
	return inb(p->base + 1);
}

static void pc98_new_enable_irq(struct parport *p)
{
	pc98_new_frob_control(p, 0x10, 0x10);
}

static void pc98_new_disable_irq(struct parport *p)
{
	pc98_new_frob_control(p, 0x10, 0);
}

static void pc98_new_data_forward(struct parport *p)
{
	pc98_new_frob_control(p, 0x20, 0);
}

static void pc98_new_data_reverse(struct parport *p)
{
	pc98_new_frob_control(p, 0x20, 0x20);
}

static void pc98_new_init_state(struct pardevice *dev,
				struct parport_state *s)
{
	s->u.pc.ctr = 0xc | (dev->irq_func ? 0x10 : 0);
}

static void pc98_new_save_state(struct parport *p, struct parport_state *s)
{
	struct parport_pc98_private *priv = p->private_data;

	s->u.pc.ctr = priv->ctr;
}

static void pc98_new_restore_state(struct parport *p, struct parport_state *s)
{
	struct parport_pc98_private *priv = p->private_data;

	priv->ctr = s->u.pc.ctr & priv->ctr_writable;
	outb(priv->ctr, p->base + 2);
}

/* --- Port description ------------------------------------ */

static const struct parport_operations pc98_old_ops = {
	.write_data		= pc98_write_data,
	.read_data		= pc98_read_data,
	.write_control		= pc98_old_write_control,
	.read_control		= pc98_old_read_control,
	.frob_control		= pc98_old_frob_control,
	.read_status		= pc98_old_read_status,
	.enable_irq		= pc98_no_irq,
	.disable_irq		= pc98_no_irq,
	.data_forward		= pc98_no_direction,
	.data_reverse		= pc98_no_direction,
	.init_state		= pc98_old_init_state,
	.save_state		= pc98_old_save_state,
	.restore_state		= pc98_old_restore_state,
	.compat_write_data	= pc98_old_write_compat,
	.nibble_read_data	= pc98_old_read_unavailable,
	.byte_read_data		= pc98_old_read_unavailable,
	.owner			= THIS_MODULE,
};

static const struct parport_operations pc98_new_ops = {
	.write_data		= pc98_write_data,
	.read_data		= pc98_read_data,
	.write_control		= pc98_new_write_control,
	.read_control		= pc98_new_read_control,
	.frob_control		= pc98_new_frob_control,
	.read_status		= pc98_new_read_status,
	.enable_irq		= pc98_new_enable_irq,
	.disable_irq		= pc98_new_disable_irq,
	.data_forward		= pc98_new_data_forward,
	.data_reverse		= pc98_new_data_reverse,
	.init_state		= pc98_new_init_state,
	.save_state		= pc98_new_save_state,
	.restore_state		= pc98_new_restore_state,
	.compat_write_data	= parport_ieee1284_write_compat,
	.nibble_read_data	= parport_ieee1284_read_nibble,
	.byte_read_data		= parport_ieee1284_read_byte,
	.owner			= THIS_MODULE,
};

/* --- Detection and registration -------------------------- */

static bool pc98_new_port_present(unsigned long base)
{
	unsigned char r;

	outb(0x0c, base + 2);
	r = inb(base + 2);
	if ((r & 0x0f) == 0x0c) {
		outb(0x0e, base + 2);
		r = inb(base + 2);
		outb(0x0c, base + 2);
		if ((r & 0x0f) == 0x0e)
			return true;
	}

	outb(0xaa, base);
	if (inb(base) == 0xaa) {
		outb(0x55, base);
		if (inb(base) == 0x55) {
			outb(0, base);
			return true;
		}
	}

	outb(0x0c, base + 2);
	return false;
}

static bool pc98_old_port_present(void)
{
	unsigned char a, b;

	outb(0xaa, PC98_OLDPORT_DATA);
	a = inb(PC98_OLDPORT_DATA);
	outb(0x55, PC98_OLDPORT_DATA);
	b = inb(PC98_OLDPORT_DATA);
	outb(0, PC98_OLDPORT_DATA);

	return a == 0xaa && b == 0x55;
}

/*
 * On machines where 0x140 is not an IEEE 1284 port it mirrors the old
 * data register; the mode bit staying put is what tells us apart.
 */
static bool pc98_ieee1284_capable(void)
{
	unsigned char mode = inb(PC98_PRINTER_MODE);

	outb(mode | PC98_PRINTER_MODE_1284, PC98_PRINTER_MODE);
	if (!(inb(PC98_PRINTER_MODE) & PC98_PRINTER_MODE_1284))
		return false;

	outb(mode & ~PC98_PRINTER_MODE_1284, PC98_PRINTER_MODE);
	outb(0x11, PC98_NEWPORT_BASE);
	if (inb(PC98_NEWPORT_BASE) == 0x11)
		return false;

	outb(mode | PC98_PRINTER_MODE_1284, PC98_PRINTER_MODE);
	return true;
}

static void pc98_ps2_supported(struct parport *p)
{
	struct parport_pc98_private *priv = p->private_data;
	int ok = 0;

	parport_data_reverse(p);
	parport_write_data(p, 0x55);
	if (parport_read_data(p) != 0x55)
		ok++;
	parport_write_data(p, 0xaa);
	if (parport_read_data(p) != 0xaa)
		ok++;
	parport_data_forward(p);

	if (ok)
		p->modes |= PARPORT_MODE_TRISTATE;
	else
		priv->ctr_writable &= ~0x20;
}

static struct parport *pc98_register_port(unsigned long base, bool old_style)
{
	struct platform_device *pdev;
	struct parport_pc98_private *priv;
	struct parport_operations *ops;
	struct parport *p;

	if (!request_region(base, old_style ? PC98_OLDPORT_SIZE
					    : PC98_NEWPORT_SIZE,
			    "parport_pc98"))
		return NULL;

	ops = kmemdup(old_style ? &pc98_old_ops : &pc98_new_ops,
		      sizeof(*ops), GFP_KERNEL);
	priv = kzalloc(sizeof(*priv), GFP_KERNEL);
	if (!ops || !priv) {
		kfree(ops);
		kfree(priv);
		goto out_region;
	}

	priv->ctr = 0xc;
	priv->ctr_writable = ~0x10;

	pdev = platform_device_register_simple("parport_pc98", base, NULL, 0);
	if (IS_ERR(pdev))
		pdev = NULL;
	else
		priv->pdev = pdev;

	p = parport_register_port(base, old_style ? PARPORT_IRQ_NONE : irq,
				  PARPORT_DMA_NONE, ops);
	if (!p)
		goto out_pdev;

	p->dev = pdev ? &pdev->dev : NULL;
	p->private_data = priv;
	p->modes = PARPORT_MODE_PCSPP | PARPORT_MODE_SAFEININT;
	p->size = old_style ? PC98_OLDPORT_SIZE : PC98_NEWPORT_SIZE;

	if (old_style) {
		parport_write_control(p, 0);
		parport_write_data(p, 0);
		pr_info("%s: PC-9800 old-style port at 0x%lx\n",
			p->name, p->base);
	} else {
		pc98_ps2_supported(p);
		parport_write_data(p, 0);
		parport_data_forward(p);

		if (p->irq != PARPORT_IRQ_NONE) {
			priv->ctr_writable |= 0x10;
			if (request_irq(p->irq, parport_irq_handler, 0,
					p->name, p)) {
				pr_warn("%s: irq %d in use, using polling\n",
					p->name, p->irq);
				p->irq = PARPORT_IRQ_NONE;
				priv->ctr_writable &= ~0x10;
			}
		}

		pr_info("%s: PC-9800 port at 0x%lx", p->name, p->base);
		if (p->irq != PARPORT_IRQ_NONE)
			pr_cont(", irq %d", p->irq);
		pr_cont(" [%s%s]\n",
			"SPP", (p->modes & PARPORT_MODE_TRISTATE) ? ",PS2" : "");
	}

	parport_announce_port(p);
	return p;

out_pdev:
	if (pdev)
		platform_device_unregister(pdev);
	kfree(priv);
	kfree(ops);
out_region:
	release_region(base, old_style ? PC98_OLDPORT_SIZE
				       : PC98_NEWPORT_SIZE);
	return NULL;
}

static struct parport *pc98_port;

static int __init pc98_parport_init(void)
{
	if (io >= 0) {
		pc98_port = pc98_register_port(io, io == PC98_OLDPORT_DATA);
	} else if (pc98_ieee1284_capable() &&
		   pc98_new_port_present(PC98_NEWPORT_BASE)) {
		pc98_port = pc98_register_port(PC98_NEWPORT_BASE, false);
	} else if (pc98_old_port_present()) {
		pc98_port = pc98_register_port(PC98_OLDPORT_DATA, true);
	}

	return pc98_port ? 0 : -ENODEV;
}

static void __exit pc98_parport_exit(void)
{
	struct parport *p = pc98_port;
	struct parport_pc98_private *priv;
	struct parport_operations *ops;
	struct platform_device *pdev;

	if (!p)
		return;

	priv = p->private_data;
	ops = p->ops;
	pdev = priv->pdev;

	parport_remove_port(p);
	if (p->irq != PARPORT_IRQ_NONE)
		free_irq(p->irq, p);
	release_region(p->base, p->size);
	kfree(priv);
	parport_put_port(p);
	kfree(ops);
	if (pdev)
		platform_device_unregister(pdev);
}

module_init(pc98_parport_init);
module_exit(pc98_parport_exit);

MODULE_DESCRIPTION("NEC PC-9800 parallel port driver");
MODULE_LICENSE("GPL");
