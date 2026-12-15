#if 0
#include <asm/asm-offsets.h>
#include <asm/ppc_asm.h>
#endif
#include "ppc_asm.h"
#if 0
//#include <asm/processor.h>
//#include <asm/cache.h>
//#include <asm/mmu.h>

//#include "boot.h"
#endif
#include "appleboot-boot.h"
#include "appleboot-reg.h"

#define _GLOBAL(name) \
	.type name,@function; \
	.globl name; \
name:

/*
 * Apple's AV cards don't work well with PPC 601.  Sadly, those
 * cards do not know how to deal with the address only interaction
 * asserted by 601 via r0.
 */
#if 1
#define __sync		\
	li	r0,0;	\
	cmpwi	r0,0;	\
	bne+	0f;	\
	sync;		\
0:
#else
#define __sync sync
#endif

/*
 * We enter here from Apple MkLinux Booter with MMU on.
 * r3 = mem_size (size of first contiguous RAM bank)
 * r4 = pointer to struct boot_args (MkLinux boot arguments)
 * At lease, mem_size is mapped 1-1.  Presumably, VRAM and IO
 * areas are also mapped 1-1.
 *
 * Apple booter loads text section to 0x200000 and data section
 * to 0x400000.  Kernel zimage is attached at the end of text
 * section, and ramdisk (if any) is attached at the end of data
 * section after Apple booter info struct.
 *
 * First, we put the machine in some known state (MMU off, all
 * TLBs/BATs invalidated, and do minimum MMU setup for frame
 * buffer).  Then, after decompressing kernel image and
 * attaching BootX compatible boot infos and ramdisk to it, we
 * relocate ourselves to somewhere (usually below 2MB) so as to
 * make room for kernel image.
 */

	.text

#if 1
_GLOBAL(start)
#else
_GLOBAL(_zimage_start)
#endif
	mr	r31,r3		/* save args */
	mr	r30,r4

	/*
	 * Do a minimal setup for calling C routines
	 * (clear BSS and set up stack and sdata)
	 */
#if 0
	lis	r3,edata@ha
	addi	r3,r3,edata@l
#else
	lis	r3,__bss_start@ha
	addi	r3,r3,__bss_start@l
#endif
	lis	r4,_end@ha
	addi	r4,r4,_end@l
	subi	r3,r3,4
	subi	r4,r4,4
	li	r0,0
1:	stwu	r0,4(r3)
	cmp	0,r3,r4
	bne	1b

#if 0
	lis	r1,BOOT_STACK@ha	/* set boot time stack */
	addi	r1,r1,BOOT_STACK@l
#else
	lis	r1,bootstack@ha	/* set boot time stack */
	addi	r1,r1,bootstack@l
#endif
	addi	r1,r1,4096*2-256
	clrrwi	r1,r1,4			/* Mask pointer to 16-byte boundary */

#if 1
	lis	r13,_SDA_BASE_@ha
	addi	r13,r13,_SDA_BASE_@l
	lis	r2,_SDA2_BASE_@ha
	addi	r2,r2,_SDA2_BASE_@l
#else
	lis	r13,_sdata@ha
	addi	r13,r13,_sdata@l
	lis	r2,_sdata2@ha
	addi	r2,r2,_sdata2@l
