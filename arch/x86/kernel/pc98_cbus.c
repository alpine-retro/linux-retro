// SPDX-License-Identifier: GPL-2.0
/*
 * Resource helpers for the sparse I/O windows of PC-98 C-Bus cards.
 *
 * A C-Bus card occupies a handful of scattered ports, so the usual
 * request_region(base, size) cannot describe it.  These helpers let a
 * driver list the offsets it uses, claim every run of adjacent ports,
 * and access the registers through the same table.
 */
#include <linux/bug.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/module.h>

#include <asm/pc98_cbus.h>

/* PC-98 decodes 16-bit port addresses. */
#define PC98_CBUS_IO_LIMIT	0x10000

struct pc98_cbus_run {
	u16 start;
	u16 len;
};

static const char pc98_cbus_default_name[] = "pc98-cbus";

static unsigned int pc98_cbus_port(const struct pc98_cbus_io *io,
				   unsigned int reg)
{
	if (WARN_ON_ONCE(reg >= io->nr_ports))
		return io->base;

	return io->base + io->offsets[reg];
}

u8 pc98_cbus_inb(const struct pc98_cbus_io *io, unsigned int reg)
{
	return inb(pc98_cbus_port(io, reg));
}
EXPORT_SYMBOL_GPL(pc98_cbus_inb);

u16 pc98_cbus_inw(const struct pc98_cbus_io *io, unsigned int reg)
{
	return inw(pc98_cbus_port(io, reg));
}
EXPORT_SYMBOL_GPL(pc98_cbus_inw);

void pc98_cbus_outb(const struct pc98_cbus_io *io, unsigned int reg, u8 value)
{
	outb(value, pc98_cbus_port(io, reg));
}
EXPORT_SYMBOL_GPL(pc98_cbus_outb);

void pc98_cbus_outw(const struct pc98_cbus_io *io, unsigned int reg, u16 value)
{
	outw(value, pc98_cbus_port(io, reg));
}
EXPORT_SYMBOL_GPL(pc98_cbus_outw);

/*
 * Sort the offsets, drop duplicates and fold everything that is
 * adjacent into runs.  Card windows have a few dozen ports at most, so
 * a plain insertion sort is plenty.
 */
static int pc98_cbus_collect_runs(const struct pc98_cbus_io *io,
				  struct pc98_cbus_run *runs)
{
	u16 sorted[PC98_CBUS_MAX_PORTS];
	unsigned int i, nr, nruns;

	if (!io->base || !io->offsets || !io->nr_ports ||
	    io->nr_ports > PC98_CBUS_MAX_PORTS)
		return -EINVAL;

	nr = 0;
	for (i = 0; i < io->nr_ports; i++) {
		unsigned int j;
		unsigned int offset = io->offsets[i];

		if (io->base + offset >= PC98_CBUS_IO_LIMIT)
			return -EINVAL;

		for (j = nr; j > 0 && sorted[j - 1] > offset; j--)
			sorted[j] = sorted[j - 1];
		sorted[j] = offset;
		nr++;
	}

	nruns = 0;
	i = 0;
	while (i < nr) {
		unsigned int start = sorted[i];
		unsigned int last = start;

		for (i++; i < nr; i++) {
			if (sorted[i] == last)
				continue;
			if (sorted[i] != last + 1)
				break;
			last++;
		}
		runs[nruns].start = start;
		runs[nruns].len = last - start + 1;
		nruns++;
	}

	return nruns;
}

int pc98_cbus_request_regions(const struct pc98_cbus_io *io, const char *name)
{
	struct pc98_cbus_run runs[PC98_CBUS_MAX_PORTS];
	unsigned int i, nruns;
	int ret;

	nruns = pc98_cbus_collect_runs(io, runs);
	if (nruns < 0)
		return nruns;

	if (!name)
		name = pc98_cbus_default_name;

	for (i = 0; i < nruns; i++) {
		if (!request_region(io->base + runs[i].start,
				    runs[i].len, name)) {
			ret = -EBUSY;
			while (i--)
				release_region(io->base + runs[i].start,
					       runs[i].len);
			return ret;
		}
	}

	return 0;
}
EXPORT_SYMBOL_GPL(pc98_cbus_request_regions);

void pc98_cbus_release_regions(const struct pc98_cbus_io *io)
{
	struct pc98_cbus_run runs[PC98_CBUS_MAX_PORTS];
	unsigned int i, nruns;

	nruns = pc98_cbus_collect_runs(io, runs);
	if (nruns < 0)
		return;

	for (i = 0; i < nruns; i++)
		release_region(io->base + runs[i].start, runs[i].len);
}
EXPORT_SYMBOL_GPL(pc98_cbus_release_regions);
