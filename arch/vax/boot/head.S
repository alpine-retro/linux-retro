# Copyright atp Nov 1998.
# Changes for aligning IOMAP/VMALLOC - Copyright airlied@linux.ie - June 2001
# start of boot. entry point
# this assumes vmb has does most of the hard work (ie uvax rom vmb)
# save useful registers. jump to c in boot.c
#
# TBD: Some of this stuff could do with being rewritten in C
#      Some of this stuff could be in .init sections and thrown away.
#

#include <linux/init.h>   /* For __INITDATA */
#include <asm/mtpr.h>     /* Processor register definitions */
#include <asm/mv.h>       /* machine vector definitions */
#include <asm/page.h>     /* get PAGE_OFFSET definition */
#include <asm/pgtable.h>  /*  PTE definitions  */
#include <asm/irq.h>      /* interrupt stack definitions */

.section .vaxboot
.globl _stext
_stext:
.globl start
start:
    jmp  codestart	# Word displacement.
.globl bootparam
bootparam:    	
    .fill 256,1,0 	# The boot parameter block. Presently just the 
    			# command line. 
codestart:
# disable memory mapping    
    mtpr $0, $PR_MAPEN
    mtpr $31, $PR_IPL    
# save r11, ap and scbb and location of command line
    movl %ap,  boot_ap
    movl %r11, boot_r11
    mfpr $PR_SCBB, boot_scb
    movab bootparam, %r5
    addl2 $PAGE_OFFSET,%r5	# we will only access this when mapen=1
    movl %r5,kernel_cmd_line
# put the sp somewhere safe, over our bootblock in fact
    moval start, %r5
    subl2 $0x200, %r5
    movl %r5,%sp
    
#    movzbl $0x42,r2	
#    jsb 0x20040058	

    calls $0, idcpu
    movl %r0, mv

# now fix up the machine vector entries.  (They currently contain
# pointers to virtual addresses in S0 space.  We need to change
# the pointers to the functions we use before VM init to point
# into the newly-loaded kernel image.)
    movl mv, %r2
    moval start, %r3

    subl2 $PAGE_OFFSET+KERNEL_START_PHYS, %r3
    addl2 %r3, MV_PRE_VM_PUTCHAR(%r2)
    addl2 %r3, MV_PRE_VM_GETCHAR(%r2)
    addl2 %r3, MV_CPU_TYPE_STR(%r2)

# pre_vm_init is called after we relocate
    subl2 $PAGE_OFFSET, MV_PRE_VM_INIT(%r2)

# print the cpu type
    jsb crlf
    movab msg_cpu_type, %r10
    jsb printstr

    movl mv, %r10
    calls $0, *MV_CPU_TYPE_STR(%r10)
    movl %r0, %r10
    jsb printstr
    jsb crlf

# print first line of debug diagnostics     
    movab  msg_loaded, %r10	# ascii string
    jsb printstr	
    moval start, %r10	# where we were loaded
    jsb printint
    jsb crlf
    movab  msg_registers, %r10	# ascii string
    jsb printstr	
    jsb space
    movl boot_r11, %r11
    movl %r11,%r10	# r11 (holds the rpb base address, usually 0x0 )
    jsb printint
    jsb space
    movl 48(%r11), %r10	# saved r5 in RPB (argument to BOOT command)
    jsb printint
    jsb space
    movl %ap, %r10	# argument pointer (struct arglist)
    jsb printint
    jsb space
    movl %sp, %r10	# stack pointer
    jsb printint
    jsb crlf

# Save off the current machine vector address in boot_mv, because it
# lies in the .bss section and it will get clobbered real soon...
#  - atp. in fact it gets clobbered real quick, if your kernel is 
#    larger than about 950k, as the relocation code clobbers it, along
#    with every thing else poking its head above $KERNEL_START_PHYS,
#    like the entire .bss section.

    movl mv, boot_mv

