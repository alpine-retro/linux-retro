
EXTRA_TARGETS := mkbootblk setcmdline showcmdline

host-progs := mkbootblk setcmdline

$(obj)/showcmdline: $(obj)/setcmdline
	ln -f $< $@

include $(TOPDIR)/Rules.make

