#
# Makefile for the boot-time code for the Linux/VAX kernel
#
# Note! Dependencies are done automagically by 'make dep', which also
# removes any old dependencies. DON'T put your own dependencies here
# unless it's something special (ie not a .c file).
#
# Note 2! The CFLAGS definitions are now in the main makefile...

# Taking the lead from the alpha

USE_STANDARD_AS_RULE := true

all: head.o libboot.a

L_TARGET := libboot.a
obj-y   := startup.o lib.o hexdump.o mmstart.o cpu_sel.o

include $(TOPDIR)/Rules.make
