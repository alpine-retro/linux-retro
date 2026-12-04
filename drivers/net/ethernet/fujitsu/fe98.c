// SPDX-License-Identifier: GPL-2.0
/*
 * PC-98 C-Bus Ethernet driver for boards based on the Fujitsu
 * MB86960A/MB86965A controller.
 *
 * The controller exposes 32 register slots whose meaning depends on the
 * selected bank: DLCR0-7, DLCR8-15/MAR8-15/BMPR8-15, the BMPR16-19
 * configuration registers and a small ID ROM area.  Every C-Bus board
 * decodes those slots at its own set of ports, so each board type
 * carries a 32-entry offset table that is used both to claim the window
 * and to access the registers.
 *
 * There is no emulator for this card family.  The option is therefore
 * disabled by default and the driver only probes an explicitly
 * configured window, e.g. fe98.io=0x3d0 fe98.irq=6.
 *
 * This implementation was written for this tree from the register
 * description and the behavior of the boards; it is not a port of any
 * other driver.
 */
#include <linux/crc32.h>
#include <linux/delay.h>
#include <linux/etherdevice.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/rcupdate.h>
#include <linux/spinlock.h>

#include <asm/pc98_cbus.h>

#define FE98_MAX_CARDS		2
#define FE98_NR_REGS		32

#define FE98_MIN_FRAME		60u	/* without FCS */
#define FE98_MAX_FRAME		1514u	/* without FCS */
#define FE98_TXB_SIZE		4096u
#define FE98_TXB_NEED		(2u + FE98_MAX_FRAME)
#define FE98_QUEUEING_MAX	127

/* Register slots. */
#define FE98_DLCR0		0
#define FE98_DLCR1		1
#define FE98_DLCR2		2
#define FE98_DLCR3		3
#define FE98_DLCR4		4
#define FE98_DLCR5		5
#define FE98_DLCR6		6
#define FE98_DLCR7		7
#define FE98_DLCR8		8
#define FE98_MAR8		8
#define FE98_BMPR8		8
#define FE98_BMPR10		10
#define FE98_BMPR11		11
#define FE98_BMPR12		12
#define FE98_BMPR13		13
#define FE98_BMPR14		14
#define FE98_BMPR15		15
#define FE98_BMPR16		16
#define FE98_BMPR17		17
#define FE98_BMPR19		19

/* DLCR0 (transmit status); DLCR2 holds the same bits as interrupt mask. */
#define FE98_D0_COLL16		0x02
#define FE98_D0_COLLID		0x04
#define FE98_D0_TXDONE		0x80

/* DLCR1 (receive status); DLCR3 holds the same bits as interrupt mask. */
#define FE98_D1_OVRFLO		0x01
#define FE98_D1_CRCERR		0x02
#define FE98_D1_ALGERR		0x04
#define FE98_D1_SRTPKT		0x08
#define FE98_D1_PKTRDY		0x80

/* DLCR4 (transmitter operation). */
#define FE98_D4_DSC		0x01
#define FE98_D4_LBC_DISABLE	0x02
#define FE98_D4_CNTRL		0x04
#define FE98_D4_COL		0xF0
#define FE98_D4_COL_SHIFT	4

/* DLCR5 (receiver operation). */
#define FE98_D5_AFM0		0x01
#define FE98_D5_AFM1		0x02
#define FE98_D5_BUFEMP		0x40

/* DLCR6 (hardware configuration). */
#define FE98_D6_BUFSIZ_32KB	0x02
#define FE98_D6_BUFSIZ_64KB	0x03
#define FE98_D6_TXBSIZ_2X4KB	0x08
#define FE98_D6_BBW_WORD	0x00
#define FE98_D6_BBW_BYTE	0x10
#define FE98_D6_SBW_WORD	0x00
#define FE98_D6_SRAM_100NS	0x40
#define FE98_D6_DLC_DISABLE	0x80
#define FE98_D6_DLC_ENABLE	0x00

/* DLCR7 (register bank and chip control). */
#define FE98_D7_BYTSWP_LH	0x00
#define FE98_D7_RBS_DLCR		0x00
#define FE98_D7_RBS_MAR		0x04
#define FE98_D7_RBS_BMPR	0x08
#define FE98_D7_RDYPNS		0x10
#define FE98_D7_POWER_UP	0x20
#define FE98_D7_IDENT_NICE	0x80

/* BMPR10 (transmitter start). */
#define FE98_B10_START		0x80
#define FE98_B10_COUNT		0x7F

/* BMPR11 (transmit control). */
#define FE98_B11_CTRL_SKIP	0x01
#define FE98_B11_MODE1		0x02

/* BMPR14 (receive control). */
#define FE98_B14_SKIP		0x04

/* BMPR16/17 (EEPROM interface). */
#define FE98_B16_SELECT		0x20
#define FE98_B16_CLOCK		0x40
#define FE98_B17_DATA		0x80

/* BMPR19 (86965 JLI configuration). */
#define FE98_B19_IRQ		0xC0
#define FE98_B19_IRQ_SHIFT	6
#define FE98_B19_ADDR		0x07

#define FE98_TMASK	(FE98_D0_COLL16 | FE98_D0_TXDONE)
#define FE98_RMASK	(FE98_D1_OVRFLO | FE98_D1_CRCERR | FE98_D1_ALGERR | \
			 FE98_D1_SRTPKT | FE98_D1_PKTRDY)

/* SSi 78Q8377A EEPROM interface, reached through BMPR12. */
#define FE98_SSI_EEP		0x10
#define FE98_SSI_CLK		0x04
#define FE98_SSI_DAT		0x01
#define FE98_SSI_CSL		0x02
#define FE98_SSI_DIN		0x01

enum fe98_type {
	FE98_RE1000,
	FE98_RE1000P,
	FE98_CNET9NC,
	FE98_CNET9NE,
	FE98_CNET98P2,
	FE98_UBN,
	FE98_GENERIC,
};

