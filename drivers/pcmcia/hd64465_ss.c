// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * PCMCIA socket driver for the Hitachi HD64465 companion chip.
 *
 * Ported from the historical linux-hpc driver:
 *   Copyright (C) 2000 PocketPenguins Inc.
 *   Authors: Greg Banks <gbanks@pocketpenguins.com>, Andriy Skulysh
 *
 * Two sockets are supported.  Socket 0 is PCMCIA (I/O cards), socket 1
 * accepts PC cards as well.  Card voltages are controlled through the
 * TPS2206 serial power switch exposed by HD64465_REG_PCCPSR.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/ioport.h>
#include <linux/slab.h>
#include <linux/io.h>

#include <pcmcia/ss.h>

#include <asm/hd64465/hd64465.h>
#include <asm/hd64465/io.h>

#define DRV_NAME "hd64465-pcmcia"
#define HS_MAX_SOCKETS 2

/* Register offsets from the socket's ISR register */
#define HS_ISR		0x00
#define HS_GCR		0x02
#define HS_CSCR		0x04
#define HS_CSCIER	0x06
#define HS_SCR		0x08

struct hs_socket {
	int number;
	unsigned int irq;		/* HD64465 secondary IRQ for status changes */
	unsigned long mem_base;
	struct resource mem_resource;
	socket_state_t state;
	pccard_io_map io_maps[MAX_IO_WIN];
	pccard_mem_map mem_maps[MAX_WIN];
	struct pcmcia_socket socket;
};

static struct hs_socket hs_sockets[HS_MAX_SOCKETS];

static const int hs_hwirq[HS_MAX_SOCKETS] = {
	HD64465_IRQ_PCMCIA0 - HD64465_IRQ_BASE,
	HD64465_IRQ_PCMCIA1 - HD64465_IRQ_BASE,
};
static const unsigned long hs_mem_base[HS_MAX_SOCKETS] = {
	HD64465_PCC0_BASE, HD64465_PCC1_BASE,
};

#define hs_in(sp, r)	hd64465_readb(HD64465_REG_PCC0ISR + (sp)->number * 0x10 + (r))
#define hs_out(sp, v, r) hd64465_writeb((v), HD64465_REG_PCC0ISR + (sp)->number * 0x10 + (r))

/* TPS2206 control nibbles: index = 0V/3.3V/5V */
static const u8 hs_tps2206_avcc[3] = { 0x00, 0x04, 0x08 };
static const u8 hs_tps2206_bvcc[3] = { 0x00, 0x80, 0x40 };

static int hs_set_voltages(struct hs_socket *sp, int vcc, int vpp)
{
	u16 psr;
	int vcci;

	switch (vcc) {
	case 0:
		vcci = 0;
		break;
	case 33:
		vcci = 1;
		break;
	case 50:
		vcci = 2;
		break;
	default:
		return 0;
	}
	/* 12V Vpp is not supported by the TPS2206 */
	if (vpp != 0 && vpp != vcc)
		return 0;

	psr = hd64465_readw(HD64465_REG_PCCPSR);
	if (sp->number == 0) {
		psr &= 0x0f;
		psr |= hs_tps2206_avcc[vcci];
		psr |= (vpp == 0 ? 0 : 0x02);
	} else {
		psr &= 0xf0;
		psr |= hs_tps2206_bvcc[vcci];
		psr |= (vpp == 0 ? 0 : 0x20);
	}
	hd64465_writew(psr, HD64465_REG_PCCPSR);
	return 1;
}

static int hs_init(struct pcmcia_socket *s)
{
	struct hs_socket *sp = container_of(s, struct hs_socket, socket);

	sp->state.Vcc = 0;
	sp->state.Vpp = 0;
	hs_set_voltages(sp, 0, 0);
	return 0;
}

static int hs_suspend(struct pcmcia_socket *s)
{
	struct hs_socket *sp = container_of(s, struct hs_socket, socket);
	u8 gcr = hs_in(sp, HS_GCR);

	gcr &= ~HD64465_PCCGCR_PDRV;
	hs_out(sp, gcr, HS_GCR);
	hs_set_voltages(sp, 0, 0);
	return 0;
}

