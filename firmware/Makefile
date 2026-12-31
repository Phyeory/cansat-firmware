# GCC build for the STM32G491 CanSat firmware.
# Run from this directory (`make`) or from the repository root
# (`./build_firmware.sh`). Output: build/cansat.elf/.hex/.bin.

CROSS_COMPILE ?= arm-none-eabi-
CC       := $(CROSS_COMPILE)gcc
OBJCOPY  := $(CROSS_COMPILE)objcopy
SIZE     := $(CROSS_COMPILE)size
DFU_UTIL ?= dfu-util

BUILD_DIR ?= build
TARGET    ?= cansat

CPU_FLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

DEFINES := -DUSE_HAL_DRIVER -DSTM32G491xx

INCLUDES := \
  -ICore/Inc \
  -IApp/Common/inc \
  -IApp/FlightStateMachine/inc \
  -IApp/Telemetry/inc \
  -IDrivers/CanSat/inc \
  -IDrivers/CanSat/third_party/bme68x \
  -IDrivers/STM32G4xx_HAL_Driver/Inc \
  -IDrivers/STM32G4xx_HAL_Driver/Inc/Legacy \
  -IDrivers/CMSIS/Device/ST/STM32G4xx/Include \
  -IDrivers/CMSIS/Include

CFLAGS := $(CPU_FLAGS) -std=c11 -O2 -g3 \
  -Wall -Wextra -Wno-unused-parameter \
  -ffunction-sections -fdata-sections -fno-common \
  $(DEFINES) $(INCLUDES)

ASFLAGS := $(CPU_FLAGS) -g3

LDFLAGS := $(CPU_FLAGS) -nostartfiles \
  -T stm32g491xx_flash.ld \
  -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref \
  -Wl,--gc-sections \
  -Wl,--print-memory-usage \
  --specs=nano.specs \
  -Wl,--start-group -lc -lm -Wl,--end-group

CORE_SRCS := \
  Core/Src/main.c \
  Core/Src/stm32g4xx_hal_msp.c \
  Core/Src/stm32g4xx_it.c \
  Core/Src/system_stm32g4xx.c \
  syscalls.c

APP_SRCS := $(sort $(wildcard App/Common/src/*.c App/FlightStateMachine/src/*.c App/Telemetry/src/*.c))

DRIVER_SRCS := $(sort $(wildcard Drivers/CanSat/src/*.c)) \
  Drivers/CanSat/third_party/bme68x/bme68x.c

HAL_SRCS := \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_cortex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_dma.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_dma_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_exti.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_flash.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_flash_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_flash_ramfunc.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_gpio.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_i2c.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_i2c_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_pcd.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_pcd_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_pwr.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_pwr_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_rcc.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_rcc_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_spi.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_spi_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_tim.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_tim_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_uart.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_hal_uart_ex.c \
  Drivers/STM32G4xx_HAL_Driver/Src/stm32g4xx_ll_usb.c

STARTUP_SRC := startup_stm32g491xx_gcc.s

C_SRCS := $(CORE_SRCS) $(APP_SRCS) $(DRIVER_SRCS) $(HAL_SRCS)
C_OBJS := $(patsubst %.c,$(BUILD_DIR)/obj/%.o,$(C_SRCS))
ASM_OBJS := $(patsubst %.s,$(BUILD_DIR)/obj/%.o,$(STARTUP_SRC))
ELF := $(BUILD_DIR)/$(TARGET).elf
HEX := $(BUILD_DIR)/$(TARGET).hex
BIN := $(BUILD_DIR)/$(TARGET).bin

.PHONY: all elf hex bin size dfu clean

all: $(BIN) $(HEX)
	@$(SIZE) $(ELF)
	@echo "Built $(ELF)"
	@echo "      $(HEX)"
	@echo "      $(BIN)"

elf: $(ELF)
hex: $(HEX)
bin: $(BIN)

$(ELF): $(C_OBJS) $(ASM_OBJS) stm32g491xx_flash.ld
	$(CC) $(LDFLAGS) $(C_OBJS) $(ASM_OBJS) -o $@

$(HEX): $(ELF)
	$(OBJCOPY) -O ihex $< $@

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/obj/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/obj/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

size: $(ELF)
	$(SIZE) $(ELF)

# Put the board in DFU mode (BOOT0 high + reset) before running this.
dfu: $(BIN)
	$(DFU_UTIL) -a 0 -s 0x08000000:leave -D $(BIN)

clean:
	rm -rf $(BUILD_DIR)