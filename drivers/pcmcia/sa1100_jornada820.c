// SPDX-License-Identifier: GPL-2.0+
/*
 * PCMCIA/CF sockets for the HP Jornada 820, driven by the SA-1101 companion
 * chip.  Ported from the corresponding 2.4 driver.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/init.h>
#include <linux/delay.h>
#include <linux/irqdomain.h>

#include <mach/hardware.h>
#include <asm/mach-types.h>
#include <mach/sa1101.h>

#include "sa1100_generic.h"

static int jornada820_pcmcia_hw_init(struct soc_pcmcia_socket *skt)
{
	struct sa1101_data *sd = sa1101_get();
	unsigned int cd, bvd1, ready;

	if (!sd)
		return -ENODEV;

	if (skt->nr == 0) {
		cd = IRQ_SA1101_S0_CDVALID;
		bvd1 = IRQ_SA1101_S0_BVD1_STSCHG;
		ready = IRQ_SA1101_S0_READY_NIREQ;
	} else {
		cd = IRQ_SA1101_S1_CDVALID;
		bvd1 = IRQ_SA1101_S1_BVD1_STSCHG;
		ready = IRQ_SA1101_S1_READY_NIREQ;
	}

	skt->stat[SOC_STAT_CD].irq = irq_create_mapping(sd->domain, cd);
	skt->stat[SOC_STAT_CD].name = skt->nr ? "j820 CF detect" : "j820 PCMCIA detect";
	skt->stat[SOC_STAT_BVD1].irq = irq_create_mapping(sd->domain, bvd1);
	skt->stat[SOC_STAT_BVD1].name = "j820 BVD1";
	skt->stat[SOC_STAT_RDY].irq = irq_create_mapping(sd->domain, ready);
	skt->stat[SOC_STAT_RDY].name = "j820 ready";

	return 0;
}

static void jornada820_pcmcia_socket_state(struct soc_pcmcia_socket *skt,
					   struct pcmcia_state *state)
{
	u32 pcsr = sa1101_pcmcia_status(sa1101_get());
	int s = skt->nr;

	state->detect = !!(pcsr & (s ? PCSR_S1_detected : PCSR_S0_detected));
	state->ready  = !!(pcsr & (s ? PCSR_S1_ready : PCSR_S0_ready));
	state->bvd1   = !!(pcsr & (s ? PCSR_S1_BVD1 : PCSR_S0_BVD1));
	state->bvd2   = !!(pcsr & (s ? PCSR_S1_BVD2 : PCSR_S0_BVD2));
	state->wrprot = !!(pcsr & (s ? PCSR_S1_WP : PCSR_S0_WP));
	state->vs_3v  = 0;
	state->vs_Xv  = 0;
}

static int jornada820_pcmcia_configure_socket(struct soc_pcmcia_socket *skt,
					      const socket_state_t *state)
{
	struct sa1101_data *sd = sa1101_get();
	u32 clear = 0, set = 0;
	int s = skt->nr;

	switch (state->Vcc) {
	case 0:
		break;
	case 33:
		set |= s ? PCCR_S1_VCC0 : PCCR_S0_VCC0;
		break;
	case 50:
		if (s == 1)
			return -EINVAL;	/* CF socket is 3.3 V only */
		set |= PCCR_S0_VCC1;
		break;
	default:
		return -EINVAL;
	}
	clear |= s ? (PCCR_S1_VCC0 | PCCR_S1_VCC1)
		   : (PCCR_S0_VCC0 | PCCR_S0_VCC1);

	if (state->Vpp == 50 && s == 0)
		set |= PCCR_S0_VPP0;
	else
		clear |= s ? (PCCR_S1_VPP0 | PCCR_S1_VPP1)
			   : (PCCR_S0_VPP0 | PCCR_S0_VPP1);

	if (state->flags & SS_RESET)
		set |= s ? PCCR_S1_reset : PCCR_S0_reset;
	else
		clear |= s ? PCCR_S1_reset : PCCR_S0_reset;

	sa1101_pcmcia_configure(sd, clear, set);
	return 0;
}

static struct pcmcia_low_level jornada820_pcmcia_ops = {
	.owner			= THIS_MODULE,
	.hw_init		= jornada820_pcmcia_hw_init,
	.socket_state		= jornada820_pcmcia_socket_state,
	.configure_socket	= jornada820_pcmcia_configure_socket,
};

int __init pcmcia_jornada820_init(struct device *dev)
{
	if (!machine_is_jornada820())
		return -ENODEV;
	return sa11xx_drv_pcmcia_probe(dev, &jornada820_pcmcia_ops, 0, 2);
}
