
#include <asm/io.h>
#include <linux/sched.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/device.h>

#include <asm/bus/qbus.h>
#include <asm/ioprobe.h>

#define QBUS_DEBUG 0

#define CQBIC_MAPREGPHYS 0x20088000
#define CQBIC_NUMMAPREGS 8192

#define CQBIC_IOSPACE_BASE 0x20000000
#define CQBIC_IOSPACE_SIZE 0x00002000

static unsigned int *cqbic_mapregbase;

static DECLARE_BITMAP(qbus_vector_bitmap, QBUS_NUM_VECTORS);

/* Given a (start, len), how many pagelets does this span? */

static unsigned int num_pagelets(void *start, unsigned int len)
{
	unsigned int start_pagelet;
	unsigned int end_pagelet;

	start_pagelet = (unsigned int)start >> PAGELET_SHIFT;
	end_pagelet = ((unsigned int)start + len - 1) >> PAGELET_SHIFT;

	return end_pagelet - start_pagelet + 1;
}

static int find_n_free(unsigned int n)
{
	int i;
	int j;

	i = 0;
	while (i < (8192 - n)) {
		for (j=0; j<n; j++) {
			if (cqbic_mapregbase[i+j]) {
				/* This reg in use */
				break;
			}
		}
		if (j == n) {
			/* Found N contiguous free entries at offset I */
			return i;
		}
		i += j+1;
	}
	return -1;
}

/* Allocate a bunch of map registers sufficient to map 'len' bytes
   at address 'start'.

   This is a very dumb allocator - does linear searches for available
   registers.  Need a better way to do this.  My first thought was to
   use bits 30:0 in invalid map registers to contain forward and 
   backward links to maintain a list of free registers.  However, bits
   30:20 are reserved (read as zero and should be written as zero),
   so that only leaves us with 20 bits for links.  This would be 
   OK if we allow the allocation granularity to be 8 registers. - KPH
*/

struct vax_dmamap *qbus_alloc_mapregs(void *start, unsigned int len)
{
	struct vax_dmamap *map;

	map = kmalloc(sizeof(struct vax_dmamap), GFP_ATOMIC);
	if (map != NULL) {
		int reg;
		unsigned int pagelets;

		pagelets = num_pagelets(start, len);

		reg = find_n_free(pagelets);
		if (reg != -1) {
			unsigned int pfn;
			unsigned int reg_value;
			int i;

			pfn = virt_to_phys(start) >> PAGELET_SHIFT;
			reg_value = (pfn & 0xfffff) | 0x80000000;

			for (i = reg; i < reg + pagelets; i++, reg_value++) {
				cqbic_mapregbase[i] = reg_value;
			}

			map->reg = reg;
			map->pagelets = pagelets;
			map->virtaddr = start;
			map->busaddr = (reg * PAGELET_SIZE) + ((unsigned int)start & ~PAGELET_MASK);
#if QBUS_DEBUG
			printk("Using map registers 0x%04x to 0x%04x to map virt %p to %p (bus %08x)\n", 
					reg, reg + pagelets - 1,
					start, (char *)start + len - 1, map->busaddr);
#endif

		} else {
			kfree(map);
			map = NULL;
		}
	}
	return map;
}

void qbus_unmap(struct vax_dmamap *map)
{
#if QBUS_DEBUG
	printk("Zapping map registers 0x%04x to 0x%04x\n", map->reg, map->reg + map->pagelets - 1);
#endif
	while (map->pagelets--) {
		cqbic_mapregbase[map->reg] = 0;
		map->reg++;
	}
	kfree(map);
}

void qbus_dumpmap(void)
{
	int i;

	for (i=0; i<CQBIC_NUMMAPREGS; i++) {
		if (cqbic_mapregbase[i] != 0) {
			printk("CQBIC map reg %04x = %08x (-> %08x)\n", i, 
				cqbic_mapregbase[i],
				(cqbic_mapregbase[i] & 0xfffff) << PAGELET_SHIFT);
		}
	}
}
		

/* Traditionally, QBUS interrupt vectors are multiples of 4.
   The CQBIC maps QBUS interrupts to the second page of the SCB 
   (each page of the SCB contains 128 vectors, hence the '+ 128'). */

int qbus_vector_to_irq(unsigned int vector)
{
	return (vector / 4) + 128;
}

int qbus_request_irq(unsigned int vector,
        irqreturn_t (*handler)(int, void *, struct pt_regs *),
        unsigned long irqflags,
        const char * devname,
        void *dev_id)
{
	return request_irq(qbus_vector_to_irq(vector), handler, irqflags, devname, dev_id);
}

/* Mark a specific QBUS vector as unavailable for dynamic allocation.
   Returns 0 if was previously available, 1 if previously reserved */

unsigned int qbus_reserve_vector (unsigned int vector)
{
	return test_and_set_bit(vector / 4, qbus_vector_bitmap);
}

/* Locate an available interrupt vector and mark it reserved.  Return 0 
   if none available.  */

