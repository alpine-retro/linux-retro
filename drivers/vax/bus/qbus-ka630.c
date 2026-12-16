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
 * A KA630 cannot tell whether a Q-bus slot is occupied: reading or
 * writing an address that nobody answers machine checks, just as it
 * does on the real machine.  Scanning the I/O page for devices is
 * therefore not possible, so this adapter describes the standard Q-bus
 * configuration of the machine instead.  A device that is not there
 * will still be probed and will machine check, exactly as it would on
 * hardware; leave the driver for it out of the kernel instead.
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
static const struct ka630_qbus_device ka630_qbus_devices[] = {
#ifdef CONFIG_DZ
	{ 0x040, 0x0c0 },	/* DZV11 at 0o760100, vectors 0o300/0o304 */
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

/*
 * The Q-bus map registers of the KA630 are not supported yet: they are
 * not needed for devices that do programmed I/O, and documenting their
 * behaviour properly is a job for the first DMA driver (RL11, DELQA).
 */
static struct vax_dmamap *ka630_alloc_mapregs(struct device *busdev,
					      void *start, unsigned int len)
{
	pr_warn_once("qbus: DMA mapping registers are not implemented yet\n");

	return NULL;
}

static void ka630_unmap(struct device *busdev, struct vax_dmamap *map)
{
}

static void ka630_dumpmap(struct device *busdev)
{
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
 * Returns 0 when every vector is taken.
 */
static unsigned int ka630_alloc_vector(struct device *busdev)
{
	unsigned int vector;

	do {
		vector = 4 * find_first_zero_bit(ka630_qbus.vector_bitmap,
						 QBUS_NUM_VECTORS);
		if (!vector)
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

static int __init ka630_qbus_probe(struct platform_device *pdev)
{
	struct device *busdev = &pdev->dev;
	struct qbus_device *qbus_dev;
	const struct ka630_qbus_device *dev;
	unsigned int i;

	ka630_qbus.bus_ops = &ka630_bus_ops;
	busdev->driver_data = &ka630_qbus;

	/* Vector 0 does not exist; do not hand it out */
	set_bit(0, ka630_qbus.vector_bitmap);

	pr_info("qbus: KA630 adapter, I/O page at 0x%08x\n",
		KA630_IOSPACE_BASE);

	for (i = 0; i < ARRAY_SIZE(ka630_qbus_devices); i++) {
		dev = &ka630_qbus_devices[i];

		/* Vectors wired onto the board are not free for others */
		if (dev->vector)
			set_bit(dev->vector / 4, ka630_qbus.vector_bitmap);

		qbus_dev = kzalloc(sizeof(*qbus_dev), GFP_KERNEL);
		if (qbus_dev == NULL) {
			pr_err("qbus: cannot allocate a device for CSR %o\n",
			       QBUS_OCTAL_CSR(dev->csr));
			return -ENOMEM;
		}

		qbus_dev->csr = dev->csr;
		qbus_dev->vector = dev->vector;
		qbus_dev->dev.bus = &qbus_bus_type;
		qbus_dev->dev.parent = busdev;

		dev_set_name(&qbus_dev->dev, "qbus-%o",
			     QBUS_OCTAL_CSR(dev->csr));

		qbus_register_device(qbus_dev);
	}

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
