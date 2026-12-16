# The module kit's rules, for a module in C. A module's Makefile sets MODULE, its name, and
# MODULE_SOURCES, its C files, then includes this file. It builds:
# - build/$(MODULE)-module.bin, the image linked at MODULE_BASE, the slot's start unless given;
# - build/$(MODULE)-moved.bin, the same linked 256 bytes higher, which package.py compares with it
#   to find the longwords that hold addresses;
# - build/$(MODULE)-package.bin, the package, with that list after the image, so that the host's
#   sh1_package_move() can move it anywhere in the slot.
# Uses an SH-1 GCC, sh-elf- from the demo's Dockerfile or PREFIX naming another, and Python 3,
# PYTHON naming another. That image has no Python: make the two .bin there, then make the package on
# a host with Python.

KIT := $(dir $(lastword $(MAKEFILE_LIST)))
PREFIX ?= sh-elf-
PYTHON ?= python3
MODULE_BASE ?= 0x0907c000

# SH-1 code, freestanding, r14 left alone, and no library: a link error names any call to libgcc,
# whose 64-bit and float routines use r14
MODULE_CFLAGS = -m1 -O2 -std=gnu11 -Wall -Wextra -ffreestanding -fno-builtin -nostdlib -ffixed-r14 \
	-fomit-frame-pointer -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables \
	-fstack-usage -I$(KIT)
MODULE_LDFLAGS = -m1 -nostdlib -T $(KIT)module.ld -Wl,--no-relax,--no-warn-rwx-segments
MODULE_OBJECTS = build/module-entry.o $(MODULE_SOURCES:%.c=build/%.o)

build/$(MODULE)-package.bin: build/$(MODULE)-module.bin build/$(MODULE)-moved.bin $(KIT)../../tools/package.py
	$(PYTHON) $(KIT)../../tools/package.py $< $@ --moved build/$(MODULE)-moved.bin

build/$(MODULE)-module.bin build/$(MODULE)-moved.bin: build/%.bin: build/%.elf
	$(PREFIX)objcopy -O binary -j .image $< $@

build/$(MODULE)-module.elf: $(MODULE_OBJECTS) $(KIT)module.ld
	$(PREFIX)gcc $(MODULE_LDFLAGS) -Wl,--defsym=module_base=$(MODULE_BASE) -o $@ $(MODULE_OBJECTS)

build/$(MODULE)-moved.elf: $(MODULE_OBJECTS) $(KIT)module.ld
	$(PREFIX)gcc $(MODULE_LDFLAGS) -Wl,--defsym=module_base=$$(($(MODULE_BASE) + 0x100)) \
		-o $@ $(MODULE_OBJECTS)

build/module-entry.o: $(KIT)module.s
	mkdir -p build
	$(PREFIX)as --big --isa=sh -o $@ $<

build/%.o: %.c $(KIT)module.h
	mkdir -p build
	$(PREFIX)gcc $(MODULE_CFLAGS) $(MODULE_DEFINES) -c -o $@ $<

.SECONDARY:
