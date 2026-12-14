/* -*- mode: c; c-basic-offset: 8 -*- */

/*
 * MCA bus support functions for the proc fs.
 *
 * NOTE: this code *requires* the legacy MCA api.
 *
 * Legacy API means the API that operates in terms of MCA slot number
 *
 * (C) 2002 James Bottomley <James.Bottomley@HansenPartnership.com>
 *
**-----------------------------------------------------------------------------
**
**  This program is free software; you can redistribute it and/or modify
**  it under the terms of the GNU General Public License as published by
**  the Free Software Foundation; either version 2 of the License, or
**  (at your option) any later version.
**
**  This program is distributed in the hope that it will be useful,
**  but WITHOUT ANY WARRANTY; without even the implied warranty of
**  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**  GNU General Public License for more details.
**
**  You should have received a copy of the GNU General Public License
**  along with this program; if not, write to the Free Software
**  Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
**
**-----------------------------------------------------------------------------
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/mca.h>

/* The proc callback of a driver is handed a plain buffer; the size limit
 * documented in Documentation/mca.txt is 3K, so leave some slack. */
#define MCA_PROC_BUF_SIZE	4096

static void mca_print_pos_regs(struct seq_file *m, struct mca_device *mca_dev)
{
	int j;

	for (j = 0; j < 8; j++)
		seq_printf(m, "%02x ", mca_dev ? mca_dev->pos[j] : 0xff);
	seq_printf(m, " %s\n", mca_dev ? mca_dev->name : "");
}

static int mca_pos_proc_show(struct seq_file *m, void *v)
{
	struct mca_device *mca_dev;
	int i;

	if (!MCA_bus)
		return 0;

	/* Format POS registers of eight MCA slots */

	for (i = 0; i < MCA_MAX_SLOT_NR; i++) {
		mca_dev = mca_find_device_by_slot(i);

		seq_printf(m, "Slot %d: ", i + 1);
		mca_print_pos_regs(m, mca_dev);
	}

	/* Format POS registers of integrated video subsystem */

	mca_dev = mca_find_device_by_slot(MCA_INTEGVIDEO);
	seq_puts(m, "Video : ");
	mca_print_pos_regs(m, mca_dev);

	/* Format POS registers of integrated SCSI subsystem */

	mca_dev = mca_find_device_by_slot(MCA_INTEGSCSI);
	seq_puts(m, "SCSI  : ");
	mca_print_pos_regs(m, mca_dev);

	/* Format POS registers of motherboard */

	mca_dev = mca_find_device_by_slot(MCA_MOTHERBOARD);
	seq_puts(m, "Planar: ");
	mca_print_pos_regs(m, mca_dev);

	return 0;
}

/*--------------------------------------------------------------------*/

static void mca_print_adapter(struct seq_file *m, struct mca_device *mca_dev)
{
	int slot = mca_dev->slot;
	int i;

	/* Print out the basic information */

	if (slot < MCA_MAX_SLOT_NR)
		seq_printf(m, "Slot: %d\n", slot + 1);
	else if (slot == MCA_INTEGSCSI)
		seq_puts(m, "Integrated SCSI Adapter\n");
	else if (slot == MCA_INTEGVIDEO)
		seq_puts(m, "Integrated Video Adapter\n");
	else if (slot == MCA_MOTHERBOARD)
		seq_puts(m, "Motherboard\n");

	if (mca_dev->name[0]) {
		/* Drivers might register a name without /proc handler... */

		seq_printf(m, "Adapter Name: %s\n", mca_dev->name);
	} else {
		seq_puts(m, "Adapter Name: Unknown\n");
	}

	seq_printf(m, "Id: %02x%02x\n", mca_dev->pos[1], mca_dev->pos[0]);
	seq_printf(m, "Enabled: %s\nPOS: ",
		   mca_device_status(mca_dev) == MCA_ADAPTER_NORMAL ?
			   "Yes" : "No");
	for (i = 0; i < 8; i++)
		seq_printf(m, "%02x ", mca_dev->pos[i]);
	seq_printf(m, "\nDriver Installed: %s\n",
		   mca_device_claimed(mca_dev) ? "Yes" : "No");
} /* mca_default_procfn() */

