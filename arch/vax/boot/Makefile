#
# Makefile for the boot-time code for the Linux/VAX kernel
#
# Note! Dependencies are done automagically 
# DON'T put your own dependencies here
# unless it's something special (ie not a .c file).

all: head.o libboot.a

L_TARGET := libboot.a
obj-y   := startup.o lib.o hexdump.o mmstart.o cpu_sel.o

EXTRA_TARGETS = head.o

include $(TOPDIR)/Rules.make

# Top-level makefile expects archhelp here, but I'd rather put it
# in arch/$(ARCH)/Makefile
archhelp:
	@echo  '* mopboot       - MOP-bootable image'
	@echo  '  diskboot      - disk-bootable image'
