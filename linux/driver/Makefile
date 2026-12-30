# SPDX-License-Identifier: GPL-2.0-only
# On the Raspberry Pi: make
# On a PC: make KDIR=/path/to/kernel/build ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
KDIR ?= /lib/modules/$(shell uname -r)/build

all clean modules_install:
	$(MAKE) -C $(KDIR) M=$(CURDIR) $(if $(filter all,$@),modules,$@)

.PHONY: all clean modules_install