static int mca_machine_proc_show(struct seq_file *m, void *v)
{
	seq_printf(m, "Model Id: 0x%x\n", machine_id);
	seq_printf(m, "Submodel Id: 0x%x\n", machine_submodel_id);
	seq_printf(m, "BIOS Revision: 0x%x\n", BIOS_revision);

	return 0;
}

static int mca_adapter_proc_show(struct seq_file *m, void *v)
{
	struct mca_device *mca_dev = m->private;

	/* Get the standard info */

	mca_print_adapter(m, mca_dev);

	/* Do any device-specific processing, if there is any */

	if (mca_dev->procfn) {
		char *buf = kmalloc(MCA_PROC_BUF_SIZE, GFP_KERNEL);
		int len;

		if (!buf)
			return -ENOMEM;

		len = mca_dev->procfn(buf, mca_dev->slot, mca_dev->proc_dev);
		if (len > 0) {
			if (len > MCA_PROC_BUF_SIZE)
				len = MCA_PROC_BUF_SIZE;
			seq_write(m, buf, len);
		}
		kfree(buf);
	}

	return 0;
} /* mca_read_proc() */

/*--------------------------------------------------------------------*/

void __init mca_do_proc_init(void)
{
	int i;
	struct proc_dir_entry *proc_mca;
	struct mca_device *mca_dev;

	proc_mca = proc_mkdir("mca", NULL);
	if (!proc_mca)
		return;

	proc_create_single("pos", 0, proc_mca, mca_pos_proc_show);
	proc_create_single("machine", 0, proc_mca, mca_machine_proc_show);

	/* Initialize /proc/mca entries for existing adapters */

	for (i = 0; i < MCA_NUMADAPTERS; i++) {
		enum MCA_AdapterStatus status;

		mca_dev = mca_find_device_by_slot(i);
		if (!mca_dev)
			continue;

		mca_dev->procfn = NULL;

		if (i < MCA_MAX_SLOT_NR)
			sprintf(mca_dev->procname, "slot%d", i + 1);
		else if (i == MCA_INTEGVIDEO)
			sprintf(mca_dev->procname, "video");
		else if (i == MCA_INTEGSCSI)
			sprintf(mca_dev->procname, "scsi");
		else if (i == MCA_MOTHERBOARD)
			sprintf(mca_dev->procname, "planar");

		status = mca_device_status(mca_dev);
		if (status != MCA_ADAPTER_NORMAL &&
		    status != MCA_ADAPTER_DISABLED)
			continue;

		if (!proc_create_single_data(mca_dev->procname, 0, proc_mca,
					     mca_adapter_proc_show, mca_dev))
			pr_warn("MCA: failed to create /proc/mca/%s\n",
				mca_dev->procname);
	}

} /* mca_do_proc_init() */

/**
 *	mca_set_adapter_procfn - Set the /proc callback
 *	@slot: slot to configure
 *	@procfn: callback function to call for /proc
 *	@dev: device information passed to the callback
 *
 *	This sets up an information callback for /proc/mca/slot?.  The
 *	function is called with the buffer, slot, and device pointer (or
 *	some equally informative context information, or nothing, if you
 *	prefer), and is expected to put useful information into the
 *	buffer.  The adapter name, ID, and POS registers get printed
 *	before this is called though, so don't do it again.
 *
 *	This should be called with a %NULL @procfn when a module
 *	unregisters, thus preventing kernel crashes and other such
 *	nastiness.
 */

void mca_set_adapter_procfn(int slot, MCA_ProcFn procfn, void *proc_dev)
{
	struct mca_device *mca_dev = mca_find_device_by_slot(slot);

	if (!mca_dev)
		return;

	mca_dev->procfn = procfn;
	mca_dev->proc_dev = proc_dev;
}
EXPORT_SYMBOL(mca_set_adapter_procfn);
