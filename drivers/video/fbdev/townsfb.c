// SPDX-License-Identifier: GPL-2.0-only
/*
 * linux/drivers/video/townsfb.c -- FM-TOWNS frame buffer device
 *
 * 1998/12/9 Shouhei Nishi
 *
 * based on
 *
 * linux/drivers/video/skeletonfb.c -- Skeleton for a frame buffer device
 *
 *  Created 28 Dec 1997 by Geert Uytterhoeven
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License.  See the file README.legal in the main directory of this archive
 * for more details.
 */
/* 複数画面モードおよび複数ビデオカード対応にするために変更すべき点をコメントにしておきます(西) */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/mm.h>
#include <linux/tty.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/init.h>
#include <linux/towns_fb.h>
#include <linux/spinlock.h>

#include <asm/io.h>

#define FM_FB_MAX_DEPTH 16

#define FM_REG_COLORS 256


struct townsfb_par {
    /*
     *  The hardware specific data in this structure uniquely defines a video
     *  mode.
     *
     *  If your hardware supports only one video mode, you can leave it empty.
     */
    /* 画面モードによって変化する値をいれる、例えばレジスターの値など */
    spinlock_t lock;
    int xoffset,yoffset;

    int xsize,ysize;
    unsigned long fbstart;
    int bpp;
};


    /*
     *  If your driver supports multiple boards, you should make these arrays,
     *  dynamically using framebuffer_alloc() and free them with
     *  framebuffer_release().
     */

/* 複数のグラフィックカードを管理するなら配列やリストにする必要がある。 */
static struct fb_info fb_info;

/* 複数のグラフィックカードを管理するならこれら3つはxxxfb_infoのメンバーにしたほうが良い */
static struct townsfb_par current_par = {
    .bpp =	16,
    .xsize =	512,
    .ysize =	480,
    .xoffset =	0,
    .yoffset =	0,
};

static void *fbmap;

static int bpp __initdata = 16;

/*
 * Here we define the default structs fb_fix_screeninfo and fb_var_screeninfo
 * if we don't use modedb. If we do use modedb see xxxfb_init how to use it
 * to get a fb_var_screeninfo. Otherwise define a default var as well. 
 */
static struct fb_fix_screeninfo townsfb_fix __initdata = {
    .id =		"FM-TOWNS", 
    .type =		FB_TYPE_PACKED_PIXELS,
    .visual =		FB_VISUAL_PSEUDOCOLOR,
    .xpanstep =		8,
    .ypanstep =		0,
    .ywrapstep =	1, 
    .mmio_start =	(unsigned long) NULL,
    .mmio_len =		0,
    .accel =		FB_ACCEL_NONE,
};

/*
static struct fb_var_screeninfo default_var;
*/

static int fm_memset = 0;

/* ------------------- chipset specific functions -------------------------- */

static unsigned long towns_fbstart(int _bpp)
{
    unsigned long fbstart;

    if (fm_memset) {
	switch (_bpp) {
	 case 16:
	 case 8:
	     fbstart = VRAM_BASE2;
	     break;
	 case 4:
	 default:
	     fbstart = VRAM_BASE2_L0;
	     break;
	}
    } else {
	switch (_bpp) {
	 case 16:
	 case 8:
	     fbstart = VRAM_BASE;
	     break;
	 case 4:
	 default:
	     fbstart = VRAM_BASE_L0;
	     break;
	}
    }

    return fbstart;
}

static void towns_set_fbstart_and_size(struct townsfb_par *par)
{
    par->fbstart = towns_fbstart(par->bpp);

    switch (par->bpp) {
     case 16:
	 par->xsize=512;
	 par->ysize=480;
	 break;
     case 8:
     case 4:
     default:
	 par->xsize=768;
	 par->ysize=512;
	 break;
    }
}

static void towns_change_fix(int _bpp, struct fb_info *info)
{
    /* bppからfixの変動部分を生成する */

    info->fix.smem_start= towns_fbstart(_bpp);
    switch (_bpp) {
     case 16:
	 info->fix.smem_len=512*1024;
	 info->fix.visual=FB_VISUAL_TRUECOLOR;
	 info->fix.line_length=1024;
	 break;
     case 8:
	 info->fix.smem_len=512*1024;
	 info->fix.visual=FB_VISUAL_PSEUDOCOLOR;
	 info->fix.line_length=1024;
	 break;

     case 4:
     default:
	 info->fix.smem_len=256*1024;
	 info->fix.visual=FB_VISUAL_PSEUDOCOLOR;
	 info->fix.line_length=512;
	 break;
    }
}