struct fe98_priv {
	struct pc98_cbus_io cbus;
	enum fe98_type type;
	const char *board;
	u8 proto_dlcr4;
	u8 proto_dlcr5;
	u8 proto_dlcr6;
	u8 proto_dlcr7;
	u8 bmpr13;
	u8 irq_reg;
	u16 txb_free;
	u16 txb_count;
	u16 txb_sched;
	u8 tx_excolls;
	u8 filter[8];
	bool filter_change;
	bool running;
	/* protects the TX ring accounting and the deferred filter update */
	spinlock_t lock;
};

static unsigned int fe98_io[FE98_MAX_CARDS];
static int fe98_irq[FE98_MAX_CARDS];
static int fe98_io_num;

module_param_hw_array(fe98_io, uint, ioport, &fe98_io_num, 0444);
module_param_array(fe98_irq, int, NULL, 0444);
MODULE_PARM_DESC(fe98_io, "I/O window base of each PC-98 C-Bus fe card");
MODULE_PARM_DESC(fe98_irq, "Interrupt line of each PC-98 C-Bus fe card");

static u8 fe98_inb(struct fe98_priv *p, unsigned int reg)
{
	return pc98_cbus_inb(&p->cbus, reg);
}

static u16 fe98_inw(struct fe98_priv *p, unsigned int reg)
{
	return pc98_cbus_inw(&p->cbus, reg);
}

static void fe98_outb(struct fe98_priv *p, unsigned int reg, u8 value)
{
	pc98_cbus_outb(&p->cbus, reg, value);
}

static void fe98_outw(struct fe98_priv *p, unsigned int reg, u16 value)
{
	pc98_cbus_outw(&p->cbus, reg, value);
}

static void fe98_outblk(struct fe98_priv *p, unsigned int reg,
			const u8 *data, unsigned int len)
{
	unsigned int i;

	for (i = 0; i < len; i++)
		fe98_outb(p, reg + i, data[i]);
}

static void fe98_set_layout(struct fe98_priv *p, unsigned int base,
			    const unsigned int *offsets)
{
	p->cbus.base = base;
	p->cbus.offsets = offsets;
	p->cbus.nr_ports = FE98_NR_REGS;
}

static int fe98_claim(struct fe98_priv *p)
{
	return pc98_cbus_request_regions(&p->cbus, "fe98");
}

/*
 * The chip is only probed through read-only signature bits that are
 * tied low on an MB8696x and unconnected (usually high) elsewhere.
 */
static bool fe98_signature(struct fe98_priv *p, u8 dlcr2_mask)
{
	return (fe98_inb(p, FE98_DLCR2) & dlcr2_mask) == 0 &&
	       (fe98_inb(p, FE98_DLCR4) & 0x08) == 0;
}

static bool fe98_valid_mac(const u8 *a, u32 vendor)
{
	if (!a[0] && !a[1] && !a[2])
		return false;

	if (vendor) {
		if (a[0] != (u8)(vendor >> 16) || a[1] != (u8)(vendor >> 8) ||
		    a[2] != (u8)vendor)
			return false;
	} else if (a[0] & 0x03) {
		return false;
	}

	if ((!a[3] && !a[4] && !a[5]) ||
	    (a[3] == 0xff && a[4] == 0xff && a[5] == 0xff))
		return false;

	return true;
}

static void fe98_read_idrom(struct fe98_priv *p, u8 *mac)
{
	unsigned int i;

	for (i = 0; i < ETH_ALEN; i++)
		mac[i] = fe98_inb(p, 0x18 + i);
}

static bool fe98_idrom_checksum_ok(struct fe98_priv *p, const u8 *mac)
{
	u8 sum = fe98_inb(p, 0x1e);
	unsigned int i;

	for (i = 0; i < ETH_ALEN; i++)
		sum ^= mac[i];

	return sum == 0;
}

static const unsigned int fe98_io_generic[FE98_NR_REGS] = {
	0x000, 0x001, 0x002, 0x003, 0x004, 0x005, 0x006, 0x007,
	0x008, 0x009, 0x00a, 0x00b, 0x00c, 0x00d, 0x00e, 0x00f,
	0x010, 0x011, 0x012, 0x013, 0x014, 0x015, 0x016, 0x017,
	0x018, 0x019, 0x01a, 0x01b, 0x01c, 0x01d, 0x01e, 0x01f,
};

static const unsigned int fe98_io_re1000[FE98_NR_REGS] = {
	0x0000, 0x0001, 0x0200, 0x0201, 0x0400, 0x0401, 0x0600, 0x0601,
	0x0800, 0x0801, 0x0a00, 0x0a01, 0x0c00, 0x0c01, 0x0e00, 0x0e01,
	0x1000, 0x1200, 0x1400, 0x1600, 0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x1001, 0x1201, 0x1401, 0x1601, 0x1801, 0x1a01, 0x1c01, 0x1e01,
};

static const unsigned int fe98_io_cnet9ne[FE98_NR_REGS] = {
	0x000, 0x001, 0x002, 0x003, 0x004, 0x005, 0x006, 0x007,
	0x008, 0x009, 0x00a, 0x00b, 0x00c, 0x00d, 0x00e, 0x00f,
	0x400, 0x402, 0x404, 0x406, 0x408, 0x40a, 0x40c, 0x40e,
	0x401, 0x403, 0x405, 0x407, 0x409, 0x40b, 0x40d, 0x40f,
};

static const unsigned int fe98_io_ubn[FE98_NR_REGS] = {
	0x000, 0x001, 0x002, 0x003, 0x004, 0x005, 0x006, 0x007,
	0x008, 0x009, 0x00a, 0x00b, 0x00c, 0x00d, 0x00e, 0x00f,
	0x200, 0x201, 0x202, 0x203, 0x204, 0x205, 0x206, 0x207,
	0x208, 0x209, 0x20a, 0x20b, 0x20c, 0x20d, 0x20e, 0x20f,
};

