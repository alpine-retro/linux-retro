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
OBJCOPY=$(CROSS_COMPILE)objcopy -O binary -R .note -R .comment -S


# Note that this CFLAGS definition will override the definition
# in the top-level Makefile.  We want -O1, not -O2
CFLAGS := $(subst -O2,-O1,$(CFLAGS) )

# And for some reason, init/init.o won't link with -fno-common set
CFLAGS := $(subst -fno-common,,$(CFLAGS) )

		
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

TOOLSDIR := $(TOPDIR)/arch/vax/boot/tools
MKBOOTBLK := $(TOOLSDIR)/mkbootblk
DEFAULT_CMDLINE := "root=/dev/nfs nfsroot=/home/disk_vax/vaxroot ip=bootp rw debug"
SETCMDLINE := $(TOOLSDIR)/setcmdline
SHOWCMDLINE := $(TOOLSDIR)/showcmdline

# And these are some extra dependencies for vmlinux
vmlinux: $(HEAD) $(ARCHLIBS)

ARCHDIRS := arch/vax/kernel arch/vax/mm arch/vax/lib arch/vax/boot
SUBDIRS := $(SUBDIRS) $(ARCHDIRS) $(TOOLSDIR)

CORE_FILES := arch/vax/kernel/kernel.o arch/vax/mm/mm.o $(CORE_FILES)


all: mopboot 
archonly: mopbootx diskbootx

# This target should re-compile anything that's changed
mopboot: vmlinux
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
mopbootx: linkonly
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
diskboot: vmlinux
	$(OBJCOPY) vmlinux -O binary vmlinux.bin
	$(MKBOOTBLK) vmlinux.bin > vmlinux.dsk
	cat vmlinux.bin >> vmlinux.dsk
	@echo " "
	@echo "      Dont forget to set the kernel command line with"
	@echo "   " $(SETCMDLINE)
	@echo " "


# ... and this one only rebuilds stuff in arch/vax
diskbootx: linkonly
	$(OBJCOPY) vmlinux -O binary vmlinux.bin
	$(MKBOOTBLK) vmlinux.bin > vmlinux.dsk
	cat vmlinux.bin >> vmlinux.dsk
	@echo " "
	@echo "      Dont forget to set the kernel command line with"
	@echo "   " $(SETCMDLINE)
	@echo " "

linkonly: FORCE $(ARCHDIRS) $(TOOLSDIR)
	@$(call rule_link_vmlinux)

dep:

fastdep:

archclean:
	rm -f vmlinux.* vmlinux
	cd $(TOPDIR)/arch/vax ; rm -f *.out TEST.BIN TEST.SYS header.bin
	cd $(TOOLSDIR) ; rm -f setcmdline showcmdline mkbootblk
	
archmrproper:

archdep:

clean:  archclean