#endif

	/* initilize BootX boot_infos */
	mr	r4,r30
	mr	r3,r31
	bl	init_args

	/* turn MMU off */
	bl	mmu_off

	/* flush TLBs and caches */
	bl	flush_tlb
	bl	init_cache

	/* invalidate BATs and seg regs */
	bl	reset_segs
	bl	inval_BATs

	/* load the SDR1 reg for dummy hash table */
	lis	r6,_SDR1@ha
	lwz	r6,_SDR1@l(r6)
	mtspr	SPRN_SDR1,r6

	/* setup bat0/1/2/3 for code, io, and fb - this must be the last */
	bl	mmu_init

	/* ready for mmu */
	bl	mmu_on

	/* do the rest of set up (unpacking zimage etc) */
	bl	setup_misc

	/* mmu off again */
	bl	mmu_off

	/* relocate ourselves to somewhere we know to be free */
	lis	r2,code_size@ha		/* size of relevant code */
	lwz	r5,code_size@l(r2)
	lis	r4,TEXT_BASE@ha		/* loaded at 0x200000 */
	addi	r4,r4,TEXT_BASE@l
	lis	r2,code_reloc@ha	/* move to code_reloc */
	lwz	r3,code_reloc@l(r2)
	li	r6,0
	bl	copy_and_flush

	lis	r2,code_restart@ha
	lwz	r3,code_restart@l(r2)
	mtspr	SPRN_SRR0,r3
	mfspr	r9,SPRN_PVR
	rlwinm	r9,r9,16,16,31
	cmplwi	r9,1			/* check for 601 */
	beq	1f
#if 1
	mfspr	r9,SPRN_HID0
	ori	r7,r9,HID0_ICFI|HID0_DCI
	sync
	isync
	mtspr	SPRN_HID0,r7
	sync
	isync
	mtspr	SPRN_HID0,r9
#else
	mfspr	r9,SPRN_HID0			/* flush cache */
	li	r10,HID0_ICE|HID0_DCE|0xffff0000
	ori	r11,r9,HID0_ICE|HID0_ICFI
	andc	r9,r9,r10
	sync
	isync
	mtspr	SPRN_HID0,r11
	sync
	isync
	mtspr	SPRN_HID0,r9
#endif
	sync
	isync
1:	mfmsr	r9
	mtspr	SPRN_SRR1,r9
	__sync
	rfi

	/* save some infos from .data secion, and, then, */
	/* blow it away to load the kernel at LOAD_OFFSET */

_GLOBAL(_restart)
	lis	r2,kernel_stack@ha	/* set up stack pointer */
	lwz	r1,kernel_stack@l(r2)
	lis	r2,boot_infos_loc@ha	/* save boot_infos location */
	lwz	r7,boot_infos_loc@l(r2)

	/* now copy kernel image to LOAD_OFFSET */
	lis	r2,kernel_src@ha	/* set src addr */
	lwz	r4,kernel_src@l(r2)
	lis	r2,kernel_size@ha	/* fetch kernel size */
	lwz	r5,kernel_size@l(r2)
	lis	r3,LOAD_OFFSET@h	/* set dest addr */
	li	r6,0
	bl	copy_and_flush

	/* turn mmu back on */
	bl	mmu_on

	/* set up regs for pseudo BootX booting */
	li	r0,0
	li	r2,1
#if 0
	lis	r3,APPLE_BOOTER_SIGS@ha
	addi	r3,r3,APPLE_BOOTER_SIGS@l
#else
	lis	r3,BOOTX_SIGS@ha
	addi	r3,r3,BOOTX_SIGS@l
#endif
	mr	r4,r7
	li	r5,0

	/* now, just jump to kernel entry */
	lis	r7,LOAD_OFFSET@ha
	addi	r7,r7,LOAD_OFFSET@l
	mtspr	SPRN_SRR0,r7
	mfspr	r9,SPRN_PVR
	rlwinm	r9,r9,16,16,31
	cmplwi	r9,1			/* check for 601 */
	beq	1f
#if 1
	mfspr	r9,SPRN_HID0
	ori	r7,r9,HID0_ICFI|HID0_DCI
	sync
	isync
	mtspr	SPRN_HID0,r7
	sync
	isync
	mtspr	SPRN_HID0,r9
#else
	mfspr	r9,SPRN_HID0			/* flush cache */
	li	r10,HID0_ICE|HID0_DCE|0xffff0000
	ori	r11,r9,HID0_ICE|HID0_ICFI
	andc	r9,r9,r10
	sync
	isync
	mtspr	SPRN_HID0,r11
	sync
	isync
	mtspr	SPRN_HID0,r9
#endif
	sync
	isync
1:	mfmsr	r9
	mtspr	SPRN_SRR1,r9
	__sync
	rfi