/*
 * MB86965 JLI EEPROM: 93C46-style microwire, addressed in 16-bit
 * words, driven through BMPR16 (timing) and BMPR17 (data bit).
 */
static void fe98_jli_strobe(struct fe98_priv *p)
{
	/*
	 * The repeated edges are deliberate: the port writes themselves
	 * provide the >= 1us separation slow EEPROMs need on this bus.
	 */
	fe98_outb(p, FE98_BMPR16, FE98_B16_SELECT);
	fe98_outb(p, FE98_BMPR16, FE98_B16_SELECT | FE98_B16_CLOCK);
	fe98_outb(p, FE98_BMPR16, FE98_B16_SELECT | FE98_B16_CLOCK);
	fe98_outb(p, FE98_BMPR16, FE98_B16_SELECT);
}

static u8 fe98_jli_eeprom_byte(struct fe98_priv *p)
{
	u8 val = 0;
	unsigned int bit;

	for (bit = 0x80; bit; bit >>= 1) {
		fe98_jli_strobe(p);
		if (fe98_inb(p, FE98_BMPR17) & FE98_B17_DATA)
			val |= bit;
	}

	return val;
}

static void fe98_jli_eeprom_read(struct fe98_priv *p, u8 *buf, unsigned int len)
{
	u8 save16 = fe98_inb(p, FE98_BMPR16);
	u8 save17 = fe98_inb(p, FE98_BMPR17);
	unsigned int n, bit;

	for (n = 0; n < len / 2; n++) {
		u8 cmd = 0x80 | n;

		fe98_outb(p, FE98_BMPR16, 0x00);
		fe98_outb(p, FE98_BMPR17, 0x00);
		fe98_outb(p, FE98_BMPR16, FE98_B16_SELECT);
		fe98_outb(p, FE98_BMPR17, FE98_B17_DATA);
		fe98_jli_strobe(p);

		for (bit = 0x80; bit; bit >>= 1) {
			fe98_outb(p, FE98_BMPR17,
				  (cmd & bit) ? FE98_B17_DATA : 0x00);
			fe98_jli_strobe(p);
		}
		fe98_outb(p, FE98_BMPR17, 0x00);

		*buf++ = fe98_jli_eeprom_byte(p);
		*buf++ = fe98_jli_eeprom_byte(p);
	}

	fe98_outb(p, FE98_BMPR17, save17);
	fe98_outb(p, FE98_BMPR16, save16);
}

/*
 * C-NET(98)P2 style 78Q8377A EEPROM: 93C56-style microwire with 8-bit
 * addressing, reached through BMPR12 while the DLC is held disabled.
 */
static void fe98_ssi_bit(struct fe98_priv *p, bool one)
{
	u8 val = FE98_SSI_EEP | FE98_SSI_CSL;

	if (one)
		val |= FE98_SSI_DAT;
	fe98_outb(p, FE98_BMPR12, val);
	fe98_outb(p, FE98_BMPR12, val | FE98_SSI_CLK);
}

static u8 fe98_ssi_read_byte(struct fe98_priv *p)
{
	u8 val = 0;
	unsigned int bit;

	for (bit = 0x80; bit; bit >>= 1) {
		fe98_outb(p, FE98_BMPR12, FE98_SSI_EEP | FE98_SSI_CSL);
		fe98_outb(p, FE98_BMPR12,
			  FE98_SSI_EEP | FE98_SSI_CSL | FE98_SSI_CLK);
		if (fe98_inb(p, FE98_BMPR12) & FE98_SSI_DIN)
			val |= bit;
	}

	return val;
}

static void fe98_ssi_eeprom_read(struct fe98_priv *p, u8 *buf, unsigned int len)
{
	u8 save6 = fe98_inb(p, FE98_DLCR6);
	u8 save7 = fe98_inb(p, FE98_DLCR7);
	u8 save12;
	unsigned int n, bit;

	fe98_outb(p, FE98_DLCR6,
		  FE98_D6_BBW_WORD | FE98_D6_SBW_WORD | FE98_D6_DLC_DISABLE);
	fe98_outb(p, FE98_DLCR7,
		  FE98_D7_BYTSWP_LH | FE98_D7_RBS_BMPR |
		  FE98_D7_RDYPNS | FE98_D7_POWER_UP);

	save12 = fe98_inb(p, FE98_BMPR12);

	for (n = 0; n < len / 2; n++) {
		fe98_outb(p, FE98_BMPR12, FE98_SSI_EEP);
		fe98_outb(p, FE98_BMPR12, FE98_SSI_EEP | FE98_SSI_CSL);

		/* Dummy bit, start bit, then the READ opcode (10). */
		fe98_ssi_bit(p, false);
		fe98_ssi_bit(p, true);
		fe98_ssi_bit(p, true);
		fe98_ssi_bit(p, false);

		for (bit = 0x80; bit; bit >>= 1)
			fe98_ssi_bit(p, n & bit);

		*buf++ = fe98_ssi_read_byte(p);
		*buf++ = fe98_ssi_read_byte(p);

		fe98_outb(p, FE98_BMPR12, FE98_SSI_EEP);
	}

	fe98_outb(p, FE98_BMPR12, 0x00);
	fe98_outb(p, FE98_BMPR12, save12);
	fe98_outb(p, FE98_DLCR7, save7);
	fe98_outb(p, FE98_DLCR6, save6);
}

static void fe98_defaults(struct fe98_priv *p)
{
	p->proto_dlcr4 = FE98_D4_LBC_DISABLE | FE98_D4_CNTRL;
	p->proto_dlcr5 = 0;
	p->proto_dlcr6 = FE98_D6_BUFSIZ_32KB | FE98_D6_TXBSIZ_2X4KB |
			 FE98_D6_BBW_BYTE | FE98_D6_SBW_WORD |
			 FE98_D6_SRAM_100NS;
	p->proto_dlcr7 = FE98_D7_BYTSWP_LH;
	p->bmpr13 = 0;
	p->irq_reg = 0;
}

