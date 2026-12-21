// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Framebuffer for the LCD controller in the Toshiba TMPR3912/05 and
 * Philips PR31700, as used by the NetBSD hpcmips handhelds.
 *
 * Ported from drivers/video/tx3912fb.c (v2.6.22) by Harald Koerfgen
 * and Steven J. Hill.  Geometry now comes from platform data rather
 * than being hardcoded to 240x320x4.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/platform_device.h>
#include <linux/fb.h>
#include <linux/io.h>
#include <linux/platform_data/tx3912fb.h>

/* LCD controller registers (offsets from the MMIO window). */
#define TX3912_VIDCTRL1		0x028
#define TX3912_VIDCTRL3		0x030
#define TX3912_VIDCTRL4		0x034

#define VIDCTRL1_BITSEL_MASK	0x000000c0
#define VIDCTRL1_2BIT_GRAY	0x00000040
#define VIDCTRL1_4BIT_GRAY	0x00000080
#define VIDCTRL1_8BIT_COLOR	0x000000c0
#define VIDCTRL1_ENFREEZEFRAME	0x00000100
#define VIDCTRL1_DFMODE		0x00000008
#define VIDCTRL1_DISPON		0x00000002
#define VIDCTRL1_ENVID		0x00000001

#define TX3912_CLK_CTRL		0x1c0
#define TX3912_CLK_CTRL_ENVIDCLK 0x00040000

struct tx3912fb_info {
	struct fb_info *info;
	void __iomem *regs;
	void __iomem *vram;
	struct tx3912fb_pdata *pdata;
	u32 pseudo_palette[16];
};

static int tx3912fb_setcolreg(unsigned int regno, unsigned int red,
			      unsigned int green, unsigned int blue,
			      unsigned int transp, struct fb_info *info)
{
	struct tx3912fb_info *fb = info->par;

	if (regno >= 16 || !fb->pdata)
		return -EINVAL;
	if (info->var.bits_per_pixel == 8)
		fb->pseudo_palette[regno] = (red >> 8) | (green & 0xff00) |
					    ((blue & 0xff00) << 8);
	else
		fb->pseudo_palette[regno] = regno;
	return 0;
}

static int tx3912fb_set_par(struct fb_info *info)
{
	struct tx3912fb_info *fb = info->par;
	u32 ctrl1;

	/* Disable the video logic. */
	ctrl1 = readl(fb->regs + TX3912_VIDCTRL1);
	writel(ctrl1 & ~(VIDCTRL1_ENVID | VIDCTRL1_DISPON),
	       fb->regs + TX3912_VIDCTRL1);

	/* Set DMA start/end addresses (VRAM is physically contiguous). */
	writel(info->fix.smem_start, fb->regs + TX3912_VIDCTRL3);
	writel(info->fix.smem_start + info->fix.smem_len + 1,
	       fb->regs + TX3912_VIDCTRL4);

	/* Pixel depth. */
	ctrl1 = readl(fb->regs + TX3912_VIDCTRL1);
	ctrl1 &= ~VIDCTRL1_BITSEL_MASK;
	switch (info->var.bits_per_pixel) {
	case 1:
		/* Monochrome: BITSEL cleared. */
		info->fix.visual = FB_VISUAL_MONO10;
		break;
	case 2:
		ctrl1 |= VIDCTRL1_2BIT_GRAY;
		info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
		break;
	case 4:
		ctrl1 |= VIDCTRL1_4BIT_GRAY;
		info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
		break;
	case 8:
		ctrl1 |= VIDCTRL1_8BIT_COLOR;
		info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
		break;
	default:
		break;
	}
	writel(ctrl1, fb->regs + TX3912_VIDCTRL1);

	/* Enable the video clock and unfreeze the logic. */
	writel(readl(fb->regs + TX3912_CLK_CTRL) | TX3912_CLK_CTRL_ENVIDCLK,
	       fb->regs + TX3912_CLK_CTRL);
	ctrl1 = readl(fb->regs + TX3912_VIDCTRL1);
	ctrl1 &= ~(VIDCTRL1_ENFREEZEFRAME | VIDCTRL1_DFMODE);
	writel(ctrl1, fb->regs + TX3912_VIDCTRL1);
	writel(ctrl1 | VIDCTRL1_ENVID | VIDCTRL1_DISPON,
	       fb->regs + TX3912_VIDCTRL1);

	info->fix.line_length = (info->var.xres_virtual *
				 info->var.bits_per_pixel + 7) / 8;
	return 0;
}

