# $Id$
# Copyright KPH, 2000
# Select the correct machine vector for our CPU

#include <asm/mtpr.h>     /* Processor register definitions */
#include <asm/mv.h>       /* machine vector definitions */
#include <asm/vaxcpu.h>   /* CPU type definitions */

cpu_sid:	.long 0
cpu_family:	.long 0
cpu_sidex:	.long 0   /* System ID extension - from ROM */

.section .vaxboot
.globl identify_cpu
identify_cpu:

# First get SID processor register.  VARM says all CPUs must implement this
    mfpr $PR_SID, cpu_sid

# Cpu type is high byte of SID, remainder is cpu-specific
    extv $VAX_SID_FAMILY_SHIFT, $VAX_SID_FAMILY_SIZE, cpu_sid, cpu_family

    caseb cpu_family, $VAX_780, $VAX_SOC-VAX_780
1:
    .word vax_780 - 1b
    .word vax_750 - 1b
    .word vax_730 - 1b
    .word vax_8600 - 1b
    .word unknown_cpu_family - 1b
    .word unknown_cpu_family - 1b
    .word vax_uvax1 - 1b
    .word vax_uvax2 - 1b
    .word unknown_cpu_family - 1b
    .word vax_cvax - 1b
    .word vax_rigel - 1b
    .word unknown_cpu_family - 1b
    .word unknown_cpu_family - 1b
    .word unknown_cpu_family - 1b
    .word unknown_cpu_family - 1b
    .word unknown_cpu_family - 1b
    .word unknown_cpu_family - 1b
    .word vax_mariah - 1b
    .word vax_nvax - 1b
    .word vax_soc - 1b

# Make this global so that it shows up in map file.  Type E/I PR$_SID
# at console to get SID register value and report to 
# linux-vax@mithra.physics.montana.edu
.globl unknown_cpu_family
unknown_cpu_family:
    halt
    nop

vax_780:
vax_750:
vax_730:
vax_8600:
vax_uvax1:
    /* Fall through to unsupported_cpu_family */

# Type E/I PR$_SID at console to get SID register value and report to 
# linux-vax@mithra.physics.montana.edu
.globl unsupported_cpu_family
unsupported_cpu_family:
    halt
    nop

/***************************************************************************/
/* CVAX support */

vax_cvax:
    movl *CVAX_SIDEX_ADDR, cpu_sidex

# Is this a Q22-bus machine or a VAXstation 3100 series?
    extv $CVAX_SIDEX_TYPE_SHIFT, $CVAX_SIDEX_TYPE_SIZE, cpu_sidex, r0

    cmpl $CVAX_SIDEX_TYPE_Q22, r0
    beql cvax_q22

    cmpl $CVAX_SIDEX_TYPE_VS3100, r0
    beql cvax_vs3100

# Type E/P/L 20040004 at console to get SIDEX value and report to 
# linux-vax@mithra.physics.montana.edu
.globl unsupported_cvax
unsupported_cvax:
    halt
    nop

cvax_q22:
# There are 3 different Q22 CVAX implementations, we only support 
# the KA650 at the moment
    extv $CVAX_Q22_SUBTYPE_SHIFT, $CVAX_Q22_SUBTYPE_SIZE, cpu_sidex, r0

    cmpl $CVAX_Q22_SUBTYPE_KA640, r0
    beql cvax_q22_ka640

    cmpl $CVAX_Q22_SUBTYPE_KA650, r0
    beql cvax_q22_ka650

    cmpl $CVAX_Q22_SUBTYPE_KA655, r0
    beql cvax_q22_ka655

# Type E/P/L 20040004 at console to get SIDEX value and report to 
# linux-vax@mithra.physics.montana.edu
.globl unsupported_cvax_q22
unsupported_cvax_q22:
    halt
    nop

cvax_q22_ka640:
    moval mv_ka640, mv
    rsb

cvax_q22_ka650:
    moval mv_ka650, mv
    rsb

cvax_q22_ka655:
    moval mv_ka650, mv
    rsb


cvax_vs3100:
# I don't know how to interpret the SIDEX for this case, so let's just
# barge ahead and assume KA42
    moval mv_ka42, mv
    rsb

/***************************************************************************/
/* RIGEL support */

vax_rigel:
# Do not know how to interpret the SID or SIDEX for RIGEL-based machines,
# so we just assume KA43 (VAXstation 3100 m76)
    moval mv_ka43, mv
    rsb

/***************************************************************************/
/* MicroVAX II support */

vax_uvax2:
# Extract subtype from SID
    extv $UVAX2_SID_SUBTYPE_SHIFT, $UVAX2_SID_SUBTYPE_SIZE, cpu_sid, r0

    cmpl $UVAX2_SID_SUBTYPE_KA630, r0
    beql uvax2_ka630

    cmpl $UVAX2_SID_SUBTYPE_KA410, r0
    beql uvax2_ka410

    cmpl $UVAX2_SID_SUBTYPE_CHARON, r0
    beql uvax2_ka630

# Type E/I PR$_SID at console to get SID register value and report to 
# linux-vax@mithra.physics.montana.edu
.globl unsupported_uvax2
unsupported_uvax2:
    halt
    nop

uvax2_ka630:
    moval mv_ka630, mv
    rsb

uvax2_ka410:
    moval mv_ka410, mv
    rsb


/***************************************************************************/
/* SOC support */

vax_soc:
#specific check for value of sid for VXT2000
    extv $SOC_SIDEX_TYPE_SHIFT, $SOC_SIDEX_TYPE_SIZE, cpu_sid, r0
    cmpl $SOC_SIDEX_TYPE_VXT, r0
    beql soc_vxt
	
# Extract subtype from SID
    extv $SOC_Q22_SUBTYPE_SHIFT, $SOC_Q22_SUBTYPE_SIZE, cpu_sid, r0

    cmpl $SOC_Q22_SUBTYPE_KA660, r0
    beql soc_ka660

# Type E/I PR$_SID at console to get SID register value and report to
# linux-vax@mithra.physics.montana.edu
.globl unsupported_soc
unsupported_soc:
    halt
    nop

soc_ka660:
    moval mv_ka660, mv
    rsb

soc_vxt:
    moval mv_vxt, mv
    rsb

/***************************************************************************/
/* MARIAH support */

vax_mariah:
# Do not know how to interpret the SID or SIDEX for MARIAH-based machines,
# so we just assume KA46 (VAXstation 4000/60)
    moval mv_ka46, mv
    rsb

/***************************************************************************/
/* MARIAH support */

vax_nvax:
# Do not know how to interpret the SID or SIDEX for NVAX-based machines,
# so we just assume KA55 (MicroVAX 3100m85)
    moval mv_ka55, mv
    rsb


