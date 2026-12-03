# SPDX-License-Identifier: GPL-2.0
##################################################
#
# Makefile for 68000 core based cpus
#
# 2012.10.21, Luis Alves <ljalvs@gmail.com>
#             Merged all 68000 based cpu's config
#             files into a single directory.
#

ifndef CONFIG_X68K

# 68328, 68EZ328, 68VZ328

obj-y			+= entry.o ints.o timers.o m68328.o
obj-$(CONFIG_ROM)	+= romvec.o

obj-$(CONFIG_DRAGEN2)	+= dragen2.o
obj-$(CONFIG_UCSIMM)	+= ucsimm.o
obj-$(CONFIG_UCDIMM)	+= ucsimm.o

obj-y			+= head.o

else

# X68000
# Machine specific code lives in arch/m68k/x68k/; only the shared
# 68000 entry and startup code is built here.

obj-y			+= entry.o timers.o
obj-y			+= head.o

endif
