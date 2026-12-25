CC ?= gcc
CFLAGS ?= -std=c11 -O1 -g -Wall -Wextra -Wno-unused-parameter
ROOT := ..
BUILD := build

CPPFLAGS += \
  -I. \
  -Istubs \
  -I$(ROOT)/firmware/App/Common/inc \
  -I$(ROOT)/firmware/App/FlightStateMachine/inc \
  -I$(ROOT)/firmware/App/Telemetry/inc \
  -I$(ROOT)/firmware/Drivers/CanSat/inc \
  -I$(ROOT)/firmware/Drivers/CanSat/third_party/bme68x

TEST_SRCS := \
  test_main.c \
  stub_hal.c \
  fake_devices.c \
  test_state.c \
  test_serializer.c \
  test_queues.c \
  test_logging.c \
  test_gnss_radio.c \
  test_frame.c \
  test_hardware.c \
  test_servo.c \
  test_app.c

APP_SRCS := \
  $(ROOT)/firmware/App/FlightStateMachine/src/cansat_state.c \
  $(ROOT)/firmware/App/FlightStateMachine/src/cansat_actuator.c \
  $(ROOT)/firmware/App/FlightStateMachine/src/cansat_app.c \
  $(ROOT)/firmware/App/Common/src/cansat_frame.c \
  $(ROOT)/firmware/App/Common/src/cansat_hardware_checks.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_telemetry_format.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_tx_queue.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_event_queue.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_init_failure.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_event_log.c \
  $(ROOT)/firmware/App/Telemetry/src/cansat_csv_log.c \
  $(ROOT)/firmware/Drivers/CanSat/src/max_m10s.c \
  $(ROOT)/firmware/Drivers/CanSat/src/radio.c \
  $(ROOT)/firmware/Drivers/CanSat/src/servo.c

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

clean:
	rm -rf $(BUILD) run_tests

.PHONY: all test clean
