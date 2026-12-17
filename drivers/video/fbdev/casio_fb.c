// SPDX-License-Identifier: GPL-2.0+
/*
 * Framebuffer driver for the Casio Cassiopeia A-50/A-51/A-55V 2bpp
 * greyscale LCD (FM-7403 ASIC), based on the sh3-emu A-51 board docs:
 * 128KB of video RAM at 0x08000000, 256 bytes per line.
 *
 * Hardware-unverified: the sh3-emu doc says 480x240 while the NetBSD
 * hpcsh table says 640x240; geometry comes from platform data.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/fb.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/platform_data/casio_fb.h>

struct casio_fb_info {
	struct fb_info *info;
	void __iomem *vram;
	struct casio_fb_pdata *pdata;
};

static int casio_fb_check_var(struct fb_var_screeninfo *var, struct fb_info *info)
{
	struct casio_fb_info *cfb = info->par;

	if (var->xres > cfb->pdata->xres || var->yres > cfb->pdata->yres)
		return -EINVAL;
	if (var->bits_per_pixel != 2)
		return -EINVAL;
	var->red.offset = var->green.offset = var->blue.offset = 0;
	var->red.length = var->green.length = var->blue.length = 2;
	var->transp.offset = var->transp.length = 0;
	return 0;
}

static int casio_fb_blank(int blank, struct fb_info *info)
{
	struct casio_fb_info *cfb = info->par;

	if (cfb->pdata->backlight)
		cfb->pdata->backlight(!blank);
	return 0;
}

static const struct fb_ops casio_fb_ops = {
	.owner		= THIS_MODULE,
	__FB_DEFAULT_IOMEM_OPS_RDWR,
	.fb_check_var	= casio_fb_check_var,
	.fb_blank	= casio_fb_blank,
	.fb_fillrect	= cfb_fillrect,
	.fb_copyarea	= cfb_copyarea,
	.fb_imageblit	= cfb_imageblit,
	__FB_DEFAULT_IOMEM_OPS_MMAP,
};

static int casio_fb_probe(struct platform_device *pdev)
{
	struct casio_fb_pdata *pdata = dev_get_platdata(&pdev->dev);
	struct casio_fb_info *cfb;
	struct fb_info *info;
	int ret;

	if (!pdata)
		return -EINVAL;

	cfb = devm_kzalloc(&pdev->dev, sizeof(*cfb), GFP_KERNEL);
	if (!cfb)
		return -ENOMEM;

	cfb->vram = devm_ioremap(&pdev->dev, pdata->phys, pdata->vram_size);
	if (!cfb->vram)
		return -ENOMEM;
	cfb->pdata = pdata;

	info = framebuffer_alloc(0, &pdev->dev);
	if (!info)
		return -ENOMEM;

	info->fbops = &casio_fb_ops;
	info->par = cfb;
	info->screen_base = (char __iomem *)cfb->vram;
	info->screen_size = pdata->vram_size;

	snprintf(info->fix.id, sizeof(info->fix.id), "casio-fb");
	info->fix.type = FB_TYPE_PACKED_PIXELS;
	info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
	info->fix.smem_start = pdata->phys;
	info->fix.smem_len = pdata->vram_size;
	info->fix.line_length = pdata->stride;
	info->fix.accel = FB_ACCEL_NONE;

	info->var.xres = info->var.xres_virtual = pdata->xres;
	info->var.yres = info->var.yres_virtual = pdata->yres;
	info->var.bits_per_pixel = 2;
	info->var.grayscale = 1;
	info->var.pixclock = 0;
	info->var.xoffset = info->var.yoffset = 0;

	ret = fb_alloc_cmap(&info->cmap, 4, 0);
	if (ret)
		goto err_fb;

	/* Four-step greyscale ramp */
	info->cmap.red[0] = info->cmap.green[0] = info->cmap.blue[0] = 0x00;
	info->cmap.red[1] = info->cmap.green[1] = info->cmap.blue[1] = 0x55;
	info->cmap.red[2] = info->cmap.green[2] = info->cmap.blue[2] = 0xaa;
	info->cmap.red[3] = info->cmap.green[3] = info->cmap.blue[3] = 0xff;

	ret = register_framebuffer(info);
	if (ret)
		goto err_cmap;

	cfb->info = info;
	platform_set_drvdata(pdev, cfb);
	dev_info(&pdev->dev, "Cassiopeia framebuffer %ux%ux2 at 0x%08lx\n",
		 pdata->xres, pdata->yres, pdata->phys);
	return 0;

err_cmap:
	fb_dealloc_cmap(&info->cmap);
err_fb:
	framebuffer_release(info);
	return ret;
}

static void casio_fb_remove(struct platform_device *pdev)
{
	struct casio_fb_info *cfb = platform_get_drvdata(pdev);

	unregister_framebuffer(cfb->info);
	fb_dealloc_cmap(&cfb->info->cmap);
	framebuffer_release(cfb->info);
}

static struct platform_driver casio_fb_driver = {
	.driver		= { .name = "casio-fb" },
	.probe		= casio_fb_probe,
	.remove_new	= casio_fb_remove,
};
module_platform_driver(casio_fb_driver);

MODULE_AUTHOR("sh3-emu hardware docs; port by CodeBuddy");
MODULE_DESCRIPTION("Casio Cassiopeia A-50/A-51/A-55V 2bpp framebuffer");
MODULE_LICENSE("GPL");
