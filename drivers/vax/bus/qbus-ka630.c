/*
 * Support for the Q-bus adapter built into the KA630 CPU of the
 * MicroVAX II.
 *
 * The KA630 maps the 8K Q-bus I/O page into physical memory at
 * 0x20000000, which is the same place the CQBIC puts it, and it routes
 * a Q-bus interrupt vector to SCB offset 0o200 + vector, which is also
 * what the CQBIC does.  The two adapters differ in how they are found
 * and in how a Q-bus address is turned into a DMA address.
 *
 * A KA630 cannot tell whether a Q-bus slot is occupied in the way a
 * PCI bus can: reading or writing an address that nobody answers
 * machine checks, just as it does on the real machine.  The Q-bus bus
 * type turns that machine check into a "not there" answer, so this
 * adapter asks the I/O page which of the boards it knows about are
 * fitted instead of assuming the standard configuration of the machine.
 * A board that is not there is simply not registered, and its driver,
 * if it was built in, has nothing to bind to.
 */

#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#include <asm/io.h>
#include <asm/bus/qbus.h>

#define KA630_IOSPACE_BASE	0x20000000

/*
 * The map registers translate the 22-bit Q-bus memory address space into
 * physical memory in 512-byte pages.  A valid register holds the page
 * number plus a valid bit.
 */
#define KA630_MAPREG_PHYS	0x20088000
#define KA630_NUMMAPREGS	8192

#define KA630_MAPREG_VALID	0x80000000
#define KA630_MAPREG_PFN	0x00007fff

/*
 * Q-bus interrupts land in the second half of the SCB: the CPU adds
 * 0o200 to the vector the device supplies.  The second half of the SCB
 * starts at index 128.
 */
#define KA630_SCB_OFFSET	128

struct ka630_qbus_device {
	unsigned int	csr;		/* Offset into the Q-bus I/O page */
	unsigned int	vector;		/* Q-bus vector, 0 if the driver
					   allocates one */
};

/*
 * The Q-bus devices a MicroVAX II can be expected to have.  Each entry
 * is only built in when its driver is, and the driver's probe still
 * has the last word on whether it wants the device.
 */
static const struct qbus_option ka630_qbus_devices[] = {
#ifdef CONFIG_DZ
	{ 0x040, 0x0c0, "DZV11" },	/* 0o760100, vectors 0o300/0o304 */
#endif
#ifdef CONFIG_BLK_DEV_RQ
	{ 0x1468, 0x000, "RQDX3" },	/* 0o772150, vector is programmable */
#endif
#ifdef CONFIG_TS11
	{ 0x1550, 0x094, "TS11" },	/* 0o772520, vector 0o224 */
#endif
#ifdef CONFIG_TQ
	{ 0x1940, 0x000, "TQK50" },	/* 0o774500, vector is programmable */
#endif
#ifdef CONFIG_LP11
	{ 0x1f4c, 0x080, "LP11" },	/* 0o777514, vector 0o200 */
#endif
#ifdef CONFIG_BLK_DEV_RL11
	{ 0x1900, 0x070, "RL11" },	/* 0o774400, vector 0o160 */
#endif
#ifdef CONFIG_DELQA
	{ 0x1920, 0x000, "DELQA" },	/* 0o774440, vector is programmable */
#endif
#ifdef CONFIG_CR11
	{ 0x1e70, 0x098, "CR11" },	/* 0o777160, vector 0o230 */
#endif
};

/*
 * The bus core reaches the operations through the first word of
 * driver_data, so this has to stay first in the adapter's state.
 */
struct ka630_qbus_private {
	struct qbus_ops *bus_ops;

	/* Which Q-bus vectors are in use, one bit per vector */
	DECLARE_BITMAP(vector_bitmap, QBUS_NUM_VECTORS);

	/* The map registers, as seen by the CPU */
	unsigned int __iomem *mapregbase;

	/* The I/O page, and what answered in it when we looked */
	void __iomem *iospace;
	struct qbus_scan scan;
};

static struct ka630_qbus_private ka630_qbus;

static void *ka630_ioremap(struct device *busdev, unsigned int bus_addr,
			   unsigned int size)
{
	return ioremap(KA630_IOSPACE_BASE + bus_addr, size);
}

