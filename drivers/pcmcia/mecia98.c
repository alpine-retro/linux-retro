// SPDX-License-Identifier: GPL-2.0
/*
 * PC-9801 note series 110-pin PC Card slot (NEC MECIA controller).
 *
 * The note machines expose their single quasi-PC Card slot through the
 * MECIA chip: a fixed set of byte and word registers scattered over the
 * PC-98 I/O space.  Card memory is banked through an 8 KiB window at
 * 0xda000 in 8 KiB pages, I/O is translated through a 128-byte mapping
 * whose system-side base is set by a module parameter.
 *
 * The controller cannot switch Vcc off, cannot assert card reset and has
 * no card-detect interrupt, so insertion and removal are polled.  Linux
 * writes the system-side I/O base into the CIS IOBASE registers of
 * configurable-base cards, while MECIA decodes a separate card-side
 * base, so only cards with DIP-switched, fixed decode are fully
 * supported.  This matches the population of 110-pin note cards.
 */

#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/timer.h>

#include <pcmcia/ss.h>

/* MECIA register block, scattered over the PC-98 I/O space. */
#define MECIA98_REG0		0x0a8e	/* byte */
#define MECIA98_REG1		0x1a8e	/* byte */
#define MECIA98_REG2		0x2a8e	/* byte */
#define MECIA98_REG3		0x3a8e	/* byte: interrupt select */
#define MECIA98_REG4		0x4a8e	/* word: PC-98 side I/O base */
#define MECIA98_REG5		0x5a8e	/* word: card side I/O base */
#define MECIA98_REG7		0x7a8e	/* byte */
#define MECIA98_REG_WINSEL	0x1e8e	/* byte: memory window select */
#define MECIA98_REG_PAGOFS	0x0e8e	/* word: memory page offset */

#define MECIA98_MAPWIN		0x84	/* map card at 0xda000 */
#define MECIA98_UNMAPWIN	0x00

#define MECIA98_CARDEXIST	0x08	/* REG1: card present */

#define MECIA98_MAPIO		0x80	/* REG2: enable I/O mapping */
#define MECIA98_8BIT		0x20	/* REG2: 8-bit bus width */
#define MECIA98_MAP128		0x10	/* REG2: 128-byte I/O mapping */
#define MECIA98_VCC3P3V		0x02	/* REG2: Vcc 3.3 V instead of 5 V */

#define MECIA98_INT_IRQ3	0xf8
#define MECIA98_INT_IRQ5	0xf9
#define MECIA98_INT_IRQ6	0xfa
#define MECIA98_INT_IRQ10	0xfc
#define MECIA98_INT_IRQ12	0xfd
#define MECIA98_INTDISABLE	0xff

#define MECIA98_ATTRMEM		0x20	/* REG7: attribute memory */
#define MECIA98_VPP12V		0x10	/* REG7: Vpp 12 V instead of 5 V */

#define MECIA98_MEM_BASE	0xda000
#define MECIA98_MEM_SIZE	0x2000

#define MECIA98_IO_WINDOW	0x800	/* system span of the I/O mapping */
#define MECIA98_IO_PAGE_BITS	7	/* card side base is 128-aligned */

#define MECIA98_IRQ_MASK	(BIT(3) | BIT(5) | BIT(6) | BIT(10) | BIT(12))

static unsigned int io_base = 0x80d0;
module_param(io_base, uint, 0444);
MODULE_PARM_DESC(io_base, "System-side base of the MECIA I/O window");

struct mecia98_socket {
	struct pcmcia_socket socket;
	struct timer_list poll_timer;
	struct resource io_win;
	unsigned int io_base;
	unsigned int io_card;
	u16 saved_winsel;
	u16 saved_pagofs;
	u8 last_reg1;
	bool powered;
	bool mem_active;
};

static struct platform_device *mecia98_device;
static struct mecia98_socket *mecia98_socket;

static const struct {
	u16 start;
	u16 len;
} mecia98_regions[] = {
	{ MECIA98_REG0, 1 },
	{ MECIA98_REG1, 1 },
	{ MECIA98_REG2, 1 },
	{ MECIA98_REG3, 1 },
	{ MECIA98_REG4, 2 },
	{ MECIA98_REG5, 2 },
	{ MECIA98_REG7, 1 },
	{ MECIA98_REG_PAGOFS, 2 },
	{ MECIA98_REG_WINSEL, 1 },
};

static inline struct mecia98_socket *to_mecia98(struct pcmcia_socket *s)
{
	return container_of(s, struct mecia98_socket, socket);
}

/*
 * The card side I/O base of a 128-byte mapping lives in REG5, with its
 * bits 4..6 moved into bits 8..10 of the system-side address.
 */
static unsigned int mecia98_sys_offset(unsigned int card)
{
	return ((card & 0x70) << 4) | (card & 0x0f);
}