/**
 *      townsfb_check_var - Optional function. Validates a var passed in. 
 *      @var: frame buffer variable screen structure
 *      @info: frame buffer structure that represents a single frame buffer 
 *
 *	Checks to see if the hardware supports the state requested by
 *	var passed in. This function does not alter the hardware state!!! 
 *	This means the data stored in struct fb_info and struct towns_par do 
 *      not change. This includes the var inside of struct fb_info. 
 *	Do NOT change these. This function can be called on its own if we
 *	intent to only test a mode and not actually set it. The stuff in 
 *	modedb.c is a example of this. If the var passed in is slightly 
 *	off by what the hardware can support then we alter the var PASSED in
 *	to what we can do.
 *
 *      For values that are off, this function must round them _up_ to the
 *      next value that is supported by the hardware.  If the value is
 *      greater than the highest value supported by the hardware, then this
 *      function must return -EINVAL.
 *
 *      Exception to the above rule:  Some drivers have a fixed mode, ie,
 *      the hardware is already set at boot up, and cannot be changed.  In
 *      this case, it is more acceptable that this function just return
 *      a copy of the currently working var (info->var). Better is to not
 *      implement this function, as the upper layer will do the copying
 *      of the current var for you.
 *
 *      Note:  This is the only function where the contents of var can be
 *      freely adjusted after the driver has been registered. If you find
 *      that you have code outside of this function that alters the content
 *      of var, then you are doing something wrong.  Note also that the
 *      contents of info->var must be left untouched at all times after
 *      driver registration.
 *
 *	Returns negative errno on error, or zero on success.
 */
static int townsfb_check_var(struct fb_var_screeninfo *var, struct fb_info *info)
{
    int _bpp;

    if(var->bits_per_pixel>FM_FB_MAX_DEPTH) return -EINVAL;
    switch (var->bits_per_pixel) {
     case 1 ... 4:
	 _bpp = 4;
	 break;
     case 5 ... 8:
	 _bpp = 8;
	 break;
     case 9 ... 16:
	 _bpp = 16;
	 break;
     default:
	 return -EINVAL;
	 break;
    }
    switch (_bpp) {
     case 16:
	 if(var->xres_virtual>512) return -EINVAL;
	 break;
     default:
	 if(var->xres_virtual>1024) return -EINVAL;
	 break;
    }
    if(var->yres_virtual>512) return -EINVAL;
    if(((var->xoffset)%8)!=0 ||
       var->xoffset<0 ||
       var->xoffset+var->xres>var->xres_virtual) return -EINVAL;
    if(var->yoffset<0 || var->yoffset>=var->yres_virtual) return -EINVAL;

    return 0;	   	
}

/**
 *      townsfb_set_par - Optional function. Alters the hardware state.
 *      @info: frame buffer structure that represents a single frame buffer
 *
 *	Using the fb_var_screeninfo in fb_info we set the resolution of the
 *	this particular framebuffer. This function alters the par AND the
 *	fb_fix_screeninfo stored in fb_info. It doesn't not alter var in 
 *	fb_info since we are using that data. This means we depend on the
 *	data in var inside fb_info to be supported by the hardware. 
 *
 *      This function is also used to recover/restore the hardware to a
 *      known working state.
 *
 *	xxxfb_check_var is always called before xxxfb_set_par to ensure that
 *      the contents of var is always valid.
 *
 *	Again if you can't change the resolution you don't need this function.
 *
 *      However, even if your hardware does not support mode changing,
 *      a set_par might be needed to at least initialize the hardware to
 *      a known working state, especially if it came back from another
 *      process that also modifies the same hardware, such as X.
 *
 *      If this is the case, a combination such as the following should work:
 *
 *      static int xxxfb_check_var(struct fb_var_screeninfo *var,
 *                                struct fb_info *info)
 *      {
 *              *var = info->var;
 *              return 0;
 *      }
 *
 *      static int xxxfb_set_par(struct fb_info *info)
 *      {
 *              init your hardware here
 *      }
 *
 *	Returns negative errno on error, or zero on success.
 *
 */
/*
 * 1.towns_decode_var に相当 par と fix を変更する。
 * 2.towns_set_fbstart_and_size と towns_change_fix もやっとく
 * 3.その後 townsfb_set_par (ハードウェア設定の変更) も行う。
 */