# copy the loaded image higher up in physical RAM
#chunks of 65535B data are moved top-to-bottom while
#inside one chunk the data is moved bottom-to-top.
#Assumed that 1MB - load_address > 65535B otherwise
#it will break. 
    movl  $__bss_start,%r6
    subl2 $start,%r6         # byte count to r6
    movab __bss_start,%r1
    subl2 $0xffff, %r1       # r1 points to top chunk of source
    movl $KERNEL_START_PHYS, %r3    # dest address to r3
    addl2 %r6,%r3
    subl2 $0xffff,%r3    #r3 points to top chunk of dest	
#
copy_chunk:	
    cmpl $0xffff,%r6
    bgeq last_chunk
    movc3 $0xffff,(%r1),(%r3)
    subl2 $0x1fffe,%r1	  #place r1 to bottom of new src. chunk
    subl2 $0x1fffe,%r3     #place r3 to bottom of new dest. chunk
    subl2 $0xffff,%r6
    beql copy_done        #this instruction is probably not needed
    brb copy_chunk
last_chunk:	
    movab start,%r1
    movl $KERNEL_START_PHYS,%r3
    movc3 %r6,(%r1),(%r3)
copy_done:

#
# Next we have to fill the .bss section will zeros.  We do it now
# instead of when we are preparing the loadable image because it
# makes the image smaller

    subl3 $__bss_start, $_end, %r6    # length of .bss to r6

    subl3 $start, $__bss_start, %r3   # offset of .bss to r3
    addl2 $KERNEL_START_PHYS, %r3            # phys address of .bss start now in r3
fill_chunk:
    cmpl $0xffff, %r6
    bgeq last_fill
    movc5 $0, (%r3), $0, $0xffff, (%r3)
                            # After movc5, r3 points to next dest addr
    subl2 $0xffff, %r6
    beql fill_done
    brb fill_chunk
last_fill:
    movc5 $0, (%r3), $0, %r6, (%r3)
                            # After movc5, r3 points to just after 
                            # end of kernel
fill_done:
    decl %r3                #
    movl %r3, %r9           # save phys addr of last byte of kernel
                            # in R9.  We will need this later

# Need to know the distance we have moved the kernel, so that we can
# fix up the machine vector pointer after we jump
    moval start, %r2
    subl3 %r2, $KERNEL_START_PHYS, %r2  # r2 = START_PHYS - load_address

# calculate the position after jump to reloc   
    movl  $KERNEL_START_PHYS, %r3
    addl2 $reloc, %r3
    subl2 $start, %r3
    jmp (%r3)
    halt

reloc:
# made it, note that sp is still down there     
#     halt

# fix up the machine vector pointer (by restoring it from boot_mv and
# adding in the distance that the kernel was re-located)
    addl3  %r2, boot_mv, mv
    movl mv, %r3

#and the pre-vm i/o functions
    addl2 %r2, MV_PRE_VM_PUTCHAR(%r3)
    addl2 %r2, MV_PRE_VM_GETCHAR(%r3)
    addl2 %r2, MV_CPU_TYPE_STR(%r3)

    movab msg_relocated, %r10	# debugging line no 2
    jsb printstr
    moval reloc, %r10	# where we are now (physical)
    jsb printint
    jsb crlf
#
# Grab stuff we need between ioremaps in setup_arch/paging_init and
# start of virtual memory
    jsb cpu_id

# save RPB before it gets obliterated
    movl boot_r11, %r11
    movc3 rpb_size, (%r11), boot_rpb
    movl mv, %r3
    calls $0, *MV_PRE_VM_INIT(%r3)
    
