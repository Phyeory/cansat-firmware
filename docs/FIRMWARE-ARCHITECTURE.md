# Firmware architecture and module ownership

## Purpose and current status

This document records the structure of the live CanSat firmware on the STM32G491. `firmware/Core/Src/main.c` initializes the HAL and peripherals, brings up the application, and runs the cooperative update loop. Sensor and actuator drivers, the flight state machine, telemetry, radio, and SD logging live under `firmware/App/` and `firmware/Drivers/CanSat/`, with host tests under `tests/`.

The architecture separates **board startup/orchestration**, **hardware drivers**, **flight application logic**, and the **ground-station receiver**. The ground station is not firmware running on the CanSat.

## Proposed firmware layout

```text
firmware/
├── CansatMX.ioc                     # CubeMX pin/peripheral configuration
├── Core/
│   ├── Inc/                         # CubeMX-generated/shared MCU declarations
│   └── Src/
│       ├── main.c                   # Startup, initialization, top-level scheduling
│       ├── stm32g4xx_hal_msp.c       # HAL low-level peripheral/pin setup
│       └── stm32g4xx_it.c           # MCU interrupt handlers
├── Drivers/
│   ├── CMSIS/                       # Vendor ARM/STM32 core/device definitions
│   ├── STM32G4xx_HAL_Driver/        # ST vendor HAL implementation
│   └── CanSat/                      # Project-owned hardware drivers (new)
│       ├── inc/                     # Driver interfaces (.h)
│       └── src/                     # Driver implementations (.c)
├── App/                             # Flight application logic (new)
│   ├── Common/                      # Shared frame, status, and application types
│   ├── FlightStateMachine/          # Flight phases, transitions, decisions
│   └── Telemetry/                   # Packet/schema encoding and decoding
├── Makefile                         # GCC firmware build (non-Nix build_firmware.sh / Nix build_firmware_nix.sh)
├── startup_stm32g491xx_gcc.s        # GNU startup file + vector table
├── stm32g491xx_flash.ld             # GCC linker script (flash 0x08000000)
├── syscalls.c                       # Minimal newlib syscall stubs
└── EWARM/                           # IAR project/startup/linker files

tests/                               # Host C unit tests and Python analysis tests
run_tests.sh                         # Runs all host checks (C, pytest, ARM syntax)

ground_station/                      # Host-side receiver/decoder/TUI (Python, see GROUND-STATION.md)
```

The firmware can be built with either toolchain: IAR EWARM uses `EWARM/CansatMX.ewp`; GCC uses `firmware/Makefile`. From the repository root, use `./build_firmware.sh` with a system `arm-none-eabi-gcc`/`make` (install via `./setup_toolchain.sh --install`) or `./build_firmware_nix.sh` for the Nix firmware shell; both output `firmware/build/cansat.bin/.hex/.elf`. Flash over USB DFU with `./flash_firmware.sh` (non-Nix, system `dfu-util`) or `./flash_firmware_nix.sh` (Nix). Any new C source files must be added to the active build configuration (`APP_SRCS`/`DRIVER_SRCS` wildcards cover `App/` and `Drivers/CanSat/`; HAL files are listed explicitly in `firmware/Makefile`, and the IAR project lists files explicitly).

## Responsibilities

### `Core/Src/main.c`: initialization and orchestration

`main.c` owns MCU startup and coordinates the application. It should:

1. Initialize HAL, clocks, GPIO, buses, timers, UART, and other configured peripherals.
2. Initialize the CanSat drivers and application modules.
3. Run the top-level periodic/non-blocking loop: collect or consume sensor samples, update the current frame, call the state machine, execute requested actions, service radio receive/transmit, and log data when implemented.

Keep hardware protocol details and flight transition rules out of `main.c`; it should call module interfaces rather than implement them inline. Preserve CubeMX `USER CODE` sections when regenerating generated files.

### Project-owned drivers: `firmware/Drivers/CanSat/`

This directory contains CanSat-specific hardware access code, such as sensor, servo, radio, ADC, and SD-card drivers. A module's header in `inc/` declares the interface and public types; its implementation in `src/` contains the low-level details.

**Do not place CanSat drivers inside `Drivers/CMSIS/` or `Drivers/STM32G4xx_HAL_Driver/`.** Those directories contain upstream CMSIS and ST HAL code. Mixing application-owned files into them makes vendor updates, CubeMX regeneration, and dependency tracking harder. Keep the vendor directories intact and add a separate project-owned subdirectory such as `Drivers/CanSat/`.

A header is a module contract, not automatic global access. Prefer explicit context/handle arguments and shared data types over mutable globals. Include only the declarations other modules need; keep private helpers and implementation state in the `.c` file.

Project-owned status APIs use the conventions documented in [FIRMWARE-STATUS-CODES.md](FIRMWARE-STATUS-CODES.md); do not apply those conventions to HAL or vendor APIs directly.

### Flight state machine: `firmware/App/FlightStateMachine/`

The state machine owns flight phases, transition rules, and decisions based on current measurements and status. For example, it may decide that an actuator should be enabled or that a telemetry event should be sent. It should not directly manipulate SPI/I²C/UART registers or contain sensor-driver code.

`main.c` calls the state-machine update function with the latest data and time/status. The state machine returns decisions or action requests. The orchestrator then calls the relevant actuator, logging, or communication interface. This makes the logic testable independently of the board. `cansat_state_actions()` maps `DESCENT` to parachute deployment and `LANDING` to fin deployment; `cansat_actuator_apply()` only acts after `cansat_app_arm()` and deployment is idempotent.

