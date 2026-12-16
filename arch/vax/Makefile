# SPDX-License-Identifier: GPL-2.0
#
# VAX-specific build flags and object lists.
#
# This file is included by the top-level Makefile after the generic flags
# have been set up.

KBUILD_DEFCONFIG := defconfig

# The restored 2.6-era code was deliberately built at -O1; keep that until
# the port is known to be correct at -O2 again.
KBUILD_CFLAGS := $(subst -O2,-O1,$(KBUILD_CFLAGS))
KBUILD_CFLAGS += -pipe -mgnu -fno-pic -fno-strict-aliasing

# GCC turns a chain of equality tests into a bit test whose shift count is
# the value under test, and the loop invariant motion pass may then hoist
# that shift out of the range check that guards it.  A shift count of 32 or
# more raises a reserved operand fault on the VAX instead of being ignored,
# so keep the pass from moving those shifts out of their guard.
KBUILD_CFLAGS += -fno-move-loop-invariants
KBUILD_AFLAGS += -mgnu

core-y		+= arch/vax/boot/ arch/vax/kernel/ arch/vax/mm/
libs-y		+= arch/vax/lib/

tools-dir	:= arch/vax/tools
MKBOOTBLK	:= $(objtree)/$(tools-dir)/mkbootblk
SETCMDLINE	:= $(objtree)/$(tools-dir)/setcmdline

all: vmlinux

# Both images are a 512 byte boot block followed by the raw kernel.
# TODO: move the image generation into arch/vax/boot/Makefile once the
# boot path has been ported.
quiet_cmd_vmlinux.bin = OBJCOPY $@
      cmd_vmlinux.bin = $(OBJCOPY) -O binary -R .note -R .comment -S $< $@

$(objtree)/vmlinux.bin: vmlinux FORCE
	$(call if_changed,vmlinux.bin)

quiet_cmd_setcmd = SETCMD  $@
      cmd_setcmd = $(SETCMDLINE) $@ "$(CONFIG_CMDLINE)"

quiet_cmd_mksys = MKSYS   $@
      cmd_mksys = dd if=/dev/zero bs=512 count=1 of=$@ 2>/dev/null && \
		  cat $< >> $@

mopboot: $(objtree)/vmlinux.SYS

$(objtree)/vmlinux.SYS: $(objtree)/vmlinux.bin FORCE
	$(Q)$(MAKE) $(build)=$(tools-dir)
	$(call if_changed,mksys)
	$(call if_changed,setcmd)

quiet_cmd_mkdsk = MKDSK   $@
      cmd_mkdsk = $(MKBOOTBLK) $< > $@ && cat $< >> $@

diskboot: $(objtree)/vmlinux.dsk

$(objtree)/vmlinux.dsk: $(objtree)/vmlinux.bin FORCE
	$(Q)$(MAKE) $(build)=$(tools-dir)
	$(call if_changed,mkdsk)
	$(call if_changed,setcmd)

define archhelp
  echo  '* vmlinux         - raw ELF kernel'
  echo  '* mopboot         - MOP bootable image ($(objtree)/vmlinux.SYS)'
  echo  '* diskboot        - boot block image ($(objtree)/vmlinux.dsk)'
endef
