// SPDX-License-Identifier: GPL-2.0-only
#ifndef __LINUX_PARPORT_FM_H
#define __LINUX_PARPORT_FM_H

#include <asm/io.h>

/* --- register definitions ------------------------------- */

#define CONTROL  0x2
#define STATUS1  0
#define STATUS2  0x2
#define DATA     0
#define INTCTL   0x4

#define BASE     0x800
#define SIZE     5

#define PERRACK  0x06

#define PARPORT_IRQ 12

/* Private data for FM-TOWNS low-level driver. */
struct parport_fm_private {
	/* Contents of CTR. */
	unsigned char ctr;
	/* Contents of DATA. */
	unsigned char data;
};

extern volatile unsigned char parport_pc_ctr;

static __inline__ void parport_fm_write_data(struct parport *p, unsigned char d)
{
	struct parport_fm_private *priv = p->private_data;
	priv->data = d; /* update soft copy */
	outb(d, p->base+DATA);
}

static __inline__ unsigned char parport_fm_read_data(struct parport *p)
{
	struct parport_fm_private *priv = p->private_data;
	return priv->data;
}

static __inline__ void parport_fm_write_control(struct parport *p, unsigned char d)
{
	struct parport_fm_private *priv = p->private_data;
	priv->ctr = d;/* update soft copy */
	outb((d & 0x0f), p->base+CONTROL);
	outb((d >> 4), p->base+INTCTL);
}

static __inline__ unsigned char parport_fm_read_control(struct parport *p)
{
	struct parport_fm_private *priv = p->private_data;
	return priv->ctr;
}

static __inline__ unsigned char parport_fm_frob_control(struct parport *p, unsigned char mask,  unsigned char val)
{
	struct parport_fm_private *priv = p->private_data;
	unsigned char ctr = priv->ctr;
	ctr = (ctr & ~mask) ^ val;
	outb ((ctr & 0x0f), p->base+CONTROL);
	outb ((ctr >> 4), p->base+INTCTL);
	return priv->ctr = ctr; /* update soft copy */
}

static __inline__ unsigned char parport_fm_read_status(struct parport *p)
{
	unsigned char sts;
	if ( (sts = inb(p->base+STATUS1)) & PERRACK )
		sts |= ((inb(p->base+STATUS2) & 0x0f) >> 8);
	return sts;
}

extern void parport_fm_disable_irq(struct parport *p);

static __inline__ void parport_fm_enable_irq(struct parport *p)
{
	outb (0x02, p->base+INTCTL);
}

extern void parport_fm_init_state(struct pardevice *dev, struct parport_state *s);

extern void parport_fm_save_state(struct parport *p, struct parport_state *s);

extern void parport_fm_restore_state(struct parport *p, struct parport_state *s);

extern void parport_fm_inc_use_count(void);

extern void parport_fm_dec_use_count(void);

#endif
