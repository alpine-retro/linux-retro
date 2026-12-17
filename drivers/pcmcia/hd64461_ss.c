// SPDX-License-Identifier: GPL-2.0+
/*
 * PCMCIA socket driver for the Hitachi HD64461 companion chip (HP Jornada
 * 620/660/680/690).
 *
 * Based on the v2.6.24-hpc driver from Kristoffer's linux-hpc tree:
 *   Copyright (C) 2006-2008 Kristoffer Ericson <kristoffer.ericson@gmail.com>
 *   Copyright (C) 2002-2005 Andriy Skulysh <askulysh@image.kiev.ua>
 *   Copyright (C) 2000 YAEGASHI Takeshi
 *
 * The HD64461 has two PC-card sockets; socket 0 (PCMCIA) is handled here.
 * Socket 1 (CF) is left to the pata_platform IDE device registered by the
 * hp6xx board file.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/io.h>

#include <pcmcia/ss.h>

#include <asm/hd64461.h>
#include <mach/hp6xx.h>

#define DRV_NAME "hd64461-pcmcia"

struct hd64461_socket {
	u8 cscier;
	unsigned int irq;
	unsigned long mem_base;
	socket_state_t state;
	pccard_mem_map mem_maps[MAX_WIN];
	unsigned char ic_memory;
	struct pcmcia_socket socket;
};

static struct hd64461_socket hd64461_socket0;
static struct platform_device *hd64461_pcmcia_pdev;

/* Vcc: 0=off, 33=3.3V, 50=5V */
static int hd64461_set_voltage(int vcc)
{
	u8 gcr, scr;
	u16 stbcr;

	gcr = inb(HD64461_PCC0GCR);
	scr = inb(HD64461_PCC0SCR);

	switch (vcc) {
	case 0:
		gcr |= HD64461_PCCGCR_VCC0;
		scr |= HD64461_PCCSCR_VCC1;
		break;
	case 33:
		gcr |= HD64461_PCCGCR_VCC0;
		scr &= ~HD64461_PCCSCR_VCC1;
		break;
	case 50:
		gcr &= ~HD64461_PCCGCR_VCC0;
		scr &= ~HD64461_PCCSCR_VCC1;
		break;
	default:
		return 0;
	}

	outb(gcr, HD64461_PCC0GCR);
	outb(scr, HD64461_PCC0SCR);

	stbcr = inw(HD64461_STBCR);
	if (vcc > 0)
		stbcr &= ~HD64461_STBCR_SPC0ST;
	else
		stbcr |= HD64461_STBCR_SPC0ST;
	outw(stbcr, HD64461_STBCR);

	return 1;
}

static int hd64461_ss_init(struct pcmcia_socket *s)
{
	struct hd64461_socket *sp = container_of(s, struct hd64461_socket, socket);
	u16 gpadr;

	sp->state.Vcc = 0;
	sp->state.Vpp = 0;
	hd64461_set_voltage(0);

	gpadr = inw(HD64461_GPADR);
	gpadr &= ~HD64461_GPADR_PCMCIA0;
	outw(gpadr, HD64461_GPADR);
	return 0;
}

static int hd64461_ss_suspend(struct pcmcia_socket *s)
{
	u16 gpadr;
	u8 gcr;

	gcr = inb(HD64461_PCC0GCR);
	gcr &= ~HD64461_PCCGCR_DRVE;
	outb(gcr, HD64461_PCC0GCR);
	hd64461_set_voltage(0);

	gpadr = inw(HD64461_GPADR);
	gpadr |= HD64461_GPADR_PCMCIA0;
	outw(gpadr, HD64461_GPADR);
	return 0;
}

static int hd64461_get_status(struct pcmcia_socket *s, u_int *value)
{
	struct hd64461_socket *sp = container_of(s, struct hd64461_socket, socket);
	u8 isr = inb(HD64461_PCC0ISR);
	u32 status = 0;

	if (!(isr & HD64461_PCCISR_PCD_MASK)) {
		status |= SS_DETECT;

		if (sp->ic_memory) {
			switch (isr & HD64461_PCCISR_BVD_MASK) {
			case HD64461_PCCISR_BVD_BATGOOD:
				break;
			case HD64461_PCCISR_BVD_BATWARN:
				status |= SS_BATWARN;
				break;
			default:
				status |= SS_BATDEAD;
				break;
			}
			if (isr & HD64461_PCCISR_READY)
				status |= SS_READY;
			if (isr & HD64461_PCCISR_MWP)
				status |= SS_WRPROT;
		} else {
			status |= SS_STSCHG;
		}

		switch (~isr & (HD64461_PCCISR_VS2 | HD64461_PCCISR_VS1)) {
		case HD64461_PCCISR_VS1:
		case 0:
		case HD64461_PCCISR_VS2:
			status |= SS_3VCARD;
			break;
		default:
			break;
		}

		if (sp->state.Vcc != 0 || sp->state.Vpp != 0)
			status |= SS_POWERON;
	}

	*value = status;
	return 0;
}

