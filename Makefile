CROSS ?= arm-none-eabi-
CC := $(CROSS)gcc
AS := $(CROSS)as
CFLAGS := -mcpu=arm7tdmi -Os -ffreestanding -fno-strict-aliasing -fwrapv \
          -fno-jump-tables -Wall -Wextra -Isrc/gameplay -MMD -MP
C_SOURCES := $(wildcard src/core/*.c src/gameplay/*.c src/gba/*.c)
ASM_SOURCES := $(wildcard src/core/*.s src/gameplay/*.s src/gba/*.s)
OBJECTS := $(patsubst src/%.c,build/%.o,$(C_SOURCES)) \
           $(patsubst src/%.s,build/%.asm.o,$(ASM_SOURCES))

.PHONY: all clean
all: $(OBJECTS)

build/gba/fast_ram.o build/gba/library.o build/gba/float.o build/gba/modulo_fit.o: MODE = -marm
MODE = -mthumb

build/%.o: src/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(MODE) -c $< -o $@

build/%.asm.o: src/%.s Makefile
	@mkdir -p $(@D)
	$(AS) -mcpu=arm7tdmi $< -o $@

clean:
	rm -rf build

-include $(OBJECTS:.o=.d)