mmu_on:
	mfmsr	r3
	ori	r3,r3,MSR_IR|MSR_DR|MSR_IP
	mflr	r11
	xori	r3,r3,MSR_IP
	mtsrr0	r11
	mtsrr1	r3
	rfi
	.fill	32

mmu_off:
	mfmsr	r3
	ori	r3,r3,MSR_IR|MSR_DR|MSR_IP
	mflr	r11
	xori	r3,r3,MSR_IR|MSR_DR|MSR_IP
	mtsrr0	r11
	mtsrr1	r3
	rfi
	.fill	32

/*
 * (from arch/ppc/kernel/head.S)
 * Copy routine used to copy the kernel to start at physical address 0
 * and flush and invalidate the caches as needed.
 * r3 = dest addr, r4 = source addr, r5 = copy limit, r6 = start offset
 * on exit, r3, r4, r5 are unchanged, r6 is updated to be >= r5.
 */
copy_and_flush:
	addi	r5,r5,-4
	addi	r6,r6,-4
4:	li	r0,8
	mtctr	r0
3:	addi	r6,r6,4			/* copy a cache line */
	lwzx	r0,r6,r4
	stwx	r0,r6,r3
	bdnz	3b
	dcbst	r6,r3			/* write it to memory */
	__sync
	icbi	r6,r3			/* flush the icache line */
	cmplw	0,r6,r5
	blt	4b
	__sync
	isync
	addi	r5,r5,4
	addi	r6,r6,4
	blr


/*
 * Flush TLBs
 */
flush_tlb:
	lis	r3,0x40
1:	addic.  r3,r3,-0x1000
	tlbie	r3
	blt	1b
	__sync
	blr


/*
 * Invalidate all BATs
 */
inval_BATs:
	li	r3,0
	mfspr	r4,SPRN_PVR
	rlwinm	r4,r4,16,16,31
	cmplwi	r4,1
	beq	1f
	mtspr	SPRN_DBAT0U,r3
	mtspr	SPRN_DBAT1U,r3
	mtspr	SPRN_DBAT2U,r3
	mtspr	SPRN_DBAT3U,r3
	mtspr	SPRN_DBAT0L,r3
	mtspr	SPRN_DBAT1L,r3
	mtspr	SPRN_DBAT2L,r3
	mtspr	SPRN_DBAT3L,r3

1:	mtspr	SPRN_IBAT0U,r3
	mtspr	SPRN_IBAT1U,r3
	mtspr	SPRN_IBAT2U,r3
	mtspr	SPRN_IBAT3U,r3
	mtspr	SPRN_IBAT0L,r3
	mtspr	SPRN_IBAT1L,r3
	mtspr	SPRN_IBAT2L,r3
	mtspr	SPRN_IBAT3L,r3
	blr


/*
 * Resets the segment registers to a known state
 */
reset_segs:
	li	r0,16		/* load up segment register values */
	mtctr	r0		/* for context 0 */
	lis	r3,0x2000	/* Ku = 1, VSID = 0 */
	li	r4,0
1:	mtsrin	r3,r4
	addi	r3,r3,1		/* increment VSID */
	addis	r4,r4,0x1000	/* address of next segment */
	bdnz	1b
	blr


/*
 * Do minimal setup of I/D-cache
 */
init_cache:
	mflr	r6
	bl	flush_data_cache
	mfspr	r7,SPRN_PVR
	rlwinm	r7,r7,16,16,31
	cmplwi	r7,1			/* check for 601 */
	beq	9f

	/* L1 caches setup */
	mfspr	r3,SPRN_HID0
	andi.	r0,r3,HID0_DCE		/* check for D-cache enable */
	ori	r3,r3,HID0_ICE|HID0_DCE
	ori	r4,r3,HID0_ICFI
	bne	1f
	ori	r4,r4,HID0_DCI		/* invalidate D-cache if it was on */
