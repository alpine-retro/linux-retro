// SPDX-License-Identifier: GPL-2.0
/*
 * Battery backed up RAM.
 *
 * The system support chip of these machines holds a few bytes of RAM
 * behind a battery, so that a console setting or a boot device survives a
 * power cycle.  On the MicroVAX II each byte sits in the low half of its
 * own word, and the first fourteen of them are not RAM at all but the
 * registers of the time of day chip that shares the block, which is why
 * this driver starts after them.
 *
 * The RAM is exposed as a character device that reads and writes it in
 * place.  Nothing here interprets the contents.
 */

#include <linux/fs.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/uaccess.h>

#include <asm/ioprobe.h>

struct nvram_layout {
	unsigned long	phys;
	unsigned int	size;		/* bytes in the block */
	unsigned int	skip;		/* bytes that belong to something else */
	unsigned int	stride;		/* 2: a byte per word, 4: plain longwords */
	const char	*name;
};

/*
 * The MicroVAX II keeps its RAM in the same block as the watch chip; the
 * CVAX machines have a kilobyte of their own in the SSC.  Both are tried in
 * turn, and an address that nothing answers raises a machine check which
 * the probe helpers turn into a plain "not there".
 */
static const struct nvram_layout nvram_layouts[] = {
	{ 0x200b8000, 64, 14, 2, "KA630" },
	{ 0x20140400, 1024, 0, 4, "SSC" },
};

static struct nvram {
	void __iomem		*base;
	const struct nvram_layout *layout;
	unsigned int		size;
	struct miscdevice	misc;
} nvram;

static u8 nvram_read_byte(unsigned int off)
{
	unsigned int o = off + nvram.layout->skip;

	if (nvram.layout->stride == 2)
		return *(volatile u16 *)(nvram.base + o * 2) & 0xff;

	return *(volatile u32 *)(nvram.base + (o & ~3)) >> ((o & 3) * 8);
}

static void nvram_write_byte(unsigned int off, u8 value)
{
	unsigned int o = off + nvram.layout->skip;

	if (nvram.layout->stride == 2) {
		*(volatile u16 *)(nvram.base + o * 2) = value;
		return;
	}

	{
		void __iomem *reg = nvram.base + (o & ~3);
		u32 word = *(volatile u32 *)reg;
		unsigned int shift = (o & 3) * 8;

		word &= ~(0xff << shift);
		word |= value << shift;
		*(volatile u32 *)reg = word;
	}
}

static ssize_t nvram_read_file(struct file *file, char __user *buf,
			       size_t count, loff_t *ppos)
{
	unsigned int off = *ppos;
	unsigned char tmp[64];
	unsigned int n, i;

	if (off >= nvram.size)
		return 0;

	n = min_t(size_t, count, nvram.size - off);
	n = min_t(unsigned int, n, sizeof(tmp));

	for (i = 0; i < n; i++)
		tmp[i] = nvram_read_byte(off + i);

	if (copy_to_user(buf, tmp, n))
		return -EFAULT;

	*ppos += n;

	return n;
}

static ssize_t nvram_write_file(struct file *file, const char __user *buf,
				size_t count, loff_t *ppos)
{
	unsigned int off = *ppos;
	unsigned char tmp[64];
	unsigned int n, i;

	if (off >= nvram.size)
		return -ENOSPC;

	n = min_t(size_t, count, nvram.size - off);
	n = min_t(unsigned int, n, sizeof(tmp));

	if (copy_from_user(tmp, buf, n))
		return -EFAULT;

	for (i = 0; i < n; i++)
		nvram_write_byte(off + i, tmp[i]);

	*ppos += n;

	return n;
}

static const struct file_operations nvram_fops = {
	.owner		= THIS_MODULE,
	.read		= nvram_read_file,
	.write		= nvram_write_file,
	.llseek		= default_llseek,
};

static int __init nvram_init(void)
{
	const struct nvram_layout *layout;
	unsigned int i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(nvram_layouts); i++) {
		layout = &nvram_layouts[i];

		nvram.base = ioremap(layout->phys, layout->size);
		if (nvram.base == NULL)
			return -ENOMEM;

		if (iospace_probel(nvram.base))
			break;

		iounmap(nvram.base);
		nvram.base = NULL;
	}

	if (nvram.base == NULL)
		return -ENODEV;

	nvram.layout = layout;
	nvram.size = layout->size - layout->skip;

	pr_info("nvram: %u bytes at 0x%08lx (%s), first byte %02x\n",
		nvram.size, layout->phys, layout->name, nvram_read_byte(0));

	nvram.misc.minor = MISC_DYNAMIC_MINOR;
	nvram.misc.name = "nvram";
	nvram.misc.fops = &nvram_fops;

	ret = misc_register(&nvram.misc);
	if (ret) {
		pr_err("nvram: cannot register the device\n");
		iounmap(nvram.base);
		return ret;
	}

	return 0;
}

device_initcall(nvram_init);

MODULE_AUTHOR("Mistral Vibe");
MODULE_DESCRIPTION("Battery backed up RAM");
MODULE_LICENSE("GPL");
