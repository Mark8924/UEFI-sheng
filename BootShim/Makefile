# SPDX-License-Identifier: MIT
# Build standalone BootShim.Dualboot.bin for Xiaomi Pad 6S Pro (sheng / SM8550)
FD_BASE ?= 0xA7100000
FD_SIZE ?= 0x00300000

CROSS_COMPILE ?= aarch64-linux-gnu-
CC      ?= $(CROSS_COMPILE)gcc
OBJCOPY ?= $(CROSS_COMPILE)objcopy
OBJDUMP ?= $(CROSS_COMPILE)objdump

CFLAGS := -DFD_BASE=$(FD_BASE) -DFD_SIZE=$(FD_SIZE) -nostdlib -nostdinc -Wl,-e,_Head -Wl,-Ttext=0x0 -Wl,--build-id=none

.PHONY: all clean dump

all: BootShim.Dualboot.bin

BootShim.Dualboot.elf: BootShim.Dualboot.S
	$(CC) $(CFLAGS) -o $@ $<

BootShim.Dualboot.bin: BootShim.Dualboot.elf
	$(OBJCOPY) -O binary $< $@

dump: BootShim.Dualboot.elf
	$(OBJDUMP) -d -s $<

clean:
	rm -f BootShim.Dualboot.elf BootShim.Dualboot.bin
