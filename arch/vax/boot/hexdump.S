# Copyright atp Sept 1998
# simple register based hexdumper. aide debug for head.S and friends
# inputs: r10 offset to dump 
#	  r9  number of longwords to dump
#   (0x80 is one page, 0x200 is 4 pages)
# side effects: clobbered registers: r3, r4, r5, r6, r9, r10 
#
.globl hexdump
hexdump:
# move offset to start dumping at into r4
#	movl $0xffa800,r4
#	movl ap,r4
#	movl $0x0, r4
	movl %r10,%r4
	movl %r9,%r11
	jsb printint
	jsb space
        movl (%r4),%r10
	jsb printint
	jsb space
	movl %r11,%r10
	jsb printint
	jsb crlf
	clrl %r3
	clrl %r9
LOOP:	
	movl %r11, %r10
	jsb printint 
	jsb space
	movl %r3, %r10
	jsb printint 
	jsb space
	movl %r4, %r10 
	jsb printint
	jsb space
	movl (%r4), %r10 
	jsb printint
	jsb space
	jmp PASC
	
LRET:	jsb crlf
	incl %r3
	incl %r9
# page length on my uvax is about 0x1f lines	
	cmpl %r9, $0x1F
	beql pause
#c 0x80 is one page 0x200 is 4 pages 	
LRET2:	addl2 $4, %r4
	cmpl %r3, %r11
 	bleq LOOP
	rsb
	
PASC:	movl %r4, %r6
	movl %r6, %r10
	jsb printchar
	incl %r6
	movl %r6, %r10
	jsb printchar
	incl %r6
	movl %r6, %r10
	jsb printchar
	incl %r6
	movl %r6, %r10
	jsb printchar
	jmp LRET

pause:
	movab more, %r10
	jsb printstr
GCLOOP: jsb     0x20040044  
        tstl    %r0          
	beql    GCLOOP 
	clrl %r9
	jsb crlf
	jmp LRET2

more:
.ascii "----------more-----------\0"
.align 1