static int townsfb_set_par(struct fb_info *info)
{
    struct townsfb_par *par = info->par;
    struct fb_var_screeninfo *var = &(info->var);
    int _bpp;
    static int init = 0;
    unsigned long flags;

    /*
     * var から par を作成する部分
     */
    switch (var->bits_per_pixel) {
     case 1 ... 4:
	 _bpp = 4;
	 break;
     case 5 ... 8:
	 _bpp = 8;
	 break;
     case 9 ... 16:
	 _bpp = 16;
	 break;
     default:
	 return -EINVAL;
	 break;
    }
    par->xoffset=var->xoffset;
    par->yoffset=var->yoffset;
    par->bpp = _bpp;

    /*
     * fix を変更する部分
     */
    towns_set_fbstart_and_size(par);
    towns_change_fix(par->bpp, info);

    spin_lock_irqsave(&par->lock, flags);
    /* parの値に従い画面モードを設定する */
    if (current_par.bpp != _bpp || !init) {
	init = 1;
	switch (_bpp) {
	 case 16:
	     townsfbres_set_regset(3);
	     break;
	 case 8:
	 case 4:
	 default:
	     townsfbres_set_regset(1);
	     break;
	}

	switch (_bpp) {
	 case 16:
	 case 8:
	     if((fbmap=ioremap(par->fbstart,VRAM_SIZE))==NULL) {
		 return -EINVAL;
	     }
	     break;
	 case 4:
	 default:
	     if((fbmap=ioremap(par->fbstart,VRAM_SIZE_L0))==NULL) {
		 return -EINVAL;
	     }
	     break;
	}

    }

    if(current_par.xoffset!=par->xoffset ||
       current_par.yoffset!=par->yoffset) {
	switch (_bpp) {
	 case 16:
	 case 8:
	     set_crtc(17,(par->xoffset+(par->yoffset)*1024)/8);
	     set_crtc(21,(par->xoffset+(par->yoffset)*1024)/8);
	     break;

	 case 4:
	 default:
	     set_crtc(17,(par->xoffset/2+par->yoffset*512)/4);
	     break;
	}
    }
    /* 現在の画面モードの保存 */
    current_par = *par;

    /*
     * この部分はVRAMの仮想アドレスを設定する部分だが、
     *この部分はfb_info,fb_par構造体の内容により変更する必要があるだろう
     */
    info->screen_base = fbmap;

    spin_unlock_irqrestore(&par->lock, flags);

    return 0;	
}

/*
 * (旧 towns_encode_var)
 * parからvarを生成する、parは変更してはいけない。
 */
static void towns_make_var_from_par(struct fb_var_screeninfo *var, struct townsfb_par *par)
{
        var->xres=par->xsize;
        var->yres=par->ysize;

	switch (par->bpp) {
	 case 16:
	     var->xres_virtual=512;
	     var->red.offset= 5;
	     var->green.offset= 10;
	     var->blue.offset= 0;
	     var->transp.offset=15;
	     var->red.length = var->green.length = var->blue.length = 5;
	     var->transp.length=1;
	     break;

	 case 8:
	 case 4:
	 default:
	     var->xres_virtual=1024;
	     var->red.offset=var->green.offset=var->blue.offset=var->transp.offset=0;
	     var->red.length=var->green.length=var->blue.length=var->transp.length=8;
	     break;
	}
        var->yres_virtual=512;
        var->xoffset=par->xoffset;
        var->yoffset=par->yoffset;
        var->bits_per_pixel=par->bpp;
        var->grayscale=0;
        var->red.msb_right=var->green.msb_right=var->blue.msb_right=var->transp.msb_right=0;
        var->nonstd=0;
	/* 正確な画面サイズが分からない場合のダミー値 */
        var->height=var->width=-1;
	var->accel_flags=FB_ACCEL_NONE;
	/* some dummy values for timing to make fbset happy */
	/* 同期信号(表示タイミング)関連のパラメータが正確に決定できない場合はこのようなルーチンでダミーの値を与えておく */
	var->pixclock=10000000/(var->xres)*1000/(var->yres);
	var->left_margin=((var->xres)/8)&0xf8;
        var->right_margin=32;
        var->upper_margin=16;
        var->lower_margin=4;
        var->hsync_len=((var->xres)/8)&0xf8;
        var->vsync_len=4;
	var->sync=0;
	var->vmode=FB_VMODE_NONINTERLACED | FB_VMODE_YWRAP;
}

