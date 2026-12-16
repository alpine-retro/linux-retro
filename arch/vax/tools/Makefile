# SPDX-License-Identifier: GPL-2.0
#
# Host programs used to turn vmlinux into a bootable VAX image.

hostprogs	:= mkbootblk setcmdline
always-y	:= $(hostprogs) showcmdline

quiet_cmd_showcmdline = LN      $@ -> $<
      cmd_showcmdline = ln -f $< $@

$(obj)/showcmdline: $(obj)/setcmdline FORCE
	$(call if_changed,showcmdline)