static int hs_get_status(struct pcmcia_socket *s, u_int *value)
{
	struct hs_socket *sp = container_of(s, struct hs_socket, socket);
	u8 isr = hs_in(sp, HS_ISR);
	u32 status = 0;

	/* Card is present only when both CD pins are low */
	if ((isr & HD64465_PCCISR_PCD_MASK) == 0) {
		status |= SS_DETECT;

		switch (isr & HD64465_PCCISR_PBVD_MASK) {
		case HD64465_PCCISR_PBVD_BATGOOD:
			break;
		case HD64465_PCCISR_PBVD_BATWARN:
			status |= SS_BATWARN;
			break;
		default:
			status |= SS_BATDEAD;
			break;
		}

		if (isr & HD64465_PCCISR_PREADY)
			status |= SS_READY;
		if (isr & HD64465_PCCISR_PMWP)
			status |= SS_WRPROT;

		switch (isr & (HD64465_PCCISR_PVS2 | HD64465_PCCISR_PVS1)) {
		case HD64465_PCCISR_PVS1:
			/* X.XV card: not supported */
			status = 0;
			break;
		case 0:
		case HD64465_PCCISR_PVS2:
			status |= SS_3VCARD;
			break;
		default:	/* both set = 5V */
			break;
		}

		if (sp->state.Vcc != 0 || sp->state.Vpp != 0)
			status |= SS_POWERON;
	}

	*value = status;
	return 0;
}

static void hs_update_csc(u32 changed, u32 csc_mask, u32 mask, u8 bit, u8 *cscier)
{
	if (changed & mask) {
		if (csc_mask & mask)
			*cscier |= bit;
		else
			*cscier &= ~bit;
	}
}

static int hs_set_socket(struct pcmcia_socket *s, socket_state_t *state)
{
	struct hs_socket *sp = container_of(s, struct hs_socket, socket);
	unsigned long flags;
	u32 changed;
	u8 cscier, gcr;

	local_irq_save(flags);

	if (state->Vcc != sp->state.Vcc || state->Vpp != sp->state.Vpp) {
		if (!hs_set_voltages(sp, state->Vcc, state->Vpp)) {
			local_irq_restore(flags);
			return -EINVAL;
		}
	}

	changed = sp->state.csc_mask ^ state->csc_mask;
	cscier = hs_in(sp, HS_CSCIER);

	hs_update_csc(changed, state->csc_mask, SS_DETECT,
		      HD64465_PCCCSCIER_PCDE, &cscier);
	hs_update_csc(changed, state->csc_mask, SS_READY,
		      HD64465_PCCCSCIER_PRE, &cscier);
	hs_update_csc(changed, state->csc_mask, SS_BATDEAD,
		      HD64465_PCCCSCIER_PBDE, &cscier);
	hs_update_csc(changed, state->csc_mask, SS_BATWARN,
		      HD64465_PCCCSCIER_PBWE, &cscier);
	hs_update_csc(changed, state->csc_mask, SS_STSCHG,
		      HD64465_PCCCSCIER_PSCE, &cscier);

	/* Enable level-triggered IREQ when an I/O card is configured. */
	if (state->flags & SS_IOCARD)
		cscier = (cscier & ~HD64465_PCCCSCIER_PIREQE_MASK) |
			 HD64465_PCCCSCIER_PIREQE_LEVEL;
	else
		cscier &= ~HD64465_PCCCSCIER_PIREQE_MASK;
	hs_out(sp, cscier, HS_CSCIER);

	changed = sp->state.flags ^ state->flags;
	gcr = hs_in(sp, HS_GCR);

	if (changed & SS_IOCARD) {
		if (state->flags & SS_IOCARD)
			gcr |= HD64465_PCCGCR_PCCT;
		else
			gcr &= ~HD64465_PCCGCR_PCCT;
	}
	if (changed & SS_RESET) {
		if (state->flags & SS_RESET)
			gcr |= HD64465_PCCGCR_PCCR;
		else
			gcr &= ~HD64465_PCCGCR_PCCR;
	}
	if (changed & SS_OUTPUT_ENA) {
		if (state->flags & SS_OUTPUT_ENA)
			gcr |= HD64465_PCCGCR_PDRV;
		else
			gcr &= ~HD64465_PCCGCR_PDRV;
	}
	hs_out(sp, gcr, HS_GCR);

	sp->state = *state;
	local_irq_restore(flags);
	return 0;
}