/**
 *  	xxxfb_setcolreg - Optional function. Sets a color register.
 *      @regno: boolean, 0 copy local, 1 get_user() function
 *      @red: frame buffer colormap structure
 *	@green: The green value which can be up to 16 bits wide 
 *	@blue:  The blue value which can be up to 16 bits wide.
 *	@transp: If supported the alpha value which can be up to 16 bits wide.	
 *      @info: frame buffer info structure
 * 
 *  	Set a single color register. The values supplied have a 16 bit
 *  	magnitude which needs to be scaled in this function for the hardware. 
 *	Things to take into consideration are how many color registers, if
 *	any, are supported with the current color visual. With truecolor mode
 *	no color palettes are supported. Here a psuedo palette is created 
 *	which we store the value in pseudo_palette in struct fb_info. For
 *	pseudocolor mode we have a limited color palette. To deal with this
 *	we can program what color is displayed for a particular pixel value.
 *	DirectColor is similar in that we can program each color field. If
 *	we have a static colormap we don't need to implement this function. 
 * 
 *	Returns negative errno on error, or zero on success.
 */
static int towns_setcolreg(unsigned regno, unsigned red, unsigned green,
			   unsigned blue, unsigned transp, struct fb_info *info)
{
    struct townsfb_par *par = (struct townsfb_par *) info->par;
    unsigned long flags;

    /* 画面の色を設定 */

    if(regno<0 || regno>FM_REG_COLORS-1) {
	return -EINVAL;
    }

    if(regno==1) {
	switch (current_par.bpp){
	 case 16:
	     set_crtc(32, 0x0f);
	     set_crtc(33, 0x08);
	     break;
	 case 8:
	     set_crtc(32, 0x0a);
	     set_crtc(33, 0x18);
	     break;
	 case 4:
	 default:
	     set_crtc(33, 0x08);
	     break;
	}
    }

    spin_lock_irqsave(&par->lock,flags);
    outb_p(regno,CLUT_CODE) ;
    outb_p(red>>8,CLUT_RED) ;
    outb_p(green>>8,CLUT_GREEN) ;
    outb_p(blue>>8,CLUT_BLUE) ;
    spin_unlock_irqrestore(&par->lock,flags);

    /* grayscale works only partially under directcolor */
    if (info->var.grayscale) {
       /* grayscale = 0.30*R + 0.59*G + 0.11*B */
       red = green = blue = (red * 77 + green * 151 + blue * 28) >> 8;
    }

    /* Directcolor:
     *   var->{color}.offset contains start of bitfield
     *   var->{color}.length contains length of bitfield
     *   {hardwarespecific} contains width of DAC
     *   pseudo_palette[X] is programmed to (X << red.offset) |
     *                                      (X << green.offset) |
     *                                      (X << blue.offset)
     *   RAMDAC[X] is programmed to (red, green, blue)
     *   color depth = SUM(var->{color}.length)
     *
     * Pseudocolor:
     *    var->{color}.offset is 0
     *    var->{color}.length contains width of DAC or the number of unique
     *                        colors available (color depth)
     *    pseudo_palette is not used
     *    RAMDAC[X] is programmed to (red, green, blue)
     *    color depth = var->{color}.length
     *
     * Static pseudocolor:
     *    same as Pseudocolor, but the RAMDAC is not programmed (read-only)
     *
     * Mono01/Mono10:
     *    Has only 2 values, black on white or white on black (fg on bg),
     *    var->{color}.offset is 0
     *    white = (1 << var->{color}.length) - 1, black = 0
     *    pseudo_palette is not used
     *    RAMDAC does not exist
     *    color depth is always 2
     *
     * Truecolor:
     *    does not use RAMDAC (usually has 3 of them).
     *    var->{color}.offset contains start of bitfield
     *    var->{color}.length contains length of bitfield
     *    pseudo_palette is programmed to (red << red.offset) |
     *                                    (green << green.offset) |
     *                                    (blue << blue.offset) |
     *                                    (transp << transp.offset)
     *    RAMDAC does not exist
     *    color depth = SUM(var->{color}.length})
     *
     *  The color depth is used by fbcon for choosing the logo and also
     *  for color palette transformation if color depth < 4
     *
     *  As can be seen from the above, the field bits_per_pixel is _NOT_
     *  a criteria for describing the color visual.
     *
     *  A common mistake is assuming that bits_per_pixel <= 8 is pseudocolor,
     *  and higher than that, true/directcolor.  This is incorrect, one needs
     *  to look at the fix->visual.
     *
     *  Another common mistake is using bits_per_pixel to calculate the color
     *  depth.  The bits_per_pixel field does not directly translate to color
     *  depth. You have to compute for the color depth (using the color
     *  bitfields) and fix->visual as seen above.
     */

    /*
     * This is the point where the color is converted to something that
     * is acceptable by the hardware.
     */
#define CNVT_TOHW(val,width) ((((val)<<(width))+0x7FFF-(val))>>16)
    red = CNVT_TOHW(red, info->var.red.length);
    green = CNVT_TOHW(green, info->var.green.length);
    blue = CNVT_TOHW(blue, info->var.blue.length);
    transp = CNVT_TOHW(transp, info->var.transp.length);
#undef CNVT_TOHW
    /*
     * This is the point where the function feeds the color to the hardware
     * palette after converting the colors to something acceptable by
     * the hardware. Note, only FB_VISUAL_DIRECTCOLOR and
     * FB_VISUAL_PSEUDOCOLOR visuals need to write to the hardware palette.
     * If you have code that writes to the hardware CLUT, and it's not
     * any of the above visuals, then you are doing something wrong.
     */
#if 0
    if (info->fix.visual == FB_VISUAL_DIRECTCOLOR ||
	info->fix.visual == FB_VISUAL_TRUECOLOR)
	    write_{red|green|blue|transp}_to_clut();
#endif
    /* This is the point were you need to fill up the contents of
     * info->pseudo_palette. This structure is used _only_ by fbcon, thus
     * it only contains 16 entries to match the number of colors supported
     * by the console. The pseudo_palette is used only if the visual is
     * in directcolor or truecolor mode.  With other visuals, the
     * pseudo_palette is not used. (This might change in the future.)
     *
     * The contents of the pseudo_palette is in raw pixel format.  Ie, each
     * entry can be written directly to the framebuffer without any conversion.
     * The pseudo_palette is (void *).  However, if using the generic
     * drawing functions (cfb_imageblit, cfb_fillrect), the pseudo_palette
     * must be casted to (u32 *) _regardless_ of the bits per pixel. If the
     * driver is using its own drawing functions, then it can use whatever
     * size it wants.
     */
    if (info->fix.visual == FB_VISUAL_TRUECOLOR ||
	info->fix.visual == FB_VISUAL_DIRECTCOLOR) {
	    u32 v;

	    if (regno >= 16)
		    return -EINVAL;

	    v = (red << info->var.red.offset) |
		    (green << info->var.green.offset) |
		    (blue << info->var.blue.offset) |
		    (transp << info->var.transp.offset);

	    ((u32*)(info->pseudo_palette))[regno] = v;
    }

    /* ... */
    return 0;
}

