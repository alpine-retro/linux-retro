/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Low-level functions for the SWIM floppy controller on 32-bit PowerPC.
 *
 * Timing sensitive, so this mirrors the 68k implementation in swim_asm.S.
 * Based on the original SWIM analysis by Alastair Bridgewater, the m68k
 * assembly by Laurent Vivier, and the historical PowerPC translation by
 * Laurent Vivier.
 */

#include <asm/ppc_asm.h>

	.equ	.Lwrite_mode0,		0x0c00
	.equ	.Lwrite_mode1,		0x0e00
	.equ	.Lread_data,		0x1000
	.equ	.Lread_mark,		0x1200
	.equ	.Lread_error,		0x1400
	.equ	.Lread_handshake,	0x1e00

	.equ	.Lseek_time,		30000
	.equ	.Lmax_retry,		40
	.equ	.Lsector_size,		512

	.equ	.Lmr_clear_fifo,	0x01
	.equ	.Lmr_action,		0x08
	.equ	.Lmr_write_action,	0x18

	.equ	.Lhr_crc_error,		0x02
	.equ	.Lhr_fifo_2bytes,	0x40
	.equ	.Lhr_fifo_1byte,	0x80

	.section .rodata
	.align	2
.Lsector_address_mark:
	.byte	0xa1, 0xa1, 0xa1, 0xfe
.Lsector_data_mark:
	.byte	0xa1, 0xa1, 0xa1, 0xfb
	.previous

	.text

/*
 * Wait for a byte in the FIFO (handshake bit 7 set), decrementing r6 on
 * each poll and branching to \fail when the timeout expires.  r3 is the
 * controller base, r6 the timeout counter.  Clobbers r0 and r5; returns
 * the handshake byte in r5.
 */
	.macro	swim_wait_byte fail
.Lwait_byte_\@:
	lbz	r5, .Lread_handshake(r3)
	andi.	r0, r5, .Lhr_fifo_1byte
	bne	.Lgot_byte_\@
	addi	r6, r6, -1
	cmpwi	r6, 0
	bge	.Lwait_byte_\@
	b	\fail
.Lgot_byte_\@:
	.endm

	.globl	swim_read_sector_header
	.type	swim_read_sector_header, @function
swim_read_sector_header:
	li	r12, -1
	li	r6, .Lseek_time

.Lhdr_wait_init:
	li	r0, .Lmr_write_action
	stb	r0, .Lwrite_mode0(r3)
	li	r0, .Lmr_clear_fifo
	stb	r0, .Lwrite_mode1(r3)
	stb	r0, .Lwrite_mode0(r3)
	lbz	r0, .Lread_error(r3)
	li	r0, .Lmr_action
	stb	r0, .Lwrite_mode1(r3)

	lis	r7, .Lsector_address_mark@ha
	addi	r7, r7, .Lsector_address_mark@l
	li	r8, 3

.Lhdr_wait_mark:
	swim_wait_byte .Lhdr_fail
	lbz	r9, .Lread_mark(r3)
	lbz	r10, 0(r7)
	addi	r7, r7, 1
	cmpw	r9, r10
	bne	.Lhdr_wait_init
	addi	r8, r8, -1
	cmpwi	r8, -1
	bne	.Lhdr_wait_mark

	li	r6, .Lmax_retry
	swim_wait_byte .Lhdr_fail
	lbz	r9, .Lread_data(r3)
	stb	r9, 1(r4)		/* track */

	li	r6, .Lmax_retry
	swim_wait_byte .Lhdr_fail
	lbz	r9, .Lread_data(r3)
	stb	r9, 0(r4)		/* side */

	li	r6, .Lmax_retry
	swim_wait_byte .Lhdr_fail
	lbz	r9, .Lread_data(r3)
	stb	r9, 2(r4)		/* sector */

	li	r6, .Lmax_retry
	swim_wait_byte .Lhdr_fail
	lbz	r9, .Lread_data(r3)
	stb	r9, 3(r4)		/* size */

	li	r6, .Lmax_retry
	swim_wait_byte .Lhdr_fail
	lbz	r9, .Lread_data(r3)
	stb	r9, 4(r4)		/* crc0 */

	li	r6, .Lmax_retry
	swim_wait_byte .Lhdr_fail
	lbz	r9, .Lread_data(r3)
	stb	r9, 5(r4)		/* crc1 */

	andi.	r0, r5, .Lhr_crc_error
	bne	.Lhdr_fail
	li	r12, 0

.Lhdr_fail:
	li	r0, .Lmr_write_action
	stb	r0, .Lwrite_mode0(r3)
	mr	r3, r12
	blr
	.size	swim_read_sector_header, .-swim_read_sector_header

	.globl	swim_read_sector_data
	.type	swim_read_sector_data, @function
swim_read_sector_data:
	li	r12, -1
	li	r6, .Lseek_time

.Ldata_wait_init:
	li	r0, .Lmr_write_action
	stb	r0, .Lwrite_mode0(r3)
	li	r0, .Lmr_clear_fifo
	stb	r0, .Lwrite_mode1(r3)
	stb	r0, .Lwrite_mode0(r3)
	lbz	r0, .Lread_error(r3)
	li	r0, .Lmr_action
	stb	r0, .Lwrite_mode1(r3)

	lis	r7, .Lsector_data_mark@ha
	addi	r7, r7, .Lsector_data_mark@l
	li	r8, 3

.Ldata_wait_mark:
	swim_wait_byte .Ldata_exit
	lbz	r9, .Lread_mark(r3)
	lbz	r10, 0(r7)
	addi	r7, r7, 1
	cmpw	r9, r10
	bne	.Ldata_wait_init
	addi	r8, r8, -1
	cmpwi	r8, -1
	bne	.Ldata_wait_mark

	li	r10, .Lsector_size - 1

.Ldata_new_pair:
	li	r6, .Lmax_retry

.Ldata_loop:
	lbz	r5, .Lread_handshake(r3)
	andi.	r5, r5, (.Lhr_fifo_1byte + .Lhr_fifo_2bytes)
	beq	.Ldata_after_first
	li	r6, .Lmax_retry
	lbz	r9, .Lread_data(r3)
	stb	r9, 0(r4)
	addi	r4, r4, 1
	addi	r10, r10, -1
	cmpwi	r10, -1
	bne	.Ldata_after_first
	b	.Ldata_crc0

.Ldata_after_first:
	andi.	r0, r5, .Lhr_fifo_2bytes
	bne	.Ldata_second
	addi	r6, r6, -1
	cmpwi	r6, -1
	bne	.Ldata_loop
	b	.Ldata_exit

.Ldata_second:
	lbz	r9, .Lread_data(r3)
	stb	r9, 0(r4)
	addi	r4, r4, 1
	addi	r10, r10, -1
	cmpwi	r10, -1
	bne	.Ldata_new_pair
	b	.Ldata_crc0

.Ldata_crc0:
	li	r6, .Lmax_retry
	swim_wait_byte .Ldata_exit
	lbz	r9, .Lread_data(r3)

	li	r6, .Lmax_retry
	swim_wait_byte .Ldata_exit
	lbz	r9, .Lread_data(r3)

	andi.	r0, r5, .Lhr_crc_error
	bne	.Ldata_exit
	li	r12, .Lsector_size

.Ldata_exit:
	li	r0, .Lmr_write_action
	stb	r0, .Lwrite_mode0(r3)
	mr	r3, r12
	blr
	.size	swim_read_sector_data, .-swim_read_sector_data