static u8 fe98_irq_code(int irq, u8 c3, u8 c5, u8 c6, u8 c12)
{
	switch (irq) {
	case 3:
		return c3;
	case 5:
		return c5;
	case 6:
		return c6;
	case 12:
		return c12;
	default:
		return 0;
	}
}

static void fe98_nomatch(struct fe98_priv *p)
{
	pc98_cbus_release_regions(&p->cbus);
}

static int fe98_probe_re1000(struct net_device *dev, unsigned int base,
			     int irq)
{
	struct fe98_priv *p = netdev_priv(dev);
	u8 mac[ETH_ALEN], code;

	if ((base & ~0x10eu) != 0xd0)
		return -ENODEV;

	fe98_set_layout(p, base, fe98_io_re1000);
	if (fe98_claim(p))
		return -EBUSY;

	if (!fe98_signature(p, 0x58))
		goto nomatch;

	fe98_read_idrom(p, mac);
	if (!fe98_valid_mac(mac, 0x0000f4) || !fe98_idrom_checksum_ok(p, mac))
		goto nomatch;

	code = fe98_irq_code(irq, 0x10, 0x20, 0x40, 0x80);
	if (!code) {
		netdev_err(dev, "RE1000 at 0x%x: unsupported IRQ %d (use 3, 5, 6 or 12)\n",
			   base, irq);
		fe98_nomatch(p);
		return -EINVAL;
	}

	p->type = FE98_RE1000;
	p->board = "RE1000";
	p->irq_reg = (fe98_inb(p, FE98_BMPR16) & 0x0f) | code;
	eth_hw_addr_set(dev, mac);

	return 0;

nomatch:
	fe98_nomatch(p);
	return -ENODEV;
}

static int fe98_probe_cnet9ne(struct net_device *dev, unsigned int base,
			      int irq)
{
	struct fe98_priv *p = netdev_priv(dev);
	u8 mac[ETH_ALEN];

	if (base != 0x73d0)
		return -ENODEV;

	fe98_set_layout(p, base, fe98_io_cnet9ne);
	if (fe98_claim(p))
		return -EBUSY;

	if (!fe98_signature(p, 0x58))
		goto nomatch;

	fe98_read_idrom(p, mac);
	if (!fe98_valid_mac(mac, 0x00804c))
		goto nomatch;

	if (mac[3] == 0x06) {
		p->type = FE98_CNET9NC;
		p->board = "C-NET(9N)C";
		p->proto_dlcr7 = FE98_D7_BYTSWP_LH | FE98_D7_IDENT_NICE;
	} else {
		if (irq != 5) {
			netdev_err(dev, "C-NET(9N)E at 0x%x works on IRQ 5 only, not %d\n",
				   base, irq);
			fe98_nomatch(p);
			return -EINVAL;
		}
		p->type = FE98_CNET9NE;
		p->board = "C-NET(9N)E";
	}

	p->proto_dlcr6 = FE98_D6_BUFSIZ_64KB | FE98_D6_TXBSIZ_2X4KB |
			 FE98_D6_BBW_WORD | FE98_D6_SBW_WORD |
			 FE98_D6_SRAM_100NS;
	eth_hw_addr_set(dev, mac);

	return 0;

nomatch:
	fe98_nomatch(p);
	return -ENODEV;
}

static int fe98_probe_ssi(struct net_device *dev, unsigned int base, int irq)
{
	static const int irqmap[16] = {
		-1, -1, -1,  3, -1,  5,  6, -1,
		-1,  9, 10, -1, 12, 13, -1, -1,
	};
	struct fe98_priv *p = netdev_priv(dev);
	u8 eeprom[512], mac[ETH_ALEN];
	int mapped;

	if ((base & 0xfffu) != 0x3d0)
		return -ENODEV;

	fe98_set_layout(p, base, fe98_io_generic);
	if (fe98_claim(p))
		return -EBUSY;

	if (!fe98_signature(p, 0x08))
		goto nomatch;

	fe98_ssi_eeprom_read(p, eeprom, sizeof(eeprom));

	memcpy(mac, eeprom + 16, ETH_ALEN);
	if (!fe98_valid_mac(mac, 0x00804c))
		goto nomatch;

	mapped = irqmap[eeprom[9] & 0x0f];
	if (mapped > 0 && mapped != irq)
		netdev_warn(dev, "EEPROM selects IRQ %d, using %d\n",
			    mapped, irq);

	p->type = FE98_CNET98P2;
	p->board = "C-NET(98)P2";
	p->proto_dlcr4 |= eeprom[25] & FE98_D4_DSC;
	eth_hw_addr_set(dev, mac);

	return 0;

nomatch:
	fe98_nomatch(p);
	return -ENODEV;
}