/**
 *      towns_pan_display - NOT a required function. Pans the display.
 *      @var: frame buffer variable screen structure
 *      @info: frame buffer structure that represents a single frame buffer
 *
 *	Pan (or wrap, depending on the `vmode' field) the display using the
 *  	`xoffset' and `yoffset' fields of the `var' structure.
 *  	If the values don't fit, return -EINVAL.
 *
 *      Returns negative errno on error, or zero on success.
 *
 */
/*
 * varのxoffsetとyoffsetの値により画面の表示開始位置の変更だけを行う、
 * current_parの変更は行うこと
 */
static int towns_pan_display(struct fb_var_screeninfo *var,
			     struct fb_info *info)
{
    /*
     * If your hardware does not support panning, _do_ _not_ implement this
     * function. Creating a dummy function will just confuse user apps.
     */

    /*
     * Note that even if this function is fully functional, a setting of
     * 0 in both xpanstep and ypanstep means that this function will never
     * get called.
     */

    if(((var->xoffset)%8)!=0 ||
       var->xoffset<0 ||
       var->xoffset+var->xres>var->xres_virtual ||
       var->yoffset<0 ||
       var->yoffset>=var->yres_virtual)
	return -EINVAL;


    current_par.xoffset=var->xoffset;
    current_par.yoffset=var->yoffset;


