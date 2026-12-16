
#ifndef __VAX_BUS_QBUS_H
#define __VAX_BUS_QBUS_H

#include <linux/bitmap.h>
#include <linux/interrupt.h>
#include <asm/dma.h>
#include <linux/device.h>

#define QBUS_NUM_VECTORS 128

/* The Q-bus I/O page is 8K, an option can start on any longword
   boundary in it, and one option covers several of them. */
#define QBUS_IOSPAGE_SIZE	0x2000
#define QBUS_OPTION_ALIGN	0x4

/* Traditionally, CSR addresses for QBUS devices are expressed as
   760000 (octal) + CSR_OFFSET_WITHIN_BUS_IOSPACE */

#define QBUS_OCTAL_CSR(csr_offset) ((csr_offset) + 0760000)

/* Driver model support */
extern struct bus_type qbus_bus_type;

struct qbus_device {
	unsigned int	csr;
	/* The vector the board is wired to, if it has one.  Drivers for
	   boards whose vector is programmable allocate their own and
	   ignore this. */
	unsigned int	vector;
	struct device	dev;
};

struct qbus_driver {
	int			(*probe)(struct qbus_device *qbus_dev);
	struct device_driver	drv;
};

#define QBUS_DEV(_d)	container_of((_d), struct qbus_device, dev)
#define QBUS_DRV(_d)	container_of((_d), struct qbus_driver, drv)

int qbus_register_device(struct qbus_device *);
int qbus_register_driver(struct qbus_driver *);
void qbus_unregister_driver(struct qbus_driver *);

/*
 * The Q-bus has no configuration space: a board answers in the I/O page
 * whether or not anything knows what it is, and an address nobody drives
 * raises a machine check.  The iospace_probe*() helpers turn that machine
 * check into a "not there" answer, so a bus adapter can find out which
 * options are fitted instead of assuming the standard configuration of
 * the machine.  A scan reads the whole I/O page once, before any driver
 * has been bound, and remembers what answered.
 */
struct qbus_scan {
	DECLARE_BITMAP(present, QBUS_IOSPAGE_SIZE / QBUS_OPTION_ALIGN);
	const char	*busname;
};

/* One board we know about: its CSR, its wired vector (0 if the board
   allocates its own) and what to call it in the boot log. */
struct qbus_option {
	unsigned int	csr;
	unsigned int	vector;
	const char	*name;
};

void qbus_scan_iospace(struct qbus_scan *scan, const char *busname,
		       void __iomem *iospace);
bool qbus_option_present(const struct qbus_scan *scan, unsigned int csr);
void qbus_report_unclaimed(const struct qbus_scan *scan,
			   const struct qbus_option *options, unsigned int count);

/* In each of these bus ops, the first argument is a reference
   to the bus adapter device */
struct qbus_ops {
	struct vax_dmamap *	(*dma_map)(struct device *busdev, void *start, unsigned int len);
	void 			(*dma_unmap)(struct device *busdev, struct vax_dmamap *map);
	void			(*dma_dumpmap)(struct device *busdev);
	int 			(*vector_to_irq)(struct device *busdev, unsigned int vector);

	int 			(*request_irq)(struct device *busdev, unsigned int vector,
				        irqreturn_t (*handler)(int, void *),
				        unsigned long irqflags, const char * devname, void *dev_id);
	unsigned int 		(*reserve_vector)(struct device *busdev, unsigned int vector);
	unsigned int 		(*alloc_vector)(struct device *busdev);
	void 			(*free_vector)(struct device *busdev, unsigned int vector);
	void *			(*ioremap)(struct device *busdev, unsigned int bus_addr, unsigned int size);
};


void qbus_dumpmap(struct device *busdev);
struct vax_dmamap *qbus_alloc_mapregs(struct device *busdev, void *start, unsigned int len);
void qbus_unmap(struct device *busdev, struct vax_dmamap *mapping);

/* What system IRQ vector corresponds to the QBUS vector? */

int qbus_vector_to_irq(struct device *busdev, unsigned int vector);

/* Wrapper around request_irq() */

int qbus_request_irq(struct device *busdev, unsigned int qbus_vector,
	irqreturn_t (*handler)(int, void *),
	unsigned long irqflags, 
	const char * devname,
	void *dev_id);

/* Mark a specific QBUS vector as unavailable for dynamic allocation.
   Returns 0 if was previously available, 1 if previously reserved */

unsigned int qbus_reserve_vector(struct device *busdev, unsigned int vector);

/* Return an available interrupt vector */

unsigned int qbus_alloc_vector(struct device *busdev);

/* Mark a QBUS interrupt vector as available */

void qbus_free_vector(struct device *busdev, unsigned int vector);


/* Wraps ioremap() so that device drivers don't have to know where
   the QBUS I/O space is located in physical memory */

void *qbus_ioremap(struct device *busdev, unsigned int bus_addr, unsigned int size);

/* Define this for symmetry */
#define qbus_iounmap(addr) iounmap(addr)


#endif /* __VAX_BUS_QBUS_H */