static int ka630_vector_to_irq(struct device *busdev, unsigned int vector)
{
	return (vector / 4) + KA630_SCB_OFFSET;
}

static int ka630_request_irq(struct device *busdev, unsigned int vector,
			     irqreturn_t (*handler)(int, void *),
			     unsigned long irqflags, const char *devname,
			     void *dev_id)
{
	return request_irq(ka630_vector_to_irq(busdev, vector), handler,
			   irqflags, devname, dev_id);
}

/* How many 512-byte pages does a range of len bytes at start touch? */
static unsigned int ka630_pagelets(void *start, unsigned int len)
{
	unsigned long first = (unsigned long)start >> PAGELET_SHIFT;
	unsigned long last = ((unsigned long)start + len - 1) >> PAGELET_SHIFT;

	return last - first + 1;
}

/*
 * Find that many unused map registers.  Like the CQBIC allocator this is
 * a linear search: there are 8192 registers and at most a handful of
 * buffers to map.
 */
static int ka630_find_mapregs(struct ka630_qbus_private *ka630,
			      unsigned int n)
{
	unsigned int i, j;

	for (i = 0; i + n <= KA630_NUMMAPREGS; i += j + 1) {
		for (j = 0; j < n; j++) {
			if (ka630->mapregbase[i + j])
				break;
		}
		if (j == n)
			return i;
	}

	return -1;
}

/*
 * Map a buffer so that a Q-bus device can reach it, and return the
 * address the device has to use.  The buffer has to be in memory that
 * virt_to_phys() can translate.
 */
static struct vax_dmamap *ka630_alloc_mapregs(struct device *busdev,
					      void *start, unsigned int len)
{
	struct ka630_qbus_private *ka630 = busdev->driver_data;
	struct vax_dmamap *map;
	unsigned int pagelets, pfn, reg_value;
	int reg, i;

	map = kmalloc(sizeof(*map), GFP_ATOMIC);
	if (map == NULL)
		return NULL;

	pagelets = ka630_pagelets(start, len);

	reg = ka630_find_mapregs(ka630, pagelets);
	if (reg < 0) {
		kfree(map);
		return NULL;
	}

	pfn = virt_to_phys(start) >> PAGELET_SHIFT;
	reg_value = (pfn & KA630_MAPREG_PFN) | KA630_MAPREG_VALID;

	for (i = 0; i < pagelets; i++)
		ka630->mapregbase[reg + i] = reg_value++;

	map->reg = reg;
	map->pagelets = pagelets;
	map->virtaddr = start;
	map->busaddr = (reg << PAGELET_SHIFT) +
		       ((unsigned long)start & ~PAGELET_MASK);

	return map;
}

static void ka630_unmap(struct device *busdev, struct vax_dmamap *map)
{
	struct ka630_qbus_private *ka630 = busdev->driver_data;
	unsigned int reg = map->reg;
	unsigned int pagelets = map->pagelets;

	while (pagelets--)
		ka630->mapregbase[reg++] = 0;

	kfree(map);
}

static void ka630_dumpmap(struct device *busdev)
{
	struct ka630_qbus_private *ka630 = busdev->driver_data;
	unsigned int i;

	for (i = 0; i < KA630_NUMMAPREGS; i++) {
		if (ka630->mapregbase[i])
			pr_info("qbus: map register %04x = %08x (-> %08x)\n",
				i, ka630->mapregbase[i],
				(ka630->mapregbase[i] & KA630_MAPREG_PFN) <<
					PAGELET_SHIFT);
	}
}

/*
 * Mark a specific Q-bus vector as unavailable for dynamic allocation.
 * Returns 1 if it was already reserved.
 */
static unsigned int ka630_reserve_vector(struct device *busdev,
					 unsigned int vector)
{
	return test_and_set_bit(vector / 4, ka630_qbus.vector_bitmap);
}

/*
 * Locate an available interrupt vector, mark it reserved and return it.
 * Returns 0 when every vector is taken.  The low vectors belong to the
 * CPU, so start looking at 0o100 like DEC's own software does.
 */