static int hs_set_io_map(struct pcmcia_socket *s, struct pccard_io_map *io)
{
	/* Static I/O window on the HD64465 */
	io->start = 0xba000000;
	io->stop = 0xbc000000;
	return 0;
}

static int hs_set_mem_map(struct pcmcia_socket *s, struct pccard_mem_map *mem)
{
	struct hs_socket *sp = container_of(s, struct hs_socket, socket);
	unsigned long saddr;

	if (mem->map >= MAX_WIN)
		return -EINVAL;

	saddr = sp->mem_base + mem->card_start;
	if (!(mem->flags & MAP_ATTRIB))
		saddr += HD64465_PCC_WINDOW;
	mem->static_start = saddr;
	sp->mem_maps[mem->map] = *mem;
	return 0;
}

static struct pccard_operations hs_operations = {
	.init		= hs_init,
	.suspend	= hs_suspend,
	.get_status	= hs_get_status,
	.set_socket	= hs_set_socket,
	.set_io_map	= hs_set_io_map,
	.set_mem_map	= hs_set_mem_map,
};

/* Secondary demux: forward a card IREQ to the IRQ the card driver owns. */
static int hs_irq_demux(unsigned int irq, void *dev)
{
	struct hs_socket *sp = dev;
	u8 cscr = hs_in(sp, HS_CSCR);

	if (sp->state.io_irq && (cscr & HD64465_PCCCSCR_PIREQ)) {
		cscr &= ~HD64465_PCCCSCR_PIREQ;
		hs_out(sp, cscr, HS_CSCR);
		return sp->state.io_irq;
	}
	return irq;
}

static irqreturn_t hs_interrupt(int irq, void *dev_id)
{
	struct hs_socket *sp = dev_id;
	u8 cscr = hs_in(sp, HS_CSCR);
	unsigned int events = 0;

	if (cscr & HD64465_PCCCSCR_PIREQ) {
		/* IREQ is forwarded by hs_irq_demux(). */
		cscr &= ~HD64465_PCCCSCR_PIREQ;
		hs_out(sp, cscr, HS_CSCR);
		return IRQ_NONE;
	}

	if (cscr & HD64465_PCCCSCR_PCDC) {
		cscr &= ~HD64465_PCCCSCR_PCDC;
		events |= SS_DETECT;
		if (hs_in(sp, HS_ISR) & HD64465_PCCISR_PCD_MASK)
			cscr &= ~(HD64465_PCCCSCR_PRC | HD64465_PCCCSCR_PBW |
				  HD64465_PCCCSCR_PBD | HD64465_PCCCSCR_PSC);
	}
	if (cscr & HD64465_PCCCSCR_PRC) {
		cscr &= ~HD64465_PCCCSCR_PRC;
		events |= SS_READY;
	}
	if (cscr & HD64465_PCCCSCR_PBW) {
		cscr &= ~HD64465_PCCCSCR_PBW;
		events |= SS_BATWARN;
	}
	if (cscr & HD64465_PCCCSCR_PBD) {
		cscr &= ~HD64465_PCCCSCR_PBD;
		events |= SS_BATDEAD;
	}
	if (cscr & HD64465_PCCCSCR_PSC) {
		cscr &= ~HD64465_PCCCSCR_PSC;
		events |= SS_STSCHG;
	}
	hs_out(sp, cscr, HS_CSCR);

	if (events)
		pcmcia_parse_events(&sp->socket, events);
	return IRQ_HANDLED;
}

