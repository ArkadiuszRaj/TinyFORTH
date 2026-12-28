# On-board timing of TinyForth, linked with SafeEmbeddedLibrary only (plus the
# compiler's libgcc): no newlib, no libstdc++. Uses the startup, CMSIS, linker scripts and
# SystemInit (max HCLK, flash wait states, ICACHE) of SafeEmbeddedLibrary's
# test/hwver BSP, and its tools to flash the image and read the VCP.
#   make BOARD=h503 OPT=-Os            build only
#   make BOARD=h503 OPT=-Os SN=... run flash, then print the report
# BOARD: h503 (Nucleo-H503RB), h533 (Nucleo-H533RE), g0b1 (Nucleo-G0B1RE), g071.

SEL_DIR ?= ../../../SafeEmbeddedLibrary
BOARD   ?= h503
OPT     ?= -Os
PREFIX  ?= /usr/bin/arm-none-eabi-

BSP := $(SEL_DIR)/test/hwver/bsp
HW  := $(SEL_DIR)/modules/uf2-bootloader/firmware/hwconf

ifeq ($(BOARD),h503)
  CPU := cortex-m33
  DEF := STM32H503xx
  LD  := $(BSP)/STM32H503RB_FLASH.ld
else ifeq ($(BOARD),h533)
  CPU := cortex-m33
  DEF := STM32H533xx
  LD  := $(BSP)/STM32H533xE_FLASH.ld
else ifeq ($(BOARD),g0b1)
  CPU := cortex-m0plus
  DEF := STM32G0B1xx
  LD  := $(BSP)/g0/STM32G0B1RE_FLASH.ld
else ifeq ($(BOARD),g071)
  CPU := cortex-m0plus
  DEF := STM32G071xx
  LD  := $(BSP)/g0/STM32G071RB_FLASH.ld
else
  $(error unknown BOARD $(BOARD))
endif

ifeq ($(CPU),cortex-m33)
  SRCS := $(BSP)/startup_stm32h533xx.s $(BSP)/system_stm32h5xx.c
  INC  := -I$(BSP)/CMSIS/Include -I$(BSP)/CMSIS/Device/ST/STM32H5xx/Include
  STD  := $(SEL_DIR)/src/arch/arm/m-profile/thumb2/stdlib
  SELSRCS := $(STD)/lib.mem.S $(STD)/lib.string.S
else
  SRCS := $(BSP)/g0/startup_stm32$(BOARD)xx.s $(BSP)/g0/system_stm32g0xx.c
  INC  := -I$(BSP)/CMSIS/Include -I$(BSP)/g0/CMSIS/Device/ST/STM32G0xx/Include
  SELSRCS := $(SEL_DIR)/src/arch/arm/m-profile/m0/lib.mem.cpp
endif

OUT   := build/$(BOARD)$(OPT)
FLAGS := -mcpu=$(CPU) -mthumb -mfloat-abi=soft -D$(DEF) -ffunction-sections -fdata-sections
CXXFLAGS := $(FLAGS) $(OPT) -std=c++23 -fno-exceptions -fno-rtti -fno-unwind-tables \
            -fno-threadsafe-statics -Wall -Wextra -I../.. -I$(SEL_DIR)/include -I$(OUT) $(INC)

.PHONY: all run clean
all: $(OUT)/bench.bin

$(OUT)/clockgen_values.h:
	mkdir -p $(OUT)
	python3 $(SEL_DIR)/modules/HAL/tools/gen_clocks.py $(HW)/nucleo-$(BOARD)/mcu_clocks.yaml --c-output $@

$(OUT)/core.inc: ../../TinyForth-core.fth ../../TinyForth-loop.fth
	mkdir -p $(OUT)
	{ printf 'R"forth('; cat $^; printf ')forth"\n'; } > $@

$(OUT)/bench.elf: bench.cpp ../../TinyForth.hpp $(OUT)/core.inc $(OUT)/clockgen_values.h $(SRCS) $(SELSRCS)
	$(PREFIX)gcc $(FLAGS) -Os -I$(OUT) $(INC) -c $(filter %.c,$(SRCS)) -o $(OUT)/system.o
	$(PREFIX)gcc $(FLAGS) -c $(filter %.s,$(SRCS)) -o $(OUT)/startup.o
	$(PREFIX)g++ $(CXXFLAGS) -c bench.cpp -o $(OUT)/bench.o
	rm -f $(OUT)/sel_*.o
	for f in $(SELSRCS); do $(PREFIX)g++ $(FLAGS) -Os -fno-exceptions -fno-rtti \
	    -I$(SEL_DIR)/include -c $$f -o $(OUT)/sel_$$(basename $$f).o || exit 1; done
	$(PREFIX)g++ $(FLAGS) -T $(LD) -nostdlib -Wl,--gc-sections -Wl,-Map=$(OUT)/bench.map \
	    $(OUT)/startup.o $(OUT)/system.o $(OUT)/bench.o $(OUT)/sel_*.o -lgcc -o $@
	$(PREFIX)size $@

$(OUT)/bench.bin: $(OUT)/bench.elf
	$(PREFIX)objcopy -O binary $< $@

run: $(OUT)/bench.bin
	python3 $(SEL_DIR)/tools/hwver_run.py --sn $(SN) --firmware $< --variant $(BOARD) --timeout 60

clean:
	rm -rf build