static int fe98_probe_jli(struct net_device *dev, unsigned int base, int irq)
{
	static const unsigned int baseaddr[8] = {
		0x1d6, 0x1d8, 0x1da, 0x1d4, 0x0d4, 0x0d2, 0x0d8, 0x0d0,
	};
	static const int irqmap[4] = { 3, 5, 6, 12 };
	struct fe98_priv *p = netdev_priv(dev);
	u8 eeprom[128], mac[ETH_ALEN];
	unsigned int slot, i;
	int mapped;

	for (slot = 0; slot < ARRAY_SIZE(baseaddr); slot++)
		if (baseaddr[slot] == base)
			break;
	if (slot == ARRAY_SIZE(baseaddr))
		return -ENODEV;

	fe98_set_layout(p, base, fe98_io_re1000);
	if (fe98_claim(p))
		return -EBUSY;

	if (!fe98_signature(p, 0x50))
		goto nomatch;

	i = fe98_inb(p, FE98_BMPR19) & FE98_B19_ADDR;
	if (baseaddr[i] != base)
		goto nomatch;

	fe98_jli_eeprom_read(p, eeprom, sizeof(eeprom));

	if (eeprom[0] != fe98_inb(p, FE98_BMPR19))
		goto nomatch;
	if (eeprom[1] != 0xff)
		goto nomatch;
	for (i = 2; i < 8; i++)
		if (eeprom[i] != 0xff)
			goto nomatch;
	for (i = 14; i < 24; i++)
		if (eeprom[i] != 0xff)
			goto nomatch;

	memcpy(mac, eeprom + 8, ETH_ALEN);
	if (!fe98_valid_mac(mac, 0x0000f4))
		goto nomatch;

	mapped = (fe98_inb(p, FE98_BMPR19) & FE98_B19_IRQ) >>
		 FE98_B19_IRQ_SHIFT;
	if (irqmap[mapped] != irq)
		netdev_warn(dev, "EEPROM selects IRQ %d, using %d\n",
			    irqmap[mapped], irq);

	p->type = FE98_RE1000P;
	p->board = "RE1000Plus/ME1500";
	eth_hw_addr_set(dev, mac);

	return 0;

nomatch:
	fe98_nomatch(p);
	return -ENODEV;
}

static int fe98_probe_ubn(struct net_device *dev, unsigned int base, int irq)
{
	struct fe98_priv *p = netdev_priv(dev);
	u8 mac[ETH_ALEN], save7, code;

	if ((base & ~0x1c00u) != 0xd0)
		return -ENODEV;

	fe98_set_layout(p, base, fe98_io_ubn);
	if (fe98_claim(p))
		return -EBUSY;

	if (!fe98_signature(p, 0x58))
		goto nomatch;

	/* Writing DLCR7 keeps this board from wedging during ROM reads. */
	save7 = fe98_inb(p, FE98_DLCR7);
	fe98_outb(p, FE98_DLCR7,
		  p->proto_dlcr7 | FE98_D7_RBS_BMPR | FE98_D7_POWER_UP);

	fe98_read_idrom(p, mac);
	if (!fe98_valid_mac(mac, 0x00dd01) || !fe98_idrom_checksum_ok(p, mac))
		goto restore;

	code = fe98_irq_code(irq, 0x01, 0x02, 0x04, 0x08);
	if (!code) {
		netdev_err(dev, "Access/PC at 0x%x: unsupported IRQ %d (use 3, 5, 6 or 12)\n",
			   base, irq);
		fe98_outb(p, FE98_DLCR7, save7);
		fe98_nomatch(p);
		return -EINVAL;
	}

	p->type = FE98_UBN;
	p->board = "Access/PC";
	p->irq_reg = code;
	eth_hw_addr_set(dev, mac);

	return 0;

restore:
	fe98_outb(p, FE98_DLCR7, save7);
nomatch:
	fe98_nomatch(p);
	return -ENODEV;
}

static int fe98_probe_generic(struct net_device *dev, unsigned int base,
			      int irq)
{
	struct fe98_priv *p = netdev_priv(dev);
	u8 mac[ETH_ALEN];

	fe98_set_layout(p, base, fe98_io_generic);
	if (fe98_claim(p))
		return -EBUSY;

	if (!fe98_signature(p, 0x58))
		goto nomatch;

	fe98_read_idrom(p, mac);
	if (!fe98_valid_mac(mac, 0x000000))
		goto nomatch;

	p->type = FE98_GENERIC;
	p->board = fe98_valid_mac(mac, 0x000061) ?
		   "Gateway Ethernet" : "Generic MB86960";
	eth_hw_addr_set(dev, mac);

	return 0;

nomatch:
	fe98_nomatch(p);
	return -ENODEV;
}

static int fe98_probe_one(struct net_device *dev, unsigned int base, int irq)
{
	int err;

	fe98_defaults(netdev_priv(dev));

	err = fe98_probe_re1000(dev, base, irq);
	if (err != -ENODEV)
		return err;

	err = fe98_probe_cnet9ne(dev, base, irq);
	if (err != -ENODEV)
		return err;

	err = fe98_probe_ssi(dev, base, irq);
	if (err != -ENODEV)
		return err;

	err = fe98_probe_jli(dev, base, irq);
	if (err != -ENODEV)
		return err;

	err = fe98_probe_ubn(dev, base, irq);
	if (err != -ENODEV)
		return err;

	return fe98_probe_generic(dev, base, irq);
}

static void fe98_board_init(struct fe98_priv *p)
{
	switch (p->type) {
	case FE98_RE1000:
		fe98_outb(p, FE98_BMPR16, p->irq_reg);
		break;
	case FE98_RE1000P:
		udelay(200);
		fe98_outb(p, 0x1e, fe98_inb(p, 0x1e));
		udelay(300);
		break;
	case FE98_CNET9NE:
		fe98_outb(p, FE98_BMPR16, 0x10);
		break;
	case FE98_UBN:
		fe98_outb(p, FE98_DLCR7,
			  p->proto_dlcr7 | FE98_D7_RBS_BMPR |
			  FE98_D7_POWER_UP);
		fe98_outb(p, 0x18, 0x00);
		udelay(200);
		fe98_outb(p, 0x14, p->irq_reg);
		break;
	default:
		break;
	}
}

static void fe98_chip_stop(struct net_device *dev)
{
	struct fe98_priv *p = netdev_priv(dev);

	fe98_outb(p, FE98_DLCR2, 0x00);
	fe98_outb(p, FE98_DLCR3, 0x00);
	udelay(200);
	fe98_outb(p, FE98_DLCR6, p->proto_dlcr6 | FE98_D6_DLC_DISABLE);
	udelay(200);
	fe98_outb(p, FE98_DLCR0, 0xff);
	fe98_outb(p, FE98_DLCR1, 0xff);
	udelay(200);
	fe98_outb(p, FE98_DLCR7, p->proto_dlcr7);
	udelay(200);

	p->txb_free = FE98_TXB_SIZE;
	p->txb_count = 0;
	p->txb_sched = 0;
	p->filter_change = false;
	p->running = false;
}