static void mecia98_reset(struct pcmcia_socket *s)
{
	struct mecia98_socket *m = to_mecia98(s);

	outb(0, MECIA98_REG0);
	outb(inb(MECIA98_REG2) & ~MECIA98_MAPIO, MECIA98_REG2);
	outb(MECIA98_INTDISABLE, MECIA98_REG3);
	outb(0, MECIA98_REG1);

	m->powered = false;
	m->mem_active = false;
}

static int mecia98_ss_init(struct pcmcia_socket *s)
{
	mecia98_reset(s);
	return 0;
}

static int mecia98_get_status(struct pcmcia_socket *s, u_int *value)
{
	struct mecia98_socket *m = to_mecia98(s);
	u_int status = SS_READY;

	if (inb(MECIA98_REG1) & MECIA98_CARDEXIST)
		status |= SS_DETECT;
	if (m->powered)
		status |= SS_POWERON;

	*value = status;
	return 0;
}

static int mecia98_set_socket(struct pcmcia_socket *s,
			      struct socket_state_t *state)
{
	struct mecia98_socket *m = to_mecia98(s);
	u8 reg2, reg7, reg3;

	switch (state->Vcc) {
	case 0:
	case 33:
	case 50:
		break;
	default:
		return -EINVAL;
	}

	switch (state->Vpp) {
	case 0:
	case 33:
	case 50:
	case 120:
		break;
	default:
		return -EINVAL;
	}

	switch (state->io_irq) {
	case 0:
		reg3 = MECIA98_INTDISABLE;
		break;
	case 3:
		reg3 = MECIA98_INT_IRQ3;
		break;
	case 5:
		reg3 = MECIA98_INT_IRQ5;
		break;
	case 6:
		reg3 = MECIA98_INT_IRQ6;
		break;
	case 10:
		reg3 = MECIA98_INT_IRQ10;
		break;
	case 12:
		reg3 = MECIA98_INT_IRQ12;
		break;
	default:
		return -EINVAL;
	}

	reg2 = inb(MECIA98_REG2) & ~MECIA98_VCC3P3V;
	if (state->Vcc == 33)
		reg2 |= MECIA98_VCC3P3V;
	if (state->Vcc && reg2 != inb(MECIA98_REG2)) {
		outb(reg2, MECIA98_REG2);
		msleep(100);
	}
	m->powered = state->Vcc != 0;

	reg7 = inb(MECIA98_REG7) & ~MECIA98_VPP12V;
	if (state->Vpp == 120)
		reg7 |= MECIA98_VPP12V;
	if (reg7 != inb(MECIA98_REG7)) {
		outb(reg7, MECIA98_REG7);
		msleep(100);
	}

	outb(reg3, MECIA98_REG3);

	return 0;
}

static int mecia98_find_io(struct pcmcia_socket *s, unsigned int attr,
			   unsigned int *base, unsigned int num,
			   unsigned int align, struct resource **parent)
{
	struct mecia98_socket *m = to_mecia98(s);

	if (!num)
		return -EINVAL;

	m->io_card = *base & ~((1 << MECIA98_IO_PAGE_BITS) - 1);

	*base = m->io_base + mecia98_sys_offset(*base);
	*parent = NULL;

	m->io_win.start = *base;
	m->io_win.end = *base + num - 1;
	m->io_win.flags = attr | IORESOURCE_IO;

	return 0;
}

static int mecia98_set_io_map(struct pcmcia_socket *s,
			      struct pccard_io_map *io)
{
	struct mecia98_socket *m = to_mecia98(s);
	u8 reg2;

	if (io->map != 0)
		return 0;

	if (!(io->flags & MAP_ACTIVE)) {
		outb(inb(MECIA98_REG2) & ~MECIA98_MAPIO, MECIA98_REG2);
		return 0;
	}

	reg2 = inb(MECIA98_REG2) & 0x0f;
	if (!(io->flags & MAP_16BIT))
		reg2 |= MECIA98_8BIT;
	reg2 |= MECIA98_MAPIO | MECIA98_MAP128;

	outb(reg2, MECIA98_REG2);
	outw(m->io_base, MECIA98_REG4);
	outw(m->io_card, MECIA98_REG5);
	return 0;
}

static int mecia98_set_mem_map(struct pcmcia_socket *s,
			       struct pccard_mem_map *map)
{
	struct mecia98_socket *m = to_mecia98(s);
	u8 reg1, reg7;

	if (!(map->flags & MAP_ACTIVE)) {
		if (m->mem_active) {
			outb(0, MECIA98_REG0);
			reg1 = inb(MECIA98_REG1);
			outb((reg1 & 0xfc) | 0x02, MECIA98_REG1);
			outb(m->saved_winsel, MECIA98_REG_WINSEL);
			outw(m->saved_pagofs, MECIA98_REG_PAGOFS);
			m->mem_active = false;
		}
		return 0;
	}

	if (!m->mem_active) {
		outb(0, MECIA98_REG0);
		reg1 = inb(MECIA98_REG1);
		outb((reg1 & 0xfc) | 0x02, MECIA98_REG1);
		m->saved_winsel = inb(MECIA98_REG_WINSEL);
		m->saved_pagofs = inw(MECIA98_REG_PAGOFS);
		m->mem_active = true;
	}

