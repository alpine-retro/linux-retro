/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Type definitions for the Xbox framebuffer ioctls.
 *
 * Derived from the xbox-linux 2.6.16 include/linux/xboxfbctl.h,
 * maintained by Oliver Schwartz.  The old header used C enums; keep
 * the same 32-bit ABI with fixed-width types.
 */
#ifndef _UAPI_LINUX_XBOXFBCTL_H
#define _UAPI_LINUX_XBOXFBCTL_H

#include <linux/types.h>
#include <linux/ioctl.h>

typedef __s32 xbox_tv_encoding;
typedef __s32 xbox_av_type;
typedef __s32 xbox_encoder_type;

#define TV_ENC_INVALID		(-1)
#define TV_ENC_NTSC		0
#define TV_ENC_NTSC60		1
#define TV_ENC_PALBDGHI		2
#define TV_ENC_PALN		3
#define TV_ENC_PALNC		4
#define TV_ENC_PALM		5
#define TV_ENC_PAL60		6

#define AV_INVALID		(-1)
#define AV_SCART_RGB		0
#define AV_SVIDEO		1
#define AV_VGA_SOG		2
#define AV_HDTV			3
#define AV_COMPOSITE		4
#define AV_VGA			5

#define ENCODER_CONEXANT	0
#define ENCODER_FOCUS		1
#define ENCODER_XCALIBUR	2

struct xbox_overscan {
	double hoc;
	double voc;
};

struct xboxfb_config {
	xbox_av_type av_type;
	xbox_encoder_type encoder_type;
};

#define FBIO_XBOX_GET_OVERSCAN	_IOR('x', 1, struct xbox_overscan)
/* in param: double hoc (0.0-0.2), double voc (0.0-0.2) */
#define FBIO_XBOX_SET_OVERSCAN	_IOW('x', 2, struct xbox_overscan)
#define FBIO_XBOX_GET_TV_ENCODING _IOR('x', 3, xbox_tv_encoding)
#define FBIO_XBOX_SET_TV_ENCODING _IOW('x', 4, xbox_tv_encoding)
#define FBIO_XBOX_GET_CONFIG	_IOR('x', 5, struct xboxfb_config)

#endif /* _UAPI_LINUX_XBOXFBCTL_H */
