
host-progs := mkbootblk setcmdline

all: $(host-progs)

showcmdline: setcmdline
	ln -f $< $@

include $(TOPDIR)/Rules.make

