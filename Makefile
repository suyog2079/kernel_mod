# Makefile for null_tracked kernel module
#
# Usage:
#   make              — build the module against the running kernel
#   make KDIR=...     — build against a specific kernel source tree
#   make clean        — remove build artefacts

obj-m := null_tracked.o

# Default: build against the currently running kernel
KDIR  ?= /lib/modules/$(shell uname -r)/build
PWD   := $(shell pwd)

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

# ── Convenience targets ──────────────────────────────────────────────

install: all
	sudo insmod null_tracked.ko
	@echo ""
	@echo "Loaded! Device node:  /dev/null_tracked"
	@echo "Sysfs counter:        /sys/class/misc/null_tracked/bytes_consumed"
	@echo "Procfs counter:       /proc/null_tracked"

uninstall:
	sudo rmmod null_tracked
	@echo "Module unloaded."

test: install
	@echo "--- Writing 'Hello, null_tracked!' ---"
	echo "Hello, null_tracked!" | sudo tee /dev/null_tracked > /dev/null
	@echo ""
	@echo "--- Bytes consumed (device read) ---"
	cat /dev/null_tracked
	@echo "--- Bytes consumed (sysfs) ---"
	cat /sys/class/misc/null_tracked/bytes_consumed
	@echo "--- Bytes consumed (procfs) ---"
	cat /proc/null_tracked

.PHONY: all clean install uninstall test