static int tx3912fb_check_var(struct fb_var_screeninfo *var,
			      struct fb_info *info)
{
	struct tx3912fb_info *fb = info->par;

	if (var->bits_per_pixel != 1 && var->bits_per_pixel != 2 &&
	    var->bits_per_pixel != 4 && var->bits_per_pixel != 8)
		return -EINVAL;
	if (var->xres > fb->pdata->xres || var->yres > fb->pdata->yres)
		return -EINVAL;
	var->xres_virtual = var->xres;
	var->yres_virtual = var->yres;
	return 0;
}

static const struct fb_ops tx3912fb_ops = {
	.owner		= THIS_MODULE,
	.fb_set_par	= tx3912fb_set_par,
	.fb_check_var	= tx3912fb_check_var,
	.fb_setcolreg	= tx3912fb_setcolreg,
	.fb_fillrect	= cfb_fillrect,
	.fb_copyarea	= cfb_copyarea,
	.fb_imageblit	= cfb_imageblit,
};

static int tx3912fb_probe(struct platform_device *pdev)
{
	struct tx3912fb_pdata *pdata = dev_get_platdata(&pdev->dev);
	struct resource *regs_res, *vram_res;
	struct fb_info *info;
	struct tx3912fb_info *fb;
	int ret;

	if (!pdata)
		return -EINVAL;
	regs_res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	vram_res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (!regs_res || !vram_res)
		return -ENODEV;

	info = framebuffer_alloc(sizeof(*fb), &pdev->dev);
	if (!info)
		return -ENOMEM;
	fb = info->par;
	fb->info = info;
	fb->pdata = pdata;

	fb->regs = ioremap(regs_res->start, resource_size(regs_res));
	if (!fb->regs) {
		ret = -ENOMEM;
		goto err_free;
	}
	fb->vram = ioremap_wc(vram_res->start, resource_size(vram_res));
	if (!fb->vram) {
		ret = -ENOMEM;
		goto err_unmap_regs;
	}

	info->fbops = &tx3912fb_ops;
	info->pseudo_palette = fb->pseudo_palette;
	snprintf(info->fix.id, sizeof(info->fix.id), "tx3912fb");
	info->fix.type = FB_TYPE_PACKED_PIXELS;
	info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
	info->fix.accel = FB_ACCEL_NONE;
	info->fix.smem_start = vram_res->start;
	info->fix.smem_len = resource_size(vram_res);
	info->fix.xpanstep = 1;
	info->fix.ypanstep = 1;

	info->var.xres = pdata->xres;
	info->var.yres = pdata->yres;
	info->var.xres_virtual = pdata->xres;
	info->var.yres_virtual = pdata->yres;
	info->var.bits_per_pixel = pdata->bpp;
	info->var.pixclock = 20000;
	info->var.left_margin = 64;
	info->var.right_margin = 64;
	info->var.upper_margin = 32;
	info->var.lower_margin = 32;
	info->var.hsync_len = 64;
	info->var.vsync_len = 2;
	info->var.vmode = FB_VMODE_NONINTERLACED;

	ret = register_framebuffer(info);
	if (ret < 0)
		goto err_unmap_vram;
	platform_set_drvdata(pdev, fb);
	return 0;

err_unmap_vram:
	iounmap(fb->vram);
err_unmap_regs:
	iounmap(fb->regs);
err_free:
	framebuffer_release(info);
	return ret;
}

static void tx3912fb_remove(struct platform_device *pdev)
{
	struct tx3912fb_info *fb = platform_get_drvdata(pdev);

	unregister_framebuffer(fb->info);
	iounmap(fb->vram);
	iounmap(fb->regs);
	framebuffer_release(fb->info);
}

static struct platform_driver tx3912fb_driver = {
	.probe	= tx3912fb_probe,
	.remove	= tx3912fb_remove,
	.driver	= {
		.name	= "tx3912fb",
	},
};
module_platform_driver(tx3912fb_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("TMPR3912/PR31700 LCD framebuffer");