Both transitions are confirmed over many samples so that noise and vibration cannot cause them. The thresholds live in `cansat_state.c` (`CANSAT_STATE_ACC_WINDOW`, `CANSAT_STATE_ACC_MISSES`, `apogee_confirm_samples`, `landing_confirm_samples`).

| Transition | Test on each frame | Confirmation |
|---|---|---|
| `ASCENT` → `DESCENT` | is the accelerometer's y acceleration below 0.5 m/s²? A frame without an IMU sample counts as "no" | At least 17 of the last 20 frames must say "yes", and that must hold for 20 frames in a row |
| `DESCENT` → `LANDING` | is the GNSS altitude below ground + 60 m? | 50 frames in a row must say "yes" |

The accelerometer rule is a vote rather than "20 in a row" because one
vibration spike or one skipped sample used to restart the count. With the
vote, up to 3 bad frames in any 20 cost nothing; the second part (holding for
2 s) keeps a signal that keeps crossing the threshold from counting as a
sustained drop. On a clean signal the transition comes 3.9 s after the
acceleration drops (it was 2.0 s). For GNSS a single "yes" in a row already
rides out isolated bad fixes, and voting would fire noticeably earlier while
still descending, so that rule is unchanged except that a frame with no fix
now leaves the count as it is instead of restarting it.

### Gas pipeline: `firmware/Drivers/CanSat/cansat_gas.c`

The pipeline owns the BME688 heater and turns the sensor's readings into
queued heater-step samples and optional BSEC outputs. `cansat_app.c` calls
`cansat_gas_update()` from the main loop (it never blocks), starts it when
the can leaves `ASCENT` and stops it when the state returns to `ASCENT`;
`cansat_frame_capture()` takes at most one queued reading and any new BSEC
output per frame. The Bosch BSEC library is an optional add-in detected with
`__has_include`; when it is absent or fails, the pipeline runs Bosch's heater
profile by itself, so the SD log always carries gas readings. See
[SENSORS.md](SENSORS.md) for the three configurations and
`third_party/bsec2/README.md` for the licence.

### Servo and other actuator drivers

Servo PWM and enable-pin control belong in a CanSat driver module. The state machine determines **when/what action** is needed; the actuator driver performs the hardware operation. Confirm the actual servo model, safe pulse widths, and mechanical limits from the hardware design before enabling flight actuation.

### Radio, USB serial, and Can-side reception

The radio hardware driver belongs in `firmware/Drivers/CanSat/`, because it controls the CanSat's UART/radio interface. Packet formatting and protocol definitions belong in the application/protocol layer, not inside a generic UART driver.

The STM32 also exposes a USB CDC-ACM virtual serial port (`usb_serial.h/.c`) on the PCD peripheral. It carries exactly the same binary protocol packets as the radio: `cansat_link` (`cansat_link.h/.c`) is the shared transmission class that fans every outbound packet out to both ready endpoints (radio and USB) and polls both for inbound commands. The application only calls `cansat_link_send()` / `cansat_link_receive()`, so telemetry, events, ACKs, DEBUG results and commands are identical over either link. `usb_serial.c` implements USB enumeration and CDC class control requests on top of `HAL_PCD` with interrupt-driven bulk endpoints; the USB low-priority IRQ calls `HAL_PCD_IRQHandler()` from `stm32g4xx_it.c`.

Both the orchestrator and state machine need communication behavior, but they should not independently control the radio hardware:

- `main.c` initializes and services the radio driver, handles periodic scheduling, and delivers decoded input/events to the application.
- The state machine may request a status/event transmission, or provide a decision that affects telemetry. It should request this through an application interface rather than call low-level UART functions directly.
- A telemetry/protocol module encodes outgoing frames and validates/decodes incoming messages. The link endpoints move bytes and report receive data/errors.

Use non-blocking reception (interrupt or DMA as appropriate) so link traffic does not stall sensor sampling or time-critical state updates. Keep packet sequence, validity checks, and protocol versioning explicit.

### Ground-station data receiving and processing

The radio receiver, packet decoder, live display, and export tools run on the **ground station**, not on the CanSat MCU. The host implementation lives in the top-level `ground_station/` package; see [GROUND-STATION.md](GROUND-STATION.md) for the shared binary protocol (mirrored in `firmware/App/Telemetry/{inc,src}/cansat_protocol.{h,c}`), UK radio validation, CLI and terminal UI. Keep the firmware codec and Python codec in sync when the packet format changes.

This is distinct from **receiving on the CanSat**: the CanSat radio driver can receive ground commands if the mission needs bidirectional communication. Those bytes are decoded by the protocol/command layer and then passed to application logic; the ground-station receiver itself is still host-side software.

## Data flow

```text
Sensors ──> CanSat sensor drivers ──> shared measurement frame ──> state machine
                                                              │        │
                                                              │        ├──> action requests ──> servo/actuator driver
                                                              │        └──> telemetry requests/data
                                                              v
main.c scheduler ──> telemetry/protocol encoder ──> radio driver ──> ground station
                                                              ^
                                                              └── optional incoming commands
```

The intended division is: **drivers acquire/control hardware; application modules decide what the data mean; `main.c` coordinates timing and module calls; ground-station software receives and processes the downlink on a computer.**

## Data compatibility

The existing Python analysis scripts are post-flight tools, not embedded firmware modules. Keep firmware log and telemetry fields compatible with the schemas parsed by `analysis/cansat_data.py`, or update the firmware protocol/log schema and Python parser together. The schema notes in `docs/DATA-PIPELINE.md` are useful design references, but that document contains historical/planned firmware statements; verify them against the current `.ioc`, board schematic/BOM, and implemented code.