static void fe98_build_filter(struct net_device *dev, u8 *mar)
{
	struct netdev_hw_addr *ha;

	memset(mar, 0, 8);
	if (dev->flags & IFF_ALLMULTI) {
		memset(mar, 0xff, 8);
		return;
	}

	rcu_read_lock();
	netdev_for_each_mc_addr(ha, dev) {
		unsigned int bit = ether_crc_le(ETH_ALEN, ha->addr) >> 26;

		mar[bit >> 3] |= 1 << (bit & 7);
	}
	rcu_read_unlock();
}

static void fe98_loadmar_locked(struct fe98_priv *p)
{
	udelay(200);
	fe98_outb(p, FE98_DLCR6, p->proto_dlcr6 | FE98_D6_DLC_DISABLE);
	udelay(200);
	fe98_outb(p, FE98_DLCR7,
		  p->proto_dlcr7 | FE98_D7_RBS_MAR | FE98_D7_POWER_UP);
	fe98_outblk(p, FE98_MAR8, p->filter, 8);
	fe98_outb(p, FE98_DLCR7,
		  p->proto_dlcr7 | FE98_D7_RBS_BMPR | FE98_D7_POWER_UP);
	udelay(200);
	fe98_outb(p, FE98_DLCR6, p->proto_dlcr6 | FE98_D6_DLC_ENABLE);
	udelay(200);
	p->filter_change = false;
}

static void fe98_apply_mode_locked(struct net_device *dev)
{
	struct fe98_priv *p = netdev_priv(dev);
	u8 mar[8];

	if (dev->flags & IFF_PROMISC) {
		fe98_outb(p, FE98_DLCR5,
			  p->proto_dlcr5 | FE98_D5_AFM0 | FE98_D5_AFM1);
		p->filter_change = false;
		return;
	}

	fe98_outb(p, FE98_DLCR5, p->proto_dlcr5 | FE98_D5_AFM1);
	fe98_build_filter(dev, mar);
	memcpy(p->filter, mar, sizeof(mar));
	fe98_loadmar_locked(p);
}

static void fe98_chip_init(struct net_device *dev)
{
	struct fe98_priv *p = netdev_priv(dev);
	static const u8 no_filter[8] = { 0 };

	fe98_board_init(p);

	udelay(200);
	fe98_outb(p, FE98_DLCR6, p->proto_dlcr6 | FE98_D6_DLC_DISABLE);
	udelay(200);

	fe98_outb(p, FE98_DLCR7,
		  p->proto_dlcr7 | FE98_D7_RBS_DLCR | FE98_D7_POWER_UP);
	udelay(200);
	fe98_outblk(p, FE98_DLCR8, dev->dev_addr, ETH_ALEN);

	fe98_outb(p, FE98_DLCR7,
		  p->proto_dlcr7 | FE98_D7_RBS_MAR | FE98_D7_POWER_UP);
	fe98_outblk(p, FE98_MAR8, no_filter, sizeof(no_filter));

	fe98_outb(p, FE98_DLCR7,
		  p->proto_dlcr7 | FE98_D7_RBS_BMPR | FE98_D7_POWER_UP);
	fe98_outb(p, FE98_DLCR0, 0xff);
	fe98_outb(p, FE98_DLCR1, 0xff);
	fe98_outb(p, FE98_DLCR2, 0x00);
	fe98_outb(p, FE98_DLCR3, 0x00);
	fe98_outb(p, FE98_DLCR4, p->proto_dlcr4);
	fe98_outb(p, FE98_DLCR5, p->proto_dlcr5);
	fe98_outb(p, FE98_BMPR10, 0x00);
	fe98_outb(p, FE98_BMPR11, FE98_B11_CTRL_SKIP | FE98_B11_MODE1);
	fe98_outb(p, FE98_BMPR12, 0x00);
	fe98_outb(p, FE98_BMPR13, p->bmpr13);
	fe98_outb(p, FE98_BMPR14, 0x00);
	fe98_outb(p, FE98_BMPR15, 0x00);
	fe98_outb(p, FE98_DLCR2, FE98_TMASK);
	fe98_outb(p, FE98_DLCR3, FE98_RMASK);

	udelay(200);
	fe98_outb(p, FE98_DLCR6, p->proto_dlcr6 | FE98_D6_DLC_ENABLE);
	udelay(200);

	p->txb_free = FE98_TXB_SIZE;
	p->txb_count = 0;
	p->txb_sched = 0;
	p->tx_excolls = 0;
	p->running = true;

	fe98_apply_mode_locked(dev);
}

static void fe98_xmit_locked(struct fe98_priv *p)
{
	p->txb_sched = p->txb_count;
	p->txb_count = 0;
	p->txb_free = FE98_TXB_SIZE;
	p->tx_excolls = 0;
	fe98_outb(p, FE98_BMPR10,
		  (p->txb_sched & FE98_B10_COUNT) | FE98_B10_START);
}

static void fe98_write_packet(struct fe98_priv *p, const struct sk_buff *skb)
{
	unsigned int len = skb->len;
	unsigned int rounded = (len + 1) & ~1u;
	unsigned int charged = rounded < FE98_MIN_FRAME ?
			       FE98_MIN_FRAME : rounded;
	unsigned int wire = len < FE98_MIN_FRAME ? FE98_MIN_FRAME : len;
	unsigned int i;
	const u8 *data = skb->data;

	fe98_outw(p, FE98_BMPR8, wire);

	p->txb_free -= 2 + charged;
	p->txb_count++;

	for (i = 0; i + 1 < len; i += 2)
		fe98_outw(p, FE98_BMPR8, data[i] | (data[i + 1] << 8));
	if (i < len)
		fe98_outw(p, FE98_BMPR8, data[i]);

	for (i = rounded; i < charged; i += 2)
		fe98_outw(p, FE98_BMPR8, 0);
}

