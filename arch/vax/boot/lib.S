# Copyright atp Nov 1998 - utility debug routines.

#include <asm/mtpr.h>
#include <asm/asm_offsets.h>

.section .vaxbootlib

# r2 contains ASCII code of character to print to console,
.globl boot_putchar
boot_putchar:
	movl mv, %r0
	pushl %r2
	calls $1, *MV_PRE_VM_PUTCHAR(%r0)
	rsb

# print a long integer in hex. integer is in r10, uses r2 and r8
#
.globl printint
printint:
	clrl %r8
	clrl %r2
	movzbl $0x1C, %r2
	subl2 %r2, %r8
L1:	
	clrl %r2
	ashl %r8, %r10, %r2
	bicl2 $0xfffffff0, %r2
;	bicl2 $-64, %r2
	cmpl %r2,$0x09
	bleq H1
	addl2 $0x07, %r2
H1:
	addl2 $0x30, %r2
	jsb boot_putchar
	addl2 $0x04, %r8
	cmpl %r8,$0x04
	bneq L1
	rsb
#
# crlf
#
.globl crlf
crlf:
	clrl %r2
	movzbl $0x0A, %r2
	jsb boot_putchar
	movzbl $0x0D, %r2
	jsb boot_putchar
	rsb
#
# printstr
#	inputs:	Address of ascii string in r10
#
.globl printstr
printstr:
	clrl %r8
	movl %r10, %r5
L2:	clrl %r2
	movzbl (%r5),%r2
	jsb boot_putchar
	incl %r5
	cmpb (%r5), $0x0
	bneq L2
	rsb
	
.global printchar
printchar:
	movzbl (%r10), %r7
	cmpl %r7, $0x7d
	bleq PASC2
	movzbl $0x2e, %r7
PASC2:	cmpl %r7, $0x41
	bgeq PASC3
	movzbl $0x2e, %r7
PASC3:	
	movl %r7,%r2
	jsb boot_putchar
	rsb
	

	
.globl space
space:
	movzbl $0x20, %r2
	jsb boot_putchar
	rsb

