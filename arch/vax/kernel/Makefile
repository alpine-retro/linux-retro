#
# Makefile for the linux kernel.
#
# Note! Dependencies are done automagically by 'make dep', which also
# removes any old dependencies. DON'T put your own dependencies here
# unless it's something special (ie not a .c file).
#
# Note 2! The CFLAGS definitions are now in the main makefile...

USE_STANDARD_AS_RULE := true

all: kernel.o

O_TARGET := kernel.o

obj-y   := ptrace.o process.o setup.o regdump.o interrupt.o entry.o time.o \
		syscall.o signal.o semaphore.o vax_dev_init.o\
		init_task.o reboot.o cpu_generic.o \
		cpu_ka630.o cpu_ka640.o cpu_ka650.o cpu_ka660.o \
		cpu_ka410.o cpu_ka42.o cpu_ka43.o cpu_ka46.o cpu_ka55.o \
		cpu_vxt.o clock.o
OX_OBJS  := 
MX_OBJS  :=

include $(TOPDIR)/Rules.make