static void fe98_tx_done(struct net_device *dev, bool *wake)
{
	struct fe98_priv *p = netdev_priv(dev);
	unsigned int col;

	if (fe98_inb(p, FE98_DLCR0) & FE98_D0_COLLID) {
		fe98_outb(p, FE98_DLCR0, FE98_D0_COLLID);
		col = (fe98_inb(p, FE98_DLCR4) & FE98_D4_COL) >>
		      FE98_D4_COL_SHIFT;
		if (!col)
			col = 1;
		dev->stats.collisions += col;
	}

	col = p->tx_excolls;
	if (col > p->txb_sched)
		col = p->txb_sched;
	dev->stats.tx_packets += p->txb_sched - col;
	dev->stats.tx_errors += col;
	dev->stats.collisions += col * 16;
	p->txb_sched = 0;

	/* One buffer bank has drained; feed the next one if it has data. */
	if (p->txb_count)
		fe98_xmit_locked(p);
	else
		*wake = true;
}

static void fe98_tint(struct net_device *dev, u8 tstat, bool *wake)
{
	struct fe98_priv *p = netdev_priv(dev);

	if (tstat & FE98_D0_COLL16) {
		fe98_outb(p, FE98_DLCR0, FE98_D0_COLLID);
		fe98_outb(p, FE98_BMPR11,
			  FE98_B11_CTRL_SKIP | FE98_B11_MODE1);
		p->tx_excolls++;
	}

	if (tstat & FE98_D0_TXDONE)
		fe98_tx_done(dev, wake);
}

static void fe98_skip_packet(struct fe98_priv *p, unsigned int len)
{
	unsigned int i;

	if (len > 12) {
		fe98_inw(p, FE98_BMPR8);
		fe98_inw(p, FE98_BMPR8);
		fe98_outb(p, FE98_BMPR14, FE98_B14_SKIP);
	} else {
		for (i = 0; i < len; i += 2)
			fe98_inw(p, FE98_BMPR8);
	}
}

static void fe98_reset_locked(struct net_device *dev, bool *wake)
{
	struct fe98_priv *p = netdev_priv(dev);

	dev->stats.tx_errors += p->txb_sched + p->txb_count;
	fe98_chip_stop(dev);
	fe98_chip_init(dev);
	*wake = true;
}

static void fe98_rint(struct net_device *dev, u8 rstat, bool *wake)
{
	struct fe98_priv *p = netdev_priv(dev);
	unsigned int i;

	if (rstat & (FE98_D1_OVRFLO | FE98_D1_CRCERR |
		     FE98_D1_ALGERR | FE98_D1_SRTPKT))
		dev->stats.rx_errors++;
	if (rstat & FE98_D1_OVRFLO)
		dev->stats.rx_fifo_errors++;
	if (rstat & FE98_D1_CRCERR)
		dev->stats.rx_crc_errors++;
	if (rstat & FE98_D1_ALGERR)
		dev->stats.rx_frame_errors++;

	for (i = 0; i < 1920; i++) {
		struct sk_buff *skb;
		unsigned int j;
		u8 status;
		u16 len;
		u8 *dst;

		if (fe98_inb(p, FE98_DLCR5) & FE98_D5_BUFEMP)
			return;

		status = fe98_inw(p, FE98_BMPR8) & 0xff;
		len = fe98_inw(p, FE98_BMPR8);

		if ((status & 0xf0) != 0x20 ||
		    len < FE98_MIN_FRAME || len > FE98_MAX_FRAME) {
			netdev_err(dev, "receive buffer out of sync (status 0x%02x, length %u)\n",
				   status, len);
			dev->stats.rx_errors++;
			fe98_reset_locked(dev, wake);
			return;
		}

		skb = netdev_alloc_skb(dev, len + 2);
		if (!skb) {
			dev->stats.rx_dropped++;
			fe98_skip_packet(p, len);
			return;
		}
		skb_reserve(skb, 2);
		dst = skb_put(skb, len);

		for (j = 0; j < len; j += 2) {
			u16 word = fe98_inw(p, FE98_BMPR8);

			dst[j] = word;
			if (j + 1 < len)
				dst[j + 1] = word >> 8;
		}

		skb->protocol = eth_type_trans(skb, dev);
		dev->stats.rx_packets++;
		dev->stats.rx_bytes += len;
		netif_rx(skb);
	}

	netdev_err(dev, "receive flood, resetting\n");
	fe98_reset_locked(dev, wake);
}

static irqreturn_t fe98_interrupt(int irq, void *dev_id)
{
	struct net_device *dev = dev_id;
	struct fe98_priv *p = netdev_priv(dev);
	bool wake = false, handled = false;
	unsigned int loops = 64;
	u8 tstat, rstat;

	spin_lock(&p->lock);
	do {
		tstat = fe98_inb(p, FE98_DLCR0) & FE98_TMASK;
		rstat = fe98_inb(p, FE98_DLCR1) & FE98_RMASK;
		if (!tstat && !rstat)
			break;

		handled = true;
		fe98_outb(p, FE98_DLCR0, tstat);
		fe98_outb(p, FE98_DLCR1, rstat);

		if (tstat)
			fe98_tint(dev, tstat, &wake);
		if (rstat)
			fe98_rint(dev, rstat, &wake);
		if (p->filter_change && !p->txb_sched && !p->txb_count)
			fe98_loadmar_locked(p);
	} while (--loops);
	spin_unlock(&p->lock);

	if (wake)
		netif_wake_queue(dev);

	return handled ? IRQ_HANDLED : IRQ_NONE;
}

