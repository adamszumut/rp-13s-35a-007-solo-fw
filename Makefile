# bms_custom — 48V BMS onallo (CAN nelkuli, alvo) firmware (STM32F072CB, HAL nelkul)
# Build (PowerShell):  & "C:\ST\STM32CubeCLT_1.23.0\Make\bin\make.exe"
# vagy Git Bash-bol, ha a CLT bin a PATH-on van:  make

# Az STM32CubeCLT helye (felulirhato: make CLT=/opt/st/stm32cubeclt). Ha az arm-none-eabi-gcc
# mar a PATH-on van: make GCCBIN= PROG=STM32_Programmer_CLI
CLT     ?= C:/ST/STM32CubeCLT_1.23.0
GCCBIN  ?= $(CLT)/GNU-tools-for-STM32/bin
ifeq ($(GCCBIN),)
CC      := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
SIZE    := arm-none-eabi-size
else
CC      := $(GCCBIN)/arm-none-eabi-gcc
OBJCOPY := $(GCCBIN)/arm-none-eabi-objcopy
SIZE    := $(GCCBIN)/arm-none-eabi-size
endif
PROG    ?= $(CLT)/STM32CubeProgrammer/bin/STM32_Programmer_CLI

TARGET  := bms_custom
BUILD   := build
LD      := stm32f072cb.ld
SRC     := src/startup.c src/sys.c src/flash.c src/config.c src/pwr.c src/i2c.c \
           src/bq.c src/bqparam.c src/chg.c src/ui.c src/console.c src/fault.c src/soc.c src/disp.c src/spiflash.c src/log.c src/q15.c src/wdg.c src/health.c src/main.c

CFLAGS  := -mcpu=cortex-m0 -mthumb -std=c11 -Os -Wall -Wextra \
           -ffreestanding -nostartfiles -ffunction-sections -fdata-sections
LDFLAGS := -Wl,--gc-sections -T $(LD) -Wl,-Map=$(BUILD)/$(TARGET).map

all: $(BUILD)/$(TARGET).bin

$(BUILD)/$(TARGET).elf: $(SRC) $(wildcard src/*.h) $(LD)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRC)
	$(SIZE) $@

%.bin: %.elf
	$(OBJCOPY) -O binary $< $@
	$(OBJCOPY) -O ihex   $< $(basename $<).hex

# Flash (ST-Link SWD). Az ELSO flash elott RDP-feloldas kell — lasd FLASHELES.md (a gyari FW torlodik!).
flash: $(BUILD)/$(TARGET).bin
	"$(PROG)" -c port=SWD mode=UR -w $(BUILD)/$(TARGET).hex -v -rst

clean:
	rm -rf $(BUILD)

.PHONY: all flash clean