# set up the system page table for all of physical memory.
# for the i386, the first page only is setup. For us, as the
# system memory map is contiguous anyway, we might as well setup
# all of physical ram at once, which will be useful for later bits
# of system start up. We will expand the page table later when we
# set up the virtual memory map properly, but for now, we can use 
# this to access all of RAM via the kernel _page_offset mapping. 
# 
# PAGE_OFFSET here is 0x80000000 - the start of system space.
#
# swapper_pg_dir is actually a pgd_t. The spt is the third entry.
# see include/asm-vax/mm/pagelet.h for details of the pgd_t structure.
# If you change the SPT, change the offsets in asm/pgtable.h.
# 
# First find a suitable start position for the SPT.  This must be
# longword aligned
# 
# Correction, for 3100/85 it needs to be page aligned.

    addl3 $0x200, %r9, %r5      # R9 holds kernel end
    bicl2 $0x1ff, %r5           # R5 is R9 rounded up to page aligned  
    moval swapper_pg_dir, %r0
#   This is (pgd_t)swapper_pg_dir[2].br     
    movl %r5, ASM_SBR_OFFSET(%r0) # save address of base of system page table

# Fill in the main part of the SPT (the entries that map physical
# memory)
    movl $0, %r6		# pfn number
    movl 76(%r11), %r7		# pfncnt from vmb.	
sysfill:
    bisl3 $_PAGE_VALID + _PAGE_UW, %r6, (%r5)+
				# set PFN, VALID bit and protection UW in PTE
    incl %r6			# next PFN
    cmpl %r6, %r7		# one page of PTE Table -> 128 Pages of PTES
    blssu sysfill

# We need to align the IOMAP/VMALLOC tables (well at least the VMALLOC
# tables, but no harm.. well waste the space here or later) on a Linux 
# PAGE boundary (4K)
# we need to check is r7 4k-aligned if not we need to fill zero until it
# is, so round up r7 to the next page, add 7 then and with 7,
# check with r6 if the same we are aligned if not put zeros into the
# PTE until we are aligned. - D.A. June 2001 (this stuff is bitchin..)
    addl2 $0x7, %r7
    bicl2 $7, %r7
    cmpl %r6, %r7
    beql nozerofl
zerofl:
    movl  $0x00000000, (%r5)+
    incl %r6			# next PFN
    cmpl %r6, %r7		# one page of PTE Table -> 128 Pages of PTES
    blssu zerofl
nozerofl:			
# Zero out the spare part of the SPT (the entries that will be used
# to map I/O space and provide virtual addrs for vmalloc() later)
    movl %r5, iomap_base
    addl2 $SPT_HWPTES_IOMAP+0, %r7
sparef1:
    movl  $0x00000000, (%r5)+
    incl %r6			# next PFN
    cmpl %r6, %r7		# one page of PTE Table -> 128 Pages of PTES
    blssu sparef1

    movl %r5, vmallocmap_base	
    addl2 $SPT_HWPTES_VMALLOC, %r7
sparefill2:
    movl  $0x00000000, (%r5)+
    incl %r6			# next PFN
    cmpl %r6, %r7		# one page of PTE Table -> 128 Pages of PTES
    blssu sparefill2
# system page table is setup. Save SPT length and zap processor registers
    moval swapper_pg_dir, %r0
    movl %r7, ASM_SLR_OFFSET(%r0)
    mtpr ASM_SBR_OFFSET(%r0), $PR_SBR		# set SBR
    mtpr %r7, $PR_SLR	# set SLR
# PCBB     
# set up the process control block. Some machines need a valid PCB for 
# mm to work properly. 
# We should use the pcb for the init task for this, but Since this bit
# should be done in C, rather than hardwiring offsets, I have put a fake 
# PCB in a throwaway .init section below. 
    moval fake_pcb,%r9
    movl $PAGE_OFFSET,88(%r9)	# p1br
    mtpr %r9, $PR_PCBB
# no need to TBIA - memory mapping not enabled
# ready to turn on VM
    moval msg_starting_vm, %r10
    jsb printstr
    jsb crlf
    calls  $0, VAX_start_mm     # do that ole black magic