    switch(current_par.bpp) {
     case 16:
	 set_crtc(17,(current_par.xoffset+(current_par.yoffset)*512)/4);
	 set_crtc(21,(current_par.xoffset+(current_par.yoffset)*512)/4);
	 break;
     case 8:
	 set_crtc(17,(current_par.xoffset+(current_par.yoffset)*1024)/8);
	 set_crtc(21,(current_par.xoffset+(current_par.yoffset)*1024)/8);
	 break;
     case 4:
     default:
	 set_crtc(17,(current_par.xoffset/2+current_par.yoffset*512)/4);
	 break;
    }

    info->var.xoffset = var->xoffset;
    info->var.yoffset = var->yoffset;
    if (var->vmode & FB_VMODE_YWRAP)
	info->var.vmode |= FB_VMODE_YWRAP;
    else
	info->var.vmode &= ~FB_VMODE_YWRAP;

    return 0;
}

static int townsfb_blank(int blank, struct fb_info *info)
{
    /*
     *      @blank_mode: the blank mode we want. 
     *      @info: frame buffer structure that represents a single frame buffer
     *
     *      Blank the screen if blank_mode != FB_BLANK_UNBLANK, else unblank.
     *      Return 0 if blanking succeeded, != 0 if un-/blanking failed due to
     *      e.g. a video mode which doesn't support it.
     *
     *      Implements VESA suspend and powerdown modes on hardware that supports
     *      disabling hsync/vsync:
     *
     *      FB_BLANK_NORMAL = display is blanked, syncs are on.
     *      FB_BLANK_HSYNC_SUSPEND = hsync off
     *      FB_BLANK_VSYNC_SUSPEND = vsync off
     *      FB_BLANK_POWERDOWN =  hsync and vsync off
     *
     *      If implementing this function, at least support FB_BLANK_UNBLANK.
     *      Return !0 for any modes that are unimplemented.
     */
    /* 画面のブランキングを行う */

    static int current_mode = 0;

    struct fb_cmap cmap;
    u16 black[16];

    switch (blank) {
    case FB_BLANK_UNBLANK:
	if (current_mode == 1) {
	    cmap = info->cmap;
	    fb_set_cmap(&cmap, info);
	} else {
	    if (current_par.bpp == 4)
		set_crtc(34, 0x0f);
	    else
		set_crtc(34, 0x0c);
	}
	break;
    case FB_BLANK_NORMAL:
	memset(black, 0, 16*sizeof(u16));
	cmap.red = black;
	cmap.green = black;
	cmap.blue = black;
	cmap.transp = NULL;
	cmap.start = 0;
	cmap.len = 16;
	fb_set_cmap(&cmap, info);
	break;
    case FB_BLANK_VSYNC_SUSPEND:
    case FB_BLANK_HSYNC_SUSPEND:
	return -1;
    case FB_BLANK_POWERDOWN:
    default:
	set_crtc(34, 0x00);
	break;
    }
    current_mode = blank;
    return 0;
}
/* ------------ Hardware Independent Functions ------------ */


/*
 *  Initialization
 */

static const struct fb_ops townsfb_ops;

#ifndef MODULE
static int __init townsfb_setup(char *options)
{
    /* Parse user speficied options (`video=townsfb:') */
    /* 画面モード設定オプションの解釈を行う"video=townsfb:"の後ろの部分のポインターが得られるはず */
    char * opt;

    if (!options || !*options)
	return 0;

    while ((opt = strsep(&options, ",")) != NULL) {
	if (!*opt) continue;
	if (!strncmp(opt, "bpp=",4))
	    bpp = simple_strtoul (opt+4, NULL, 0);
    }
    return 0;
}
#endif

