#
# vax/Makefile
#
# This file is included by the global makefile so that you can add your own
# architecture-specific flags and dependencies. Remember to do have actions
# for "archclean" and "archdep" for cleaning up and making dependencies for
# this architecture
#
# This file is subject to the terms and conditions of the GNU General Public
# License.  See the file "COPYING" in the main directory of this archive
# for more details.
#
# Copyright (C) 1994 by Linus Torvalds
#

LD=$(CROSS_COMPILE)ld -m elf_vax
CPP=$(CC) -E
OBJCOPY=$(CROSS_COMPILE)objcopy -O binary -R .note -R .comment -S


# Note that this CFLAGS definition will override the definition
# in the top-level Makefile
# need cppflags to get -I$(HPATH) includes right
CFLAGS= $(CPPFLAGS) -nostartfiles -nostdlib  -Wall 
CFLAGS_OPT=-O1
CFLAGS_PIPE := -pipe
CFLAGS_NSR  := -fno-strength-reduce
CFLAGS := $(CFLAGS) $(CFLAGS_OPT) $(CFLAGS_NSR) 

		

# These flags are used later in _this_ makefile
LDFLAGS=-nostartfiles -N -nostdlib -Map test.map --cref -T vmlinux.lds

# These flags are used by the top-level makefile when linking
# the kernel
LINKFLAGS=-T arch/vax/vmlinux.lds \
          -N -nostartfiles -nostdlib \
          -noinhibit-exec -warn-once \
          -Map vmlinux.map -cref

# Tell the top-level makefile about the addition arch-specific
# stuff that's needed
HEAD = arch/vax/boot/head.o

ARCHLIBS := $(TOPDIR)/arch/vax/lib/libio.a $(TOPDIR)/arch/vax/boot/libboot.a
LIBS := $(ARCHLIBS) $(LIBS)

MKBOOTBLK := $(TOPDIR)/arch/vax/boot/tools/mkbootblk
DEFAULT_CMDLINE := "root=/dev/nfs nfsroot=/home/disk_vax/vaxroot ip=bootp rw debug"
SETCMDLINE := $(TOPDIR)/arch/vax/boot/tools/setcmdline
SHOWCMDLINE := $(TOPDIR)/arch/vax/boot/tools/showcmdline

# And these are some extra dependencies for vmlinux
vmlinux: $(HEAD) $(ARCHLIBS)

SUBDIRS := $(SUBDIRS) arch/vax/kernel arch/vax/mm arch/vax/lib arch/vax/boot
CORE_FILES := arch/vax/kernel/kernel.o arch/vax/mm/mm.o $(CORE_FILES)


all: mopboot 
archonly: mopbootx diskbootx

# This target should re-compile anything that's changed
mopboot: vmlinux $(SETCMDLINE)
	$(OBJCOPY) vmlinux -O binary vmlinux.bin
	dd if=/dev/zero of=header.bin bs=512 count=1
	mv -f header.bin vmlinux.SYS
	cat vmlinux.bin >> vmlinux.SYS
	$(SETCMDLINE)  vmlinux.SYS $(DEFAULT_CMDLINE)
	
# this is helpful for low level debuggery	
listfile: 
	rm -f vmlinux.lst
	$(OBJDUMP) -D vmlinux > vmlinux.lst 

# This target will only re-compile stuff that's changed in arch/vax
mopbootx: linkonly $(SETCMDLINE)
	$(OBJCOPY) vmlinux -O binary vmlinux.bin
	dd if=/dev/zero of=header.bin bs=512 count=1
	mv -f header.bin vmlinux.SYS
	cat vmlinux.bin >> vmlinux.SYS
	$(SETCMDLINE)  vmlinux.SYS $(DEFAULT_CMDLINE)

# This will make a disk-bootable image.  dd this directly to a
# disk and then tell your VAX to boot from this disk
#
# NOTE: 
# If you want to keep a partition table on the disk, and use
# a boot loader to load  the kernel from a file system, then
# use the vmlinux.SYS and something like asbl. Dont forget to
# set the command line to something useful like "root=/dev/sda1"
#
diskboot: vmlinux $(MKBOOTBLK) $(SETCMDLINE)
	$(OBJCOPY) vmlinux -O binary vmlinux.bin
	$(MKBOOTBLK) vmlinux.bin > vmlinux.dsk
	cat vmlinux.bin >> vmlinux.dsk
	@echo " "
	@echo "      Dont forget to set the kernel command line with"
	@echo "   " $(SETCMDLINE)
	@echo " "


# ... and this one only rebuilds stuff in arch/vax
diskbootx: linkonly $(MKBOOTBLK) $(SETCMDLINE)
	$(OBJCOPY) vmlinux -O binary vmlinux.bin
	$(MKBOOTBLK) vmlinux.bin > vmlinux.dsk
	cat vmlinux.bin >> vmlinux.dsk
	@echo " "
	@echo "      Dont forget to set the kernel command line with"
	@echo "   " $(SETCMDLINE)
	@echo " "

# This is copied from the top-level Makefile
linkonly: dummy
	$(MAKE) -C arch/vax/lib
	$(MAKE) -C arch/vax/mm
	$(MAKE) -C arch/vax/kernel
	$(MAKE) -C arch/vax/boot
	$(LD) $(LINKFLAGS) $(HEAD) init/main.o init/do_mounts.o init/version.o \
		--start-group \
		$(CORE_FILES) \
		$(DRIVERS) \
		$(NETWORKS) \
		$(LIBS) \
		--end-group \
		-o vmlinux
	$(NM) vmlinux | grep -v '\(compiled\)\|\(\.o$$\)\|\( [aU] \)\|\(\.\.ng$$\)\|\(LASH[RL]DI\)' | sort > System.map



#$(HEAD): libboot

$(MKBOOTBLK): $(MKBOOTBLK).c
	gcc -o $@ $<

$(SHOWCMDLINE): $(SETCMDLINE)

$(SETCMDLINE): $(SETCMDLINE).c
	gcc -o $@ $<
	ln -f $(SETCMDLINE) $(SHOWCMDLINE)

#libboot:
#	(cd ${TOPDIR}/arch/vax/boot; make all )
#
#libio: 	
#	(cd ${TOPDIR}/arch/vax/lib ; make )

dep:

fastdep:

archclean:
	rm -f vmlinux.* vmlinux
	cd $(TOPDIR)/arch/vax ; rm -f *.out TEST.BIN TEST.SYS header.bin
	cd $(TOPDIR)/arch/vax/boot/tools ; rm -f setcmdline showcmdline
	
archmrproper:

archdep:
#	@$(MAKEBOOT) dep

clean:  archclean