static int hd64461_set_socket(struct pcmcia_socket *s, socket_state_t *state)
{
	struct hd64461_socket *sp = container_of(s, struct hd64461_socket, socket);
	unsigned long flags;
	u32 changed;
	u8 gcr, cscier;

	local_irq_save(flags);

	if (state->Vpp != sp->state.Vpp || state->Vcc != sp->state.Vcc) {
		if (!hd64461_set_voltage(state->Vcc)) {
			local_irq_restore(flags);
			return -EINVAL;
		}
	}

	changed = sp->state.csc_mask ^ state->csc_mask;
	cscier = inb(HD64461_PCC0CSCIER);

	if (changed & SS_DETECT) {
		if (state->csc_mask & SS_DETECT)
			cscier |= HD64461_PCCCSCIER_CDE;
		else
			cscier &= ~HD64461_PCCCSCIER_CDE;
	}
	if (changed & SS_READY) {
		if (state->csc_mask & SS_READY)
			cscier |= HD64461_PCCCSCIER_RE;
		else
			cscier &= ~HD64461_PCCCSCIER_RE;
	}
	if (changed & SS_BATDEAD) {
		if (state->csc_mask & SS_BATDEAD)
			cscier |= HD64461_PCCCSCIER_BDE;
		else
			cscier &= ~HD64461_PCCCSCIER_BDE;
	}
	if (changed & SS_BATWARN) {
		if (state->csc_mask & SS_BATWARN)
			cscier |= HD64461_PCCCSCIER_BWE;
		else
			cscier &= ~HD64461_PCCCSCIER_BWE;
	}
	if (changed & SS_STSCHG) {
		if (state->csc_mask & SS_STSCHG)
			cscier |= HD64461_PCCCSCIER_SCE;
		else
			cscier &= ~HD64461_PCCCSCIER_SCE;
	}
	outb(cscier, HD64461_PCC0CSCIER);

	changed = sp->state.flags ^ state->flags;
	gcr = inb(HD64461_PCC0GCR);

	if (changed & SS_IOCARD) {
		if (state->flags & SS_IOCARD) {
			gcr |= HD64461_PCCGCR_PCCT;
			sp->ic_memory = 0;
		} else {
			gcr &= ~HD64461_PCCGCR_PCCT;
			sp->ic_memory = 1;
		}
	}
	if (changed & SS_RESET) {
		if (state->flags & SS_RESET)
			gcr |= HD64461_PCCGCR_PCCR;
		else
			gcr &= ~HD64461_PCCGCR_PCCR;
	}
	if (changed & SS_OUTPUT_ENA) {
		if (state->flags & SS_OUTPUT_ENA)
			gcr |= HD64461_PCCGCR_DRVE;
		else
			gcr &= ~HD64461_PCCGCR_DRVE;
	}
	outb(gcr, HD64461_PCC0GCR);

	sp->state = *state;
	local_irq_restore(flags);
	return 0;
}

static int hd64461_set_io_map(struct pcmcia_socket *s, struct pccard_io_map *io)
{
	/* Fixed static I/O window on the HD64461. */
	io->start = 0xba000000;
	io->stop = 0xbc000000;
	return 0;
}

static int hd64461_set_mem_map(struct pcmcia_socket *s, struct pccard_mem_map *mem)
{
	struct hd64461_socket *sp = container_of(s, struct hd64461_socket, socket);
	unsigned long saddr;

	if (mem->map >= MAX_WIN)
		return -EINVAL;

	saddr = sp->mem_base + mem->card_start;
	if (!(mem->flags & MAP_ATTRIB))
		saddr += HD64461_PCC_WINDOW;
	mem->static_start = saddr;
	sp->mem_maps[mem->map] = *mem;
	return 0;
}

static struct pccard_operations hd64461_ops = {
	.init		= hd64461_ss_init,
	.suspend	= hd64461_ss_suspend,
	.get_status	= hd64461_get_status,
	.set_socket	= hd64461_set_socket,
	.set_io_map	= hd64461_set_io_map,
	.set_mem_map	= hd64461_set_mem_map,
};

