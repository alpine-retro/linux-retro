#
# Makefile for the arch/vax/mm
#
# Note! Dependencies are done automagically by 'make dep', which also
# removes any old dependencies. DON'T put your own dependencies here
# unless it's something special (ie not a .c file).
#
# Note 2! The CFLAGS definitions are now in the main makefile...

USE_STANDARD_AS_RULE := true

all: mm.o

O_TARGET := mm.o
obj-y   := init.o pgtable.o pgalloc.o ioremap.o extable.o fault.o
OX_OBJS  := 
MX_OBJS  :=

include $(TOPDIR)/Rules.make
