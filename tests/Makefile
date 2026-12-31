CC ?= gcc
CFLAGS ?= -std=c11 -O1 -g -Wall -Wextra -Wno-unused-parameter
ROOT := ..
# Gas pipeline configuration under test:
#   iaq     = Bosch BSEC library with its air-quality solution (the default)
#   classes = Bosch BSEC library with its gas-scan solution
#   scan    = no BSEC library: the Bosch heater profile alone
GAS_BUILD ?= iaq
BUILD := build/$(GAS_BUILD)

CPPFLAGS += \
  -I. \
  -Istubs \
  -I$(ROOT)/firmware/App/Common/inc \
  -I$(ROOT)/firmware/App/FlightStateMachine/inc \
  -I$(ROOT)/firmware/App/Telemetry/inc \
  -I$(ROOT)/firmware/Drivers/CanSat/inc \
  -I$(ROOT)/firmware/Drivers/CanSat/third_party/bme68x

# The BSEC builds use the hand-written test double in stubs/bsec. The scan
# build has no bsec_interface.h on the path, so the pipeline must fall back.
ifeq ($(GAS_BUILD),classes)
CPPFLAGS += -Istubs/bsec -DCANSAT_GAS_BSEC_SOLUTION=2U
BSEC_TEST_SRCS := fake_bsec.c
else ifeq ($(GAS_BUILD),scan)
BSEC_TEST_SRCS :=
else
CPPFLAGS += -Istubs/bsec
BSEC_TEST_SRCS := fake_bsec.c
endif

TEST_SRCS := \
  test_main.c \
  stub_hal.c \
  fake_devices.c \
  $(BSEC_TEST_SRCS) \
  test_gas.c \
  test_state.c \
  test_serializer.c \
  test_protocol.c \
  test_queues.c \
  test_logging.c \
  test_gnss_radio.c \
  test_frame.c \
  test_hardware.c \
  test_servo.c \
  test_usb.c \
  test_app.c

APP_SRCS := \
  $(ROOT)/firmware/App/FlightStateMachine/src/cansat_state.c \
  $(ROOT)/firmware/App/FlightStateMachine/src/cansat_actuator.c \
  $(ROOT)/firmware/App/FlightStateMachine/src/cansat_app.c \
  $(ROOT)/firmware/App/Common/src/cansat_frame.c \
  $(ROOT)/firmware/App/Common/src/cansat_hardware_checks.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_telemetry_format.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_protocol.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_tx_queue.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_event_queue.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_init_failure.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_event_log.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_csv_log.c \
  $(ROOT)/firmware/Drivers/CanSat/src/max_m10s.c \
  $(ROOT)/firmware/Drivers/CanSat/src/radio.c \
  $(ROOT)/firmware/Drivers/CanSat/src/servo.c \
  $(ROOT)/firmware/Drivers/CanSat/src/cansat_gas.c \
  $(ROOT)/firmware/Drivers/CanSat/src/cansat_link.c \
  $(ROOT)/firmware/Drivers/CanSat/src/usb_serial.c

OBJS := $(addprefix $(BUILD)/,$(notdir $(TEST_SRCS:.c=.o) $(APP_SRCS:.c=.o)))

all: $(BUILD)/run_tests

$(BUILD)/run_tests: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: $(ROOT)/firmware/App/Common/src/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: $(ROOT)/firmware/App/FlightStateMachine/src/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: $(ROOT)/firmware/App/Telemetry/src/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: $(ROOT)/firmware/Drivers/CanSat/src/%.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $(BUILD)

test: $(BUILD)/run_tests
	./$(BUILD)/run_tests

# Every gas pipeline configuration, one after the other.
test-all:
	@status=0; for config in scan iaq classes; do \
	  echo "-- gas pipeline: $$config"; \
	  $(MAKE) --no-print-directory GAS_BUILD=$$config test || status=1; \
	done; exit $$status

clean:
	rm -rf build run_tests

.PHONY: all test test-all clean
