// SPDX-License-Identifier: GPL-2.0-only
/* Low-level parallel-port routines for FM-TOWNS
 *
 * 1999/12/23 FUTAMURA Eiji
 *
 * based on
 *
 * Low-level parallel-port routines for 8255-based PC-style hardware.
 * 
 * Authors: Phil Blundell <Philip.Blundell@pobox.com>
 *          Tim Waugh <tim@cyberelk.demon.co.uk>
 *	    Jose Renau <renau@acm.org>
 *          David Campbell <campbell@torque.net>
 *          Andrea Arcangeli
 *
 * based on work by Grant Guenther <grant@torque.net> and Phil Blundell.
 *
 * Cleaned up include files - Russell King <linux@arm.uk.linux.org>
 */

/* This driver should work with FM-TOWNS.
 * The register layout is:
 *
 *	base+0(write)	data
 *	base+0(read)	status1
 *	base+2(read)	status2
 *	base+2(write)	control
 *	base+4(write)	interrupt control
 *
 * All registers are 8 bits wide.
 */

#include <linux/module.h>
#include <linux/sched.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/slab.h>

#include <asm/io.h>

#include <linux/parport.h>
#include <linux/parport_fm.h>

static struct parport *this_port = NULL;

static irqreturn_t parport_fm_interrupt(int irq, void *dev_id)
{
	inb(BASE+STATUS2);
	outb(0x00, INTCTL);
	parport_generic_irq((struct parport *) dev_id);

	return IRQ_HANDLED;
}

void parport_fm_disable_irq(struct parport *p)
{
	outb (0x00, p->base+INTCTL);
}

static void parport_fm_data_forward(struct parport *p)
{
	return;
}

void parport_fm_init_state(struct pardevice *dev, struct parport_state *s)
{
	s->u.pc.ctr = 0x0;
}

void parport_fm_save_state(struct parport *p, struct parport_state *s)
{
	s->u.pc.ctr = parport_fm_read_control(p);
}

void parport_fm_restore_state(struct parport *p, struct parport_state *s)
{
	parport_fm_write_control(p, s->u.pc.ctr);
}

struct parport_operations parport_fm_ops = 
{
	.write_data	= parport_fm_write_data,
	.read_data	= parport_fm_read_data,

	.write_control	= parport_fm_write_control,
	.read_control	= parport_fm_read_control,
	.frob_control	= parport_fm_frob_control,

	.read_status	= parport_fm_read_status,

	.enable_irq	= parport_fm_enable_irq,
	.disable_irq	= parport_fm_disable_irq,

	.data_forward   = parport_fm_data_forward,
	.data_reverse   = NULL, /* parport_fm_data_reverse, */
	                  
	.init_state     = parport_fm_init_state,
	.save_state     = parport_fm_save_state,
	.restore_state  = parport_fm_restore_state,
	                  
	.compat_write_data	= parport_ieee1284_write_compat,
	.nibble_read_data	= parport_ieee1284_read_nibble,
	.byte_read_data		= parport_ieee1284_read_byte,

	.owner		= THIS_MODULE,
};

#ifdef MODULE
static char *poll = NULL;
module_param(poll, charp, 0);

static int parse_parport_params(void)
{	
	int irqval = PARPORT_IRQ;
	if (poll) {
		if (!strncmp(poll, "on", 2))
			irqval = PARPORT_IRQ_NONE;
		else if (strncmp(poll, "off", 3))
			printk("parport: bad poll specifier `%s'\n", poll);
	}
	return irqval;
}
#else
static int temp_irqval __initdata = 12;

static int __init parport_setup (char *str)
{
	if (!strncmp(str, "poll", 4)) {
	    temp_irqval = PARPORT_IRQ_NONE;
	    return 0;
	}
}

static int __init parse_parport_params(void)
{	
	return temp_irqval;
}

__setup ("parport=", parport_setup);
#endif

/* "Parser" ends here */

/* --- Initialisation code -------------------------------- */
static int __init parport_fm_init(void)
{
    struct parport_fm_private *priv;
    struct parport_operations *ops;
    struct parport *p;
    int irq;

    irq = parse_parport_params();

    if (!request_region(BASE, SIZE, "parport_fm")) return 0;
    priv = kzalloc (sizeof (*priv), GFP_KERNEL);
    if (!priv) {
	/* Not enough memory. */
	printk (KERN_DEBUG "parport : no memory!\n");
	return -ENOMEM;
    }
    ops = kzalloc (sizeof (*ops), GFP_KERNEL);
    if (!ops) {
	printk (KERN_DEBUG "parport: no memory for ops!\n");
	kfree (priv);
	return -ENOMEM;
    }
    if (!(p = parport_register_port(BASE, irq, PARPORT_DMA_NONE, ops))) {
	kfree (priv);
	kfree (ops);
	return -ENODEV;
    }
    memcpy (ops, &parport_fm_ops, sizeof (struct parport_operations));

    priv->ctr = 0x0;
    p->size = SIZE;
    p->private_data = priv;
    p->dev = NULL;

    printk(KERN_INFO "%s: FM-TOWNS built-in port at 0x%lx", p->name, p->base);
    if (p->irq != PARPORT_IRQ_NONE)
	printk(", irq %d", p->irq);
    if (p->dma == PARPORT_DMA_AUTO)		
	p->dma = PARPORT_DMA_NONE;
    if (p->dma != PARPORT_DMA_NONE)
	printk(", dma %d", p->dma);
    printk("\n");

    request_region (p->base, p->size, p->name);

    if (p->irq != PARPORT_IRQ_NONE) {
	if (request_irq (p->irq, parport_fm_interrupt,
			 0, p->name, p)) {
	    printk (KERN_WARNING "%s: irq %d in use, "
		    "resorting to polled operation\n",
		    p->name, p->irq);
	    p->irq = PARPORT_IRQ_NONE;
	    p->dma = PARPORT_DMA_NONE;
	}
    }

    this_port = p;
    parport_announce_port(p);

    return 0;
}

static void __exit parport_fm_exit(void)
{
	struct parport_operations *ops;

	ops = this_port->ops;
	parport_remove_port(this_port);
	if (this_port->irq != PARPORT_IRQ_NONE)
	    free_irq(this_port->irq, this_port);
	release_region(this_port->base, this_port->size);
	kfree (this_port->private_data);
	parport_put_port(this_port);
	kfree (ops);
}

MODULE_AUTHOR("FURAMURA Eiji, others");
MODULE_DESCRIPTION("FM-TOWNS parallel port driver");
MODULE_LICENSE("GPL");
module_init(parport_fm_init)
module_exit(parport_fm_exit)
