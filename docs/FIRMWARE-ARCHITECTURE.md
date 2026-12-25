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
└── EWARM/                           # IAR project/startup/linker files

tests/                               # Host C unit tests and Python analysis tests
run_tests.sh                         # Runs all host checks (C, pytest, ARM syntax)

ground-station/                      # Host-side receiver/decoder/viewer (new or separate repo)
```

The exact build-system file list may differ by toolchain. Any new C source files must be added to the active build configuration (currently the repository includes an IAR EWARM project).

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

### Servo and other actuator drivers

Servo PWM and enable-pin control belong in a CanSat driver module. The state machine determines **when/what action** is needed; the actuator driver performs the hardware operation. Confirm the actual servo model, safe pulse widths, and mechanical limits from the hardware design before enabling flight actuation.

### Radio, transmission, and Can-side reception

The radio hardware driver belongs in `firmware/Drivers/CanSat/`, because it controls the CanSat's UART/radio interface. Packet formatting and protocol definitions belong in the application/protocol layer, not inside a generic UART driver.

Both the orchestrator and state machine need radio-related behavior, but they should not independently control the radio hardware:

- `main.c` initializes and services the radio driver, handles periodic scheduling, and delivers decoded input/events to the application.
- The state machine may request a status/event transmission, or provide a decision that affects telemetry. It should request this through an application interface rather than call low-level UART functions directly.
- A telemetry/protocol module encodes outgoing frames and validates/decodes incoming messages. The radio driver moves bytes and reports receive data/errors.

Use non-blocking UART reception (interrupt or DMA as appropriate) so radio traffic does not stall sensor sampling or time-critical state updates. Keep packet sequence, validity checks, and protocol versioning explicit.

### Ground-station data receiving and processing

The radio receiver, packet decoder, live display, and export tools run on the **ground station**, not on the CanSat MCU. They should live outside `firmware/`—for example in a top-level `ground-station/` folder—or in a separate repository if they are developed/deployed independently.

For initial integration, keeping the ground-station application in this repository can make protocol changes and end-to-end tests easier. Split it into its own repository later if it has separate release, dependencies, or ownership. In either arrangement, document and version the shared packet format so firmware and ground software stay compatible.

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
