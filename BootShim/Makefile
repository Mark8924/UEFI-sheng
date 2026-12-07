# SPDX-License-Identifier: MIT
# Build standalone BootShim.Dualboot.bin for Xiaomi Pad 6S Pro (sheng / SM8550)
FD_BASE ?= 0xA7100000
FD_SIZE ?= 0x00300000

CROSS_COMPILE ?= aarch64-linux-gnu-
AARCH64_CC      ?= $(CROSS_COMPILE)gcc
AARCH64_OBJCOPY ?= $(CROSS_COMPILE)objcopy
AARCH64_OBJDUMP ?= $(CROSS_COMPILE)objdump

CFLAGS := -DFD_BASE=$(FD_BASE) -DFD_SIZE=$(FD_SIZE) -nostdlib -nostdinc -no-pie -Wl,-N -Wl,-e,_Head -Wl,-Ttext=0x0 -Wl,--build-id=none

.PHONY: all clean dump

all: BootShim.Dualboot.bin

BootShim.Dualboot.elf: BootShim.Dualboot.S
	$(AARCH64_CC) $(CFLAGS) -o $@ $<

BootShim.Dualboot.bin: BootShim.Dualboot.elf
	$(AARCH64_OBJCOPY) -O binary $< $@

dump: BootShim.Dualboot.elf
	$(AARCH64_OBJDUMP) -d -s $<

clean:
	rm -f BootShim.Dualboot.elf BootShim.Dualboot.bin