# made it 
    moval swapper_pg_dir, %r0
    addl2 $PAGE_OFFSET, ASM_SBR_OFFSET(%r0)  # fix up our reference to the system page tbl.
    addl2 $PAGE_OFFSET, iomap_base # ... and the IOMAP PTEs
    addl2 $PAGE_OFFSET, vmallocmap_base # ... and the IOMAP PTEs	
    addl2 $PAGE_OFFSET, mv  # fix up machine vector pointer
    movl mv, %r3
    addl2 $PAGE_OFFSET, MV_CPU_TYPE_STR(%r3)

# relocate the interrupt stack.  The C code will turn the
# last page of the interrupt stack into a read-only guard
# page.

# FIXME SMP: This needs to select the right stack for this CPU
# rather than hard-coding the first one.  Looks like we need to 
# determine our CPU_ID before this point...
    moval interrupt_stack, %r0
    addl2 $INT_STACK_SIZE, %r0
    movl %r0, %sp

# Now that we have ISP (the interrupt stack pointer) sorted, 
# we need to move over to working on the kernel stack.  We do this
# my loading KSP with the top of the kernel stack for the 'init task'
# and faking a saved PC/PSL on the interrupt stack which we then
# 'return' to
    moval init_thread_union, %r0
    addl2 $8192, %r0           # taken from <linux/sched.h>
    mtpr %r0,$PR_KSP

    pushl $0x001f0000          # IS=0, accmode=prevmode=K, IPL=31
    pushab now_on_kstack
    rei
    halt

now_on_kstack:
    calls  $0, vax_start_kernel # should never return
    halt

msg_loaded:
	.ascii "Boot Head.S loaded at address \0"
	.align 1
msg_registers:
	.ascii "rpb/bootr5/ap/sp \0"
	.align 1
msg_relocated: 
	.ascii "relocated at phys address \0"
	.align 1

msg_starting_vm: 
	.ascii "Starting VM\0"
	.align 1

# identify cpu
.globl cpu_id
cpu_id:
      clrl prom_sidex
      clrl cpu_type
      mfpr $PR_SID, cpu_type
      movab msg_cpu_type, %r10
      jsb printstr
      movl cpu_type, %r10
      jsb printint
      jsb space
      movl cpu_type, %r7
      extv $24, $8, %r7, %r6
      cmpl %r6, $0x0A
      blss no_sidex
# note - we may not need to do this here. Is the board type used 
#        before we remap prom ?
      movl 0x20040004, prom_sidex
      movab msg_sidex, %r10
      jsb printstr
      movl prom_sidex, %r10
      jsb printint
no_sidex:
      jsb crlf
      jsb crlf
      rsb

msg_cpu_type:
      .ascii "CPU type: \0"
msg_sidex:
      .ascii "sidex: \0"

#
# memory locations.
#			

# iomap_base holds the physical address of the first PTE in the
# IOMAP portion of the system page table.
# Once VM is enabled, this is replaced with the VIRTUAL address 
.globl iomap_base
iomap_base: .int 0x00000000

.globl vmallocmap_base	
vmallocmap_base: .int 0x00000000

# These global symbols allow us to pass stuff to C in a relatively painless
# manner.
.globl boot_ap
boot_ap:    .int 0x00000000
.globl boot_r11
boot_r11:    .int 0x00000000
.globl boot_scb
boot_scb:    .int 0x00000000
#
# This is here because we need a safe place to store it as we 
# relocate around in memory. It may be handy later.
.globl boot_mv
boot_mv:     .int 0x00000000

cpu_type:    .int 0x00000000
prom_sidex:  .int 0x00000000
	      
# our dummy pcb	      
__INITDATA
.globl fake_pcb
fake_pcb:    .fill 24,4,0x00000000

# and a pointer to our initial command line 
.globl kernel_cmd_line
kernel_cmd_line:
	     .int 0x00000000
	     

