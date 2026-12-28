# Nuts board firmware (CH32V307VCT6).
#
#   git clone --depth 1 https://github.com/openwch/ch32v307 ~/ch32v307
#   make SDK=~/ch32v307                 Nuts board (25 MHz crystal)
#   make SDK=~/ch32v307 XTAL_MHZ=8      WCH evaluation board (8 MHz crystal)
#
# Needs a bare-metal RISC-V GCC with rv32imac multilibs and picolibc
# (Debian/Ubuntu: gcc-riscv64-unknown-elf picolibc-riscv64-unknown-elf).

SDK    ?= $(HOME)/ch32v307
# crystal: 25 (Nuts board) or 8 (WCH evaluation boards)
XTAL_MHZ ?= 25
CROSS  ?= riscv64-unknown-elf-
BUILD  ?= build

WCH    := $(SDK)/EVT/EXAM/SRC
WCHETH := $(SDK)/EVT/EXAM/ETH/MAC_RAW/User

SRC := main.c hal_ch32v307.c system_nuts.c usb_cdc.c usb_desc.c hostlink.c string_strict.c \
       $(wildcard ../../instrument/*.c) $(wildcard ../../instrument/net/*.c) \
       $(wildcard ../../nuts/proto/*.c) \
       $(WCH)/Core/core_riscv.c \
       $(addprefix $(WCH)/Peripheral/src/ch32v30x_, \
           adc.c dbgmcu.c dma.c eth.c flash.c gpio.c misc.c rcc.c rng.c usart.c)
ASM := $(WCH)/Startup/startup_ch32v30x_D8C.S

ARCH   := -march=rv32imac_zicsr_zifencei -mabi=ilp32 -mstrict-align -msmall-data-limit=8
CFLAGS := $(ARCH) -Os -g -std=gnu11 -DHSE_VALUE=$(XTAL_MHZ)000000 -ffunction-sections -fdata-sections -fno-common \
          -Wall -Wextra \
          -I. -I$(WCH)/Core -I$(WCH)/Peripheral/inc -I$(WCHETH) \
          --specs=picolibc.specs
# WCH's library is not warning clean; keep our own code strict
OURS   := -Werror
LDFLAGS := $(ARCH) -nostartfiles -T nuts.ld -Wl,--gc-sections -Wl,-Map=$(BUILD)/nuts.map \
           --specs=picolibc.specs

OBJ := $(patsubst %,$(BUILD)/%.o,$(notdir $(SRC) $(ASM)))
DEPS := $(OBJ:.o=.d)
vpath %.c $(sort $(dir $(SRC)))
vpath %.S $(dir $(ASM))

all: $(BUILD)/nuts.bin
	@$(CROSS)size $(BUILD)/nuts.elf

$(BUILD)/nuts.bin: $(BUILD)/nuts.elf
	$(CROSS)objcopy -O binary $< $@

$(BUILD)/nuts.elf: $(OBJ) nuts.ld
	$(CROSS)gcc $(LDFLAGS) -o $@ $(OBJ)

$(BUILD)/string_strict.c.o: string_strict.c | $(BUILD)
	$(CROSS)gcc $(CFLAGS) $(OURS) -MMD -MP -fno-builtin -c -o $@ $<

$(BUILD)/%.c.o: %.c | $(BUILD)
	$(CROSS)gcc $(CFLAGS) $(if $(findstring $(SDK),$(abspath $<)),-w,$(OURS)) -MMD -MP -c -o $@ $<

$(BUILD)/%.S.o: %.S | $(BUILD)
	$(CROSS)gcc $(ARCH) -c -o $@ $<

-include $(DEPS)

$(BUILD):
	mkdir -p $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