unsigned int qbus_alloc_vector(void)
{
	unsigned int vector;

	do {
		vector = 4 * find_first_zero_bit(qbus_vector_bitmap, QBUS_NUM_VECTORS);
		if (!vector) {
			return 0;
		}
	} while (qbus_reserve_vector(vector));

	return vector;
}

/* Mark a QBUS interrupt vector as available */

void qbus_free_vector(unsigned int vector)
{
	vector = vector / 4;
	if (vector) {
		clear_bit(vector, qbus_vector_bitmap);
	}
}

void *qbus_ioremap(unsigned int bus_addr, unsigned int size)
{
	return ioremap(CQBIC_IOSPACE_BASE + bus_addr, size);
}

/* These functions support the QBUS device type for the driver model */

static ssize_t qbus_show_csr(struct device *dev, char *buf)
{
	struct qbus_device *qbus_dev = QBUS_DEV(dev);
	return sprintf(buf, "0x%04x\n", qbus_dev->csr);
}

static DEVICE_ATTR(csr, S_IRUGO, qbus_show_csr, NULL);

static ssize_t qbus_show_csr_octal(struct device *dev, char *buf)
{
	struct qbus_device *qbus_dev = QBUS_DEV(dev);
	return sprintf(buf, "%o\n", QBUS_OCTAL_CSR(qbus_dev->csr));
}

static DEVICE_ATTR(csr_octal, S_IRUGO, qbus_show_csr_octal, NULL);

static void __init qbus_device_detected(unsigned int csr_offset)
{
	struct qbus_device *qbus_dev;

	qbus_dev = kmalloc(sizeof(*qbus_dev), GFP_KERNEL);
	if (qbus_dev == NULL) {
		printk("qbus_device_detected: cannot allocate "
			"device structure for CSR 0x%x\n", csr_offset);
		return;
	}

	memset(qbus_dev, 0, sizeof(*qbus_dev));

	qbus_dev->csr = csr_offset;
	qbus_dev->dev.bus = &qbus_bus_type;

	snprintf(qbus_dev->dev.bus_id, sizeof(qbus_dev->dev.bus_id),
		"qbus%o", QBUS_OCTAL_CSR(csr_offset));

	device_register(&qbus_dev->dev);
	device_create_file(&qbus_dev->dev, &dev_attr_csr);
	device_create_file(&qbus_dev->dev, &dev_attr_csr_octal);
}

static int __init qbus_cqbic_init(void)
{
	int i;
	void *cqbic_iospace;

	/* Mark vector 0 as reserved */
	set_bit(0, qbus_vector_bitmap);

	cqbic_mapregbase = (unsigned int *)ioremap(CQBIC_MAPREGPHYS, 
				CQBIC_NUMMAPREGS * sizeof(unsigned int));
#if QBUS_DEBUG
	printk("CQBIC map registers mapped at %p\n", cqbic_mapregbase);
#endif

	for (i=0; i<CQBIC_NUMMAPREGS; i++) {
		cqbic_mapregbase[i] = 0;
	}

	/* Now we scan the qbus and look for CSR addresses that have
	   something living there.  When we find a device, create a
	   driver model struct device for it */

	cqbic_iospace = ioremap(CQBIC_IOSPACE_BASE, CQBIC_IOSPACE_SIZE);

	for (i=0; i<CQBIC_IOSPACE_SIZE; i+=8) {
		if (iospace_probew(cqbic_iospace + i)) {
			qbus_device_detected(i);
		}
	}

	iounmap(cqbic_iospace);

	return 0;
}

subsys_initcall(qbus_cqbic_init);

/* These functions support the QBUS bus type for the driver model */

int qbus_register_driver(struct qbus_driver *drv)
{
	drv->drv.bus = &qbus_bus_type;

	return driver_register(&drv->drv);
}

void qbus_unregister_driver(struct qbus_driver *drv)
{
	return driver_unregister(&drv->drv);
}

/* This gets called for each device when a new driver is
   registered */

int qbus_bus_match(struct device *dev, struct device_driver *drv)
{
	struct qbus_device *qbus_dev = QBUS_DEV(dev);
	struct qbus_driver *qbus_drv = QBUS_DRV(drv);

#if QBUS_DEBUG
	printk("qbus_match: called dev %p, CSR %o, drv %p\n", dev, QBUS_OCTAL_CSR(qbus_dev->csr), drv);
#endif

	if (qbus_drv->probe &&
		(qbus_drv->probe(qbus_dev) == 0)) {

		/* Found a driver that is willing to handle this device */
		return 1;
	}

	return 0;
}

struct bus_type qbus_bus_type = {
	.name  = "qbus",
	.match = qbus_bus_match,
};

static int __init qbus_bus_init(void)
{
	return bus_register(&qbus_bus_type);
}

postcore_initcall(qbus_bus_init);


EXPORT_SYMBOL(qbus_register_driver);
EXPORT_SYMBOL(qbus_unregister_driver);
EXPORT_SYMBOL(qbus_bus_type);

