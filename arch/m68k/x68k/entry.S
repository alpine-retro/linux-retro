/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * entry.S -- X68000 interrupt entry points
 *
 * Copyright 2026 Yuichi Nakamura (@yunkya2)
 */

#include <linux/linkage.h>
#include <asm/asm-offsets.h>
#include <asm/entry.h>

.text

.globl inthandler_x68k
.globl inthandler_x68k_hook
.globl inthandler_x68k_restore

/*
 * Build the "pc" argument expected by process_int().
 *
 * On the 68000 the vector table entries are (vec << 24) | handler and
 * the CPU ignores the upper address bits, so the vector number can be
 * recovered from the high byte of the interrupted PC.
 *
 * A 68030 does not ignore those bits, so its _ramvec entries hold plain
 * handler addresses and the vector number is taken from the vector field
 * of the exception frame instead.
 */
	.macro X68K_GET_VECTOR reg
	tstb	x68k_cpu_is_030
	jne	9f
	pea	%pc@(3f)
3:
	movel	%sp@+,\reg
	jra	8f
9:
	movew	%sp@(PT_OFF_FORMATVEC),\reg
	lsrl	#2,\reg
	andl	#0xff,\reg
	lsll	#8,\reg
	lsll	#8,\reg
	lsll	#8,\reg
8:
	.endm

inthandler_x68k:
	SAVE_ALL_INT
	X68K_GET_VECTOR %d0
	movel	%sp,%sp@-
	movel	%d0,%sp@-
	jbsr	process_int			/*  process the IRQ*/
	addql	#8,%sp			/*  pop parameters off stack*/
	bra	ret_from_exception

inthandler_x68k_hook:
	SAVE_ALL_INT
	X68K_GET_VECTOR %d0
	movel	%sp,%sp@-
	movel	%d0,%sp@-
	jbsr	process_int_hook		/*  process the IRQ*/
	addql	#8,%sp			/*  pop parameters off stack*/
	bra	ret_from_exception

inthandler_x68k_restore:
	SAVE_ALL_INT
	X68K_GET_VECTOR %d0
	movel	%sp,%sp@-
	movel	%d0,%sp@-
	jbsr	process_int_restore		/*  process the IRQ*/
	addql	#8,%sp			/*  pop parameters off stack*/
	bra	ret_from_exception