static int __init hd64465_pcmcia_init(void)
{
	int i, ret;

	for (i = 0; i < HS_MAX_SOCKETS; i++) {
		struct hs_socket *sp = &hs_sockets[i];
		u8 gcr;
		int j;

		memset(sp, 0, sizeof(*sp));
		sp->number = i;
		sp->irq = hd64465_get_irq(hs_hwirq[i]);
		sp->mem_base = hs_mem_base[i];

		for (j = 0; j < MAX_IO_WIN; j++)
			sp->io_maps[j].map = j;
		for (j = 0; j < MAX_WIN; j++)
			sp->mem_maps[j].map = j;

		sp->socket.features = SS_CAP_PCCARD | SS_CAP_STATIC_MAP;
		sp->socket.resource_ops = &pccard_static_ops;
		sp->socket.ops = &hs_operations;
		sp->socket.map_size = HD64465_PCC_WINDOW;
		sp->socket.pci_irq = sp->irq;
		sp->socket.io_offset = 0xf000;
		sp->socket.owner = THIS_MODULE;

		sp->mem_resource.name = DRV_NAME;
		sp->mem_resource.start = sp->mem_base;
		sp->mem_resource.end = sp->mem_base + 4 * HD64465_PCC_WINDOW - 1;
		sp->mem_resource.flags = IORESOURCE_MEM;
		ret = request_resource(&iomem_resource, &sp->mem_resource);
		if (ret < 0)
			pr_warn("%s: socket %d: could not reserve memory\n", DRV_NAME, i);

		hd64465_register_irq_demux(HD64465_IRQ_BASE + hs_hwirq[i],
					   hs_irq_demux, sp);

		ret = request_irq(sp->irq, hs_interrupt, IRQF_SHARED, DRV_NAME, sp);
		if (ret) {
			pr_err("%s: socket %d: IRQ %d failed (%d)\n",
			       DRV_NAME, i, sp->irq, ret);
			goto err_socket;
		}

		gcr = hs_in(sp, HS_GCR);
		gcr &= ~HD64465_PCCGCR_PCCT;
		gcr |= HD64465_PCCGCR_PDRV | HD64465_PCCGCR_PMMOD;
		gcr &= ~(HD64465_PCCGCR_PPA25 | HD64465_PCCGCR_PPA24);
		hs_out(sp, gcr, HS_GCR);
		gcr |= HD64465_PCCGCR_PCCR;
		hs_out(sp, gcr, HS_GCR);

		ret = pcmcia_register_socket(&sp->socket);
		if (ret) {
			pr_err("%s: socket %d registration failed (%d)\n",
			       DRV_NAME, i, ret);
			free_irq(sp->irq, sp);
			goto err_socket;
		}
		pr_info("HD64465 PCMCIA socket %d at 0x%08lx irq %d\n",
			i, sp->mem_base, sp->irq);
	}
	return 0;

err_socket:
	while (--i >= 0) {
		struct hs_socket *sp = &hs_sockets[i];

		pcmcia_unregister_socket(&sp->socket);
		free_irq(sp->irq, sp);
		hd64465_unregister_irq_demux(HD64465_IRQ_BASE + hs_hwirq[i]);
		release_resource(&sp->mem_resource);
	}
	return ret;
}

static void __exit hd64465_pcmcia_exit(void)
{
	int i;

	for (i = 0; i < HS_MAX_SOCKETS; i++) {
		struct hs_socket *sp = &hs_sockets[i];
		u8 cscier = hs_in(sp, HS_CSCIER);

		pcmcia_unregister_socket(&sp->socket);
		free_irq(sp->irq, sp);
		hd64465_unregister_irq_demux(HD64465_IRQ_BASE + hs_hwirq[i]);
		hs_out(sp, (cscier & HD64465_PCCCSCIER_PCRE) |
		       HD64465_PCCCSCIER_PIREQE_DISABLED, HS_CSCIER);
		hs_suspend(&sp->socket);
		release_resource(&sp->mem_resource);
	}
}

module_init(hd64465_pcmcia_init);
module_exit(hd64465_pcmcia_exit);

MODULE_AUTHOR("Greg Banks / Kristoffer Ericson (historical); port by CodeBuddy");
MODULE_DESCRIPTION("PCMCIA driver for the Hitachi HD64465 companion chip");
MODULE_LICENSE("GPL");