static irqreturn_t hd64461_interrupt(int irq, void *dev_id)
{
	struct hd64461_socket *sp = dev_id;
	unsigned int events = 0;
	unsigned char cscr = inb(HD64461_PCC0CSCR);

	if (cscr & HD64461_PCCCSCR_IREQ) {
		cscr &= ~HD64461_PCCCSCR_IREQ;
		outb(cscr, HD64461_PCC0CSCR);
		return IRQ_NONE;
	}

	if (cscr & HD64461_PCCCSCR_CDC) {
		cscr &= ~HD64461_PCCCSCR_CDC;
		events |= SS_DETECT;
		if (inb(HD64461_PCC0ISR) & ~HD64461_PCCISR_PCD_MASK)
			cscr &= ~(HD64461_PCCCSCR_RC | HD64461_PCCCSCR_BW |
				  HD64461_PCCCSCR_BD | HD64461_PCCCSCR_SC);
	}

	if (sp->ic_memory) {
		if (cscr & HD64461_PCCCSCR_RC) {
			cscr &= ~HD64461_PCCCSCR_RC;
			events |= SS_READY;
		}
		if (cscr & HD64461_PCCCSCR_BW) {
			cscr &= ~HD64461_PCCCSCR_BW;
			events |= SS_BATWARN;
		}
		if (cscr & HD64461_PCCCSCR_BD) {
			cscr &= ~HD64461_PCCCSCR_BD;
			events |= SS_BATDEAD;
		}
	} else if (cscr & HD64461_PCCCSCR_SC) {
		cscr &= ~HD64461_PCCCSCR_SC;
		events |= SS_STSCHG;
	}

	outb(cscr, HD64461_PCC0CSCR);
	if (events)
		pcmcia_parse_events(&sp->socket, events);
	return IRQ_HANDLED;
}

static int __init hd64461_pcmcia_init(void)
{
	struct hd64461_socket *sp = &hd64461_socket0;
	u8 gcr;
	int i, ret;

	hd64461_pcmcia_pdev = platform_device_register_simple(DRV_NAME, -1,
							       NULL, 0);
	if (IS_ERR(hd64461_pcmcia_pdev))
		return PTR_ERR(hd64461_pcmcia_pdev);

	sp->ic_memory = 1;
	sp->irq = HD64461_IRQ_PCC0;
	sp->mem_base = HD64461_PCC0_BASE;
	sp->socket.features = SS_CAP_PCCARD | SS_CAP_STATIC_MAP | SS_CAP_PAGE_REGS;
	sp->socket.resource_ops = &pccard_static_ops;
	sp->socket.ops = &hd64461_ops;
	sp->socket.map_size = HD64461_PCC_WINDOW;
	sp->socket.pci_irq = sp->irq;
	sp->socket.io_offset = 0xf000;
	sp->socket.owner = THIS_MODULE;
	sp->socket.dev.parent = &hd64461_pcmcia_pdev->dev;

	for (i = 0; i < MAX_WIN; i++)
		sp->mem_maps[i].map = i;

	ret = request_irq(sp->irq, hd64461_interrupt, IRQF_SHARED,
			  DRV_NAME, sp);
	if (ret) {
		pr_err("%s: failed to request IRQ %d (%d)\n", DRV_NAME,
		       sp->irq, ret);
		goto err_pdev;
	}

	gcr = inb(HD64461_PCC0GCR);
	gcr |= HD64461_PCCGCR_PMMOD;
	gcr &= ~(HD64461_PCCGCR_PA25 | HD64461_PCCGCR_PA24);
	outb(gcr, HD64461_PCC0GCR);

	ret = pcmcia_register_socket(&sp->socket);
	if (ret) {
		pr_err("%s: failed to register socket (%d)\n", DRV_NAME, ret);
		goto err_irq;
	}

	pr_info("HD64461 PCMCIA socket registered (irq %d)\n", sp->irq);
	return 0;

err_irq:
	free_irq(sp->irq, sp);
err_pdev:
	platform_device_unregister(hd64461_pcmcia_pdev);
	return ret;
}

static void __exit hd64461_pcmcia_exit(void)
{
	struct hd64461_socket *sp = &hd64461_socket0;

	pcmcia_unregister_socket(&sp->socket);
	free_irq(sp->irq, sp);
	hd64461_ss_suspend(&sp->socket);
	platform_device_unregister(hd64461_pcmcia_pdev);
}

module_init(hd64461_pcmcia_init);
module_exit(hd64461_pcmcia_exit);

MODULE_AUTHOR("Kristoffer Ericson (2.6 original); port by CodeBuddy");
MODULE_DESCRIPTION("PCMCIA driver for the Hitachi HD64461 companion chip");
MODULE_LICENSE("GPL");