static int __init townsfb_init(void)
{
#ifndef MODULE
    char *option = NULL;
#endif

    if (fb_modesetting_disabled("townsfb"))
	return -ENODEV;

#ifndef MODULE
    if (fb_get_options("townsfb", &option))
	return -ENODEV;
    townsfb_setup(option);
#endif

    /* まずグラフィックシステムの検出を行ってfb_infoの設定を行う */
    townsfbres_regist("fb");

    if ((inb(0x30) & 0x07) == 0x03){
	fm_memset = 1;
    } else {
	fm_memset = 0;
    }

    switch (bpp) {
     case 8:
	 current_par.bpp = 8;
	 current_par.xsize = 768;
	 current_par.ysize = 512;
	 break;
     case 4:
	 current_par.bpp = 4;
	 current_par.xsize = 768;
	 current_par.ysize = 512;
	 break;
     case 16:
     default:
	 current_par.bpp = 16;
	 current_par.xsize = 512;
	 current_par.ysize = 480;
	 break;
    }

    fb_info.fix = townsfb_fix;
    fb_info.fbops = &townsfb_ops;
    fb_info.pseudo_palette =
	(u16*) kzalloc(sizeof(u16)*FM_REG_COLORS, GFP_ATOMIC);

    fb_alloc_cmap(&fb_info.cmap, FM_REG_COLORS, 0);

    /* This should give a reasonable default video mode */
    /*
     * 1.initial の par から var を作成
     * 2.作った var から正式な par と ハードウェアの設定
     */
    towns_make_var_from_par(&fb_info.var, &current_par);
    fb_info.par =
	(struct townsfb_par *) kzalloc(sizeof(struct townsfb_par), GFP_ATOMIC);
    *((struct townsfb_par *) fb_info.par) = current_par;
    spin_lock_init(&((struct townsfb_par *)fb_info.par)->lock);
    townsfb_set_par(&fb_info);

    /* ここでパレットが初期化されるので、特に起動時のパレットを読み出す必要は無いと思う */
    if (register_framebuffer(&fb_info) < 0) {
	iounmap(fb_info.screen_base);
	return -EINVAL;
    }
    printk("fb%d: %s frame buffer device\n",
	   fb_info.node, fb_info.fix.id);

    return 0;
}


    /*
     *  Cleanup
     */

static void townsfb_cleanup(void)
{
    /*
     *  If your driver supports multiple boards, you should unregister and
     *  clean up all instances.
     */
	/* モジュールを取り外し可能にするならしっかり後始末をすること */

    unregister_framebuffer(&fb_info);
    fb_dealloc_cmap(&fb_info.cmap);
    townsfbres_unregist("fb");
    iounmap(fb_info.screen_base);
}


    /*
     *  Setup
     */

/* ------------------------------------------------------------------------- */


    /*
     *  Frame buffer operations
     */

static int townsfb_open(struct fb_info *info, int user)
{
    return 0;
}

static int townsfb_release(struct fb_info *info, int user)
{
    return 0;
}

static ssize_t townsfb_read(struct fb_info *info, char __user *buf,
			    size_t count, loff_t *ppos)
{
	unsigned long p = *ppos, total;
	ssize_t copied = 0;
	u8 *tmp;

	if (!info->screen_base)
		return -ENODEV;

	total = info->screen_size;
	if (!total)
		total = info->fix.smem_len;
	if (p >= total)
		return 0;
	if (count > total - p)
		count = total - p;

	tmp = kmalloc(PAGE_SIZE, GFP_KERNEL);
	if (!tmp)
		return -ENOMEM;

	while (count) {
		size_t c = count > PAGE_SIZE ? PAGE_SIZE : count;

		memcpy_fromio(tmp, info->screen_base + p, c);
		if (copy_to_user(buf, tmp, c)) {
			if (!copied)
				copied = -EFAULT;
			break;
		}
		p += c;
		buf += c;
		count -= c;
		copied += c;
	}
	kfree(tmp);
	if (copied > 0)
		*ppos = p;
	return copied;
}


static const struct fb_ops townsfb_ops = {
    .owner		= THIS_MODULE,
    .fb_open		= townsfb_open,
    .fb_release		= townsfb_release,
    .fb_check_var	= townsfb_check_var,
    .fb_set_par		= townsfb_set_par,
    .fb_setcolreg	= towns_setcolreg,
    .fb_pan_display	= towns_pan_display,
    .fb_blank		= townsfb_blank,
    .fb_read		= townsfb_read,
    .fb_fillrect	= cfb_fillrect,
    .fb_copyarea	= cfb_copyarea,
    .fb_imageblit	= cfb_imageblit,
};


/* ------------------------------------------------------------------------- */


    /*
     *  Modularization
     */

module_init(townsfb_init);
module_exit(townsfb_cleanup);

module_param(bpp, int, 0444);
MODULE_PARM_DESC(bpp, "bit per pixel");
MODULE_DESCRIPTION("FM-TOWNS frame buffer device");
MODULE_LICENSE("GPL");

/*
  その他、補足
  crtc関連の関数はtownsfbres.cに移した。
  二画面モードの扱いは工夫がいると思う、
  とりあえず無難な方法としては、XTOWNS(昔のバージョン?)見たいに二画面を連結して1024x1024の仮想画面が使えるようにするのがあると思う。 */