static unsigned int ka630_alloc_vector(struct device *busdev)
{
	unsigned int vector;

	do {
		vector = 4 * find_next_zero_bit(ka630_qbus.vector_bitmap,
						QBUS_NUM_VECTORS,
						0100 / 4);
		if (vector >= 4 * QBUS_NUM_VECTORS)
			return 0;
	} while (ka630_reserve_vector(busdev, vector));

	return vector;
}

static void ka630_free_vector(struct device *busdev, unsigned int vector)
{
	vector /= 4;
	if (vector)
		clear_bit(vector, ka630_qbus.vector_bitmap);
}

static struct qbus_ops ka630_bus_ops = {
	.dma_map	= ka630_alloc_mapregs,
	.dma_unmap	= ka630_unmap,
	.dma_dumpmap	= ka630_dumpmap,
	.vector_to_irq	= ka630_vector_to_irq,
	.request_irq	= ka630_request_irq,
	.reserve_vector	= ka630_reserve_vector,
	.alloc_vector	= ka630_alloc_vector,
	.free_vector	= ka630_free_vector,
	.ioremap	= ka630_ioremap,
};

static int ka630_qbus_probe(struct platform_device *pdev)
{
	struct device *busdev = &pdev->dev;
	struct qbus_device *qbus_dev;
	const struct qbus_option *opt;
	unsigned int i;

	ka630_qbus.bus_ops = &ka630_bus_ops;
	busdev->driver_data = &ka630_qbus;

	ka630_qbus.mapregbase = ioremap(KA630_MAPREG_PHYS,
					 KA630_NUMMAPREGS * sizeof(unsigned int));
	if (ka630_qbus.mapregbase == NULL) {
		pr_err("qbus: cannot map the map registers\n");
		return -ENOMEM;
	}

	ka630_qbus.iospace = ioremap(KA630_IOSPACE_BASE, QBUS_IOSPAGE_SIZE);
	if (ka630_qbus.iospace == NULL) {
		pr_err("qbus: cannot map the I/O page\n");
		return -ENOMEM;
	}

	/*
	 * Ask the bus what is fitted before any driver is bound: some of
	 * the registers of a board clear on read, so a board that is
	 * already being driven must not be poked again.
	 */
	qbus_scan_iospace(&ka630_qbus.scan, "KA630", ka630_qbus.iospace);

	/* Vector 0 does not exist; do not hand it out */
	set_bit(0, ka630_qbus.vector_bitmap);

	pr_info("qbus: KA630 adapter, I/O page at 0x%08x\n",
		KA630_IOSPACE_BASE);

	for (i = 0; i < ARRAY_SIZE(ka630_qbus_devices); i++) {
		opt = &ka630_qbus_devices[i];

		if (!qbus_option_present(&ka630_qbus.scan, opt->csr)) {
			pr_info("qbus: no %s at 0o%o\n", opt->name,
				QBUS_OCTAL_CSR(opt->csr));
			continue;
		}

		/* Vectors wired onto the board are not free for others */
		if (opt->vector)
			set_bit(opt->vector / 4, ka630_qbus.vector_bitmap);

		qbus_dev = kzalloc(sizeof(*qbus_dev), GFP_KERNEL);
		if (qbus_dev == NULL) {
			pr_err("qbus: cannot allocate a device for CSR %o\n",
			       QBUS_OCTAL_CSR(opt->csr));
			return -ENOMEM;
		}

		qbus_dev->csr = opt->csr;
		qbus_dev->vector = opt->vector;
		qbus_dev->dev.bus = &qbus_bus_type;
		qbus_dev->dev.parent = busdev;

		dev_set_name(&qbus_dev->dev, "qbus-%o",
			     QBUS_OCTAL_CSR(opt->csr));

		pr_info("qbus: found %s at 0o%o\n", opt->name,
			QBUS_OCTAL_CSR(opt->csr));

		qbus_register_device(qbus_dev);
	}

	qbus_report_unclaimed(&ka630_qbus.scan, ka630_qbus_devices,
			      ARRAY_SIZE(ka630_qbus_devices));

	return 0;
}

static struct platform_driver ka630_qbus_driver = {
	.probe	= ka630_qbus_probe,
	.driver	= {
		.name	= "ka630-qbus",
	},
};

int __init ka630_qbus_init(void)
{
	return platform_driver_register(&ka630_qbus_driver);
}

subsys_initcall(ka630_qbus_init);