static void fe98_set_rx_mode(struct net_device *dev)
{
	struct fe98_priv *p = netdev_priv(dev);
	unsigned long flags;
	u8 mar[8];

	if (!netif_running(dev))
		return;

	if (dev->flags & IFF_PROMISC) {
		spin_lock_irqsave(&p->lock, flags);
		if (p->running)
			fe98_outb(p, FE98_DLCR5,
				  p->proto_dlcr5 | FE98_D5_AFM0 |
				  FE98_D5_AFM1);
		p->filter_change = false;
		spin_unlock_irqrestore(&p->lock, flags);
		return;
	}

	fe98_build_filter(dev, mar);

	spin_lock_irqsave(&p->lock, flags);
	if (p->running) {
		fe98_outb(p, FE98_DLCR5, p->proto_dlcr5 | FE98_D5_AFM1);
		memcpy(p->filter, mar, sizeof(mar));
		p->filter_change = true;
		if (!p->txb_sched && !p->txb_count &&
		    !(fe98_inb(p, FE98_DLCR1) & FE98_D1_PKTRDY))
			fe98_loadmar_locked(p);
	}
	spin_unlock_irqrestore(&p->lock, flags);
}

static int fe98_open(struct net_device *dev)
{
	struct fe98_priv *p = netdev_priv(dev);
	unsigned long flags;
	int err;

	err = request_irq(dev->irq, fe98_interrupt, IRQF_SHARED,
			  dev->name, dev);
	if (err) {
		netdev_err(dev, "cannot get IRQ %u: %d\n", dev->irq, err);
		return err;
	}

	spin_lock_irqsave(&p->lock, flags);
	fe98_chip_init(dev);
	spin_unlock_irqrestore(&p->lock, flags);

	netif_start_queue(dev);
	return 0;
}

static int fe98_close(struct net_device *dev)
{
	struct fe98_priv *p = netdev_priv(dev);
	unsigned long flags;

	netif_stop_queue(dev);
	spin_lock_irqsave(&p->lock, flags);
	fe98_chip_stop(dev);
	spin_unlock_irqrestore(&p->lock, flags);
	free_irq(dev->irq, dev);

	return 0;
}

static netdev_tx_t fe98_start_xmit(struct sk_buff *skb,
				   struct net_device *dev)
{
	struct fe98_priv *p = netdev_priv(dev);
	unsigned long flags;

	if (skb->len < ETH_HLEN || skb->len > FE98_MAX_FRAME) {
		dev->stats.tx_errors++;
		dev_kfree_skb(skb);
		return NETDEV_TX_OK;
	}

	spin_lock_irqsave(&p->lock, flags);
	if (p->txb_free < FE98_TXB_NEED ||
	    p->txb_count >= FE98_QUEUEING_MAX) {
		netif_stop_queue(dev);
		spin_unlock_irqrestore(&p->lock, flags);
		return NETDEV_TX_BUSY;
	}

	fe98_write_packet(p, skb);
	if (p->txb_count && !p->txb_sched)
		fe98_xmit_locked(p);
	spin_unlock_irqrestore(&p->lock, flags);

	dev_kfree_skb(skb);
	return NETDEV_TX_OK;
}

static void fe98_tx_timeout(struct net_device *dev, unsigned int txqueue)
{
	struct fe98_priv *p = netdev_priv(dev);
	unsigned long flags;

	netif_stop_queue(dev);
	spin_lock_irqsave(&p->lock, flags);
	netdev_warn(dev, "transmit timeout (%u queued, %u scheduled)\n",
		    p->txb_count, p->txb_sched);
	dev->stats.tx_errors += p->txb_sched + p->txb_count;
	fe98_chip_stop(dev);
	fe98_chip_init(dev);
	spin_unlock_irqrestore(&p->lock, flags);

	netif_wake_queue(dev);
}

static const struct net_device_ops fe98_netdev_ops = {
	.ndo_open		= fe98_open,
	.ndo_stop		= fe98_close,
	.ndo_start_xmit		= fe98_start_xmit,
	.ndo_tx_timeout		= fe98_tx_timeout,
	.ndo_set_rx_mode	= fe98_set_rx_mode,
	.ndo_validate_addr	= eth_validate_addr,
};

static int __init fe98_probe_card(unsigned int base, int irq)
{
	struct net_device *dev;
	struct fe98_priv *p;
	int err;

	if (!base || irq <= 0) {
		pr_err("fe98: io 0x%x irq %d is not a usable configuration\n",
		       base, irq);
		return -EINVAL;
	}

	dev = alloc_etherdev(sizeof(struct fe98_priv));
	if (!dev)
		return -ENOMEM;

	p = netdev_priv(dev);
	spin_lock_init(&p->lock);
	dev->base_addr = base;
	dev->irq = pc98_cbus_irq(irq);

	err = fe98_probe_one(dev, base, irq);
	if (err)
		goto free;

	dev->netdev_ops = &fe98_netdev_ops;
	dev->watchdog_timeo = msecs_to_jiffies(2000);

	/* Leave the card idle until the interface is opened. */
	fe98_chip_stop(dev);

	err = register_netdev(dev);
	if (err) {
		pc98_cbus_release_regions(&p->cbus);
		goto free;
	}

	netdev_info(dev, "%s at io 0x%x, IRQ %d, address %pM\n",
		    p->board, base, dev->irq, dev->dev_addr);
	return 0;

free:
	free_netdev(dev);
	return err;
}

static int __init fe98_init(void)
{
	int i, registered = 0, err = -ENODEV;
	int nr = min(fe98_io_num, FE98_MAX_CARDS);

	for (i = 0; i < nr && fe98_io[i]; i++) {
		int ret = fe98_probe_card(fe98_io[i], fe98_irq[i]);

		if (ret) {
			if (ret != -ENODEV)
				pr_err("fe98: io 0x%x irq %d: error %d\n",
				       fe98_io[i], fe98_irq[i], ret);
			err = ret;
		} else {
			registered++;
		}
	}

	return registered ? 0 : err;
}
device_initcall(fe98_init);