1:	sync
	isync
	mtspr	SPRN_HID0,r4
	sync
	mtspr	SPRN_HID0,r3
	sync
	isync

	/* L2 cache (backside) setup */
	cmplwi	r7,8			/* check for 750 (G3) */
	beq	2f
	cmplwi	r7,12			/* check for 7400 (G4) */
	bne	9f
	.long	0x7e00066c		/* dssall */
	sync
2:	mfspr	r3,SPRN_L2CR
	oris	r3,r3,0x20		/* turn on global L2I invalidate */
	mtspr	SPRN_L2CR,r3
	sync
3:	mfspr	r3,SPRN_L2CR
	andi.	r3,r3,1
	bne	3b
	mfspr	r3,SPRN_L2CR
	rlwinm	r3,r3,0,11,9		/* turn off global L2I invalidate */
	mtspr	SPRN_L2CR,r3

9:	mtlr	r6
	blr
	


#define NUM_CACHE_LINES 0x14000		/* 2.5MB */
#define CACHE_LINE_SIZE 32
#define CACHE_BUFFER 0x200000

/*
 * Flush data cache
 */
#define setup_ctr(ra,rb)		\
	lis	ra,CACHE_BUFFER@h;	\
	ori	ra,ra,CACHE_BUFFER@l;	\
	lis	rb,NUM_CACHE_LINES@h;	\
	ori	rb,rb,NUM_CACHE_LINES@l;\
	mtctr	rb;			\
	li	rb,0

flush_data_cache:
	setup_ctr(r3,r4)
	/* clog D-cache with garbage */
1:	lwzx	r0,r4,r3
	addi	r3,r3,CACHE_LINE_SIZE
	bdnz	1b
	setup_ctr(r3,r4)
	__sync
	/* flush D-cache */
2:	dcbf	r4,r3
	addi	r3,r3,CACHE_LINE_SIZE
	bdnz	2b
	__sync
	blr



#define setup_misc_bat(n, dbat, ibat)	\
	lis	r8,ibat@ha;		\
	addi	r8,r8,ibat@l;		\
	lwz	r11,0(r8);		\
	lwz	r8,4(r8);		\
	mtibatl	n,r8;			\
	mtibatu	n,r11;			\
	cmpi	0,r9,1;			\
	beq	1f;			\
	lis	r8,dbat@ha;		\
	addi	r8,r8,dbat@l;		\
	lwz	r11,0(r8);		\
	lwz	r8,4(r8);		\
	mtdbatl	n,r8;			\
	mtdbatu	n,r11;			\
1:
/*
 * For some reasons, kernel dies if it accesses I/O region or AV card's
 * frame buffer region when MMU is off.  Do minimal MMU setup before
 * continuing if booted from BootX.  With Apple booter, MMU is on.
 * Use BAT 3 to map current frame buffer and BAT 0/1 for code.
 */
mmu_init:
	mflr	r6
	mfspr	r9,SPRN_PVR			/* get cpu type */
	rlwinm	r9,r9,16,16,31
	cmpi	0,r9,1
	bne	9f
	lis	r4,disp_IBAT@ha		/* get BATU value setup by misc.c */
	lwz	r4,disp_IBAT@l(r4)
	cmpi	0,r4,0			/* if BATU = 0, don't use BAT3 */
	beq	2f
	b	3f
9:	lis	r4,disp_DBAT@ha		/* get BATU value setup by misc.c */
	lwz	r4,disp_DBAT@l(r4)
	cmpi	0,r4,0			/* if BATU = 0, don't use BAT3 */
	beq	2f
3:	setup_misc_bat(3, disp_DBAT, disp_IBAT)
2:	setup_misc_bat(0, kern_BAT0, kern_BAT0)
	setup_misc_bat(1, kern_BAT1, kern_BAT1)
	setup_misc_bat(2, io_BAT, io_BAT)
	__sync
	isync
	mtlr	r6
	blr


	.data
	/* our stack */
_GLOBAL(bootstack)
	.space 65536
_GLOBAL(sdata)
	/* some scratch space for use during early boot */
_GLOBAL(scratch)
	.space	65536