	outb(MECIA98_MAPWIN, MECIA98_REG_WINSEL);
	outw(map->card_start >> 13, MECIA98_REG_PAGOFS);

	reg7 = inb(MECIA98_REG7);
	if (map->flags & MAP_ATTRIB)
		reg7 |= MECIA98_ATTRMEM;
	else
		reg7 &= ~MECIA98_ATTRMEM;
	outb(reg7, MECIA98_REG7);

	outb(MECIA98_MAPWIN, MECIA98_REG_WINSEL);

	map->static_start = MECIA98_MEM_BASE;
	map->flags &= MAP_ACTIVE | MAP_ATTRIB | MAP_16BIT;

	return 0;
}

static struct pccard_operations mecia98_ops = {
	.init		= mecia98_ss_init,
	.get_status	= mecia98_get_status,
	.set_socket	= mecia98_set_socket,
	.set_io_map	= mecia98_set_io_map,
	.set_mem_map	= mecia98_set_mem_map,
};

static int mecia98_resource_init(struct pcmcia_socket *s)
{
	s->resource_setup_done = 1;
	return 0;
}

static struct pccard_resource_ops mecia98_resource_ops = {
	.validate_mem	= NULL,
	.find_io	= mecia98_find_io,
	.find_mem	= NULL,
	.init		= mecia98_resource_init,
	.exit		= NULL,
};

static void mecia98_poll(struct timer_list *t)
{
	struct mecia98_socket *m = from_timer(m, t, poll_timer);
	u8 reg1 = inb(MECIA98_REG1);

	if ((reg1 ^ m->last_reg1) & MECIA98_CARDEXIST) {
		m->last_reg1 = reg1;
		pcmcia_parse_events(&m->socket, SS_DETECT);
	}

	mod_timer(&m->poll_timer, jiffies + msecs_to_jiffies(500));
}

static int __init mecia98_init(void)
{
	struct mecia98_socket *m;
	int ret = -EBUSY;
	int i;

	if (inb(MECIA98_REG0) == 0xff)
		return -ENODEV;

	mecia98_device = platform_device_register_simple("mecia98", -1,
							 NULL, 0);
	if (IS_ERR(mecia98_device))
		return PTR_ERR(mecia98_device);

	m = kzalloc(sizeof(*m), GFP_KERNEL);
	if (!m) {
		ret = -ENOMEM;
		goto err_device;
	}

	for (i = 0; i < ARRAY_SIZE(mecia98_regions); i++) {
		if (!request_region(mecia98_regions[i].start,
				    mecia98_regions[i].len, "mecia98"))
			goto err_regions;
	}

	if (!request_region(io_base, MECIA98_IO_WINDOW, "mecia98"))
		goto err_regions;

	m->io_base = io_base;
	m->io_win.name = "mecia98 io";
	m->io_win.flags = IORESOURCE_IO;

	m->socket.owner = THIS_MODULE;
	m->socket.dev.parent = &mecia98_device->dev;
	m->socket.ops = &mecia98_ops;
	m->socket.resource_ops = &mecia98_resource_ops;
	m->socket.features = SS_CAP_STATIC_MAP | SS_CAP_PCCARD;
	m->socket.map_size = MECIA98_MEM_SIZE;
	m->socket.irq_mask = MECIA98_IRQ_MASK;
	m->socket.io[0].res = &m->io_win;

	timer_setup(&m->poll_timer, mecia98_poll, 0);

	mecia98_reset(&m->socket);
	m->last_reg1 = inb(MECIA98_REG1);

	ret = pcmcia_register_socket(&m->socket);
	if (ret)
		goto err_io;

	mecia98_socket = m;
	mod_timer(&m->poll_timer, jiffies + msecs_to_jiffies(500));
	return 0;

err_io:
	release_region(io_base, MECIA98_IO_WINDOW);
err_regions:
	while (--i >= 0)
		release_region(mecia98_regions[i].start,
			       mecia98_regions[i].len);
	kfree(m);
err_device:
	platform_device_unregister(mecia98_device);
	mecia98_device = NULL;
	return ret;
}

static void __exit mecia98_exit(void)
{
	struct mecia98_socket *m = mecia98_socket;

	timer_shutdown_sync(&m->poll_timer);
	pcmcia_unregister_socket(&m->socket);

	release_region(m->io_base, MECIA98_IO_WINDOW);
	for (int i = 0; i < ARRAY_SIZE(mecia98_regions); i++)
		release_region(mecia98_regions[i].start,
			       mecia98_regions[i].len);

	platform_device_unregister(mecia98_device);
	kfree(m);
}

module_init(mecia98_init);
module_exit(mecia98_exit);

MODULE_DESCRIPTION("PC-9800 MECIA PCMCIA socket driver");
MODULE_LICENSE("GPL");
