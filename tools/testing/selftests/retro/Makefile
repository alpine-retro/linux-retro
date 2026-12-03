# SPDX-License-Identifier: GPL-2.0
SUBDIRS := atomic exception timer irq dma serial framebuffer storage cjk benchmark

TEST_PROGS := run.sh

include ../lib.mk

all:
	@for DIR in $(SUBDIRS); do		\
		BUILD_TARGET=$(OUTPUT)/$$DIR;	\
		mkdir $$BUILD_TARGET -p;	\
		$(MAKE) OUTPUT=$$BUILD_TARGET -C $$DIR $@; \
	done

override define INSTALL_RULE
	mkdir -p $(INSTALL_PATH)
	install -t $(INSTALL_PATH) $(TEST_PROGS)

	@for SUBDIR in $(SUBDIRS); do \
		BUILD_TARGET=$(OUTPUT)/$$SUBDIR;	\
		mkdir $$BUILD_TARGET -p;	\
		$(MAKE) OUTPUT=$$BUILD_TARGET -C $$SUBDIR INSTALL_PATH=$(INSTALL_PATH)/$$SUBDIR install; \
	done;
endef

override define CLEAN
	@for DIR in $(SUBDIRS); do		\
		BUILD_TARGET=$(OUTPUT)/$$DIR;	\
		mkdir $$BUILD_TARGET -p;	\
		$(MAKE) OUTPUT=$$BUILD_TARGET -C $$DIR $@; \
	done
endef
