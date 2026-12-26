# Bosch BSEC 2 (optional add-in)

`cansat_gas.c` runs the Bosch BSEC library when `bsec_interface.h` is on the
include path, and runs Bosch's standard heater profile on its own when it is
not. So the firmware works without anything from this directory.

## Licence: read this first

Bosch BSEC is closed-source software under Bosch's click-through licence
("License Terms and Conditions for the use of Bosch Sensortec GmbH ...
BME680, BME688, BME690 Software (BSEC 2.x)", linked from
<https://github.com/BoschSensortec/Bosch-BSEC2-Library>). Points that matter
for this project:

- The licence is for **business users**; it says the software may not be used
  by private customers (clause 1.1).
- The software may not be used for **"air or space applications"** (clause 2.7).
  A CanSat launched on a rocket may well count as one.
- The software, its headers and its configuration strings may **not be given
  to third parties** (clause 3.1). Committing them to a repository is that.
- The headers are marked "All Rights Reserved. Confidential".

Because of this, **nothing from Bosch is committed to this repository** and the
default firmware does not need it. Whether to use BSEC at all is a decision
for the team and its school. Without it, the firmware still logs the full
Bosch heater profile (ten heater temperatures, one reading every 140 ms) to
the SD card, which is the raw material for gas classification offline.

## What is here

| Path | Content |
|---|---|
| `fetch_bsec2.sh` | Downloads the pinned BSEC 2.6.1.0 files and checks their SHA-256 |
| `inc/` (fetched, ignored) | `bsec_interface.h`, `bsec_datatypes.h`, three configuration strings |
| `lib/` (fetched, ignored) | GCC libraries for Cortex-M4, soft-float and hard-float (fpv4-sp-d16) |

## Installing

```
firmware/Drivers/CanSat/third_party/bsec2/fetch_bsec2.sh --i-accept-the-bosch-licence
```

## Choosing what BSEC computes

Set these before `cansat_gas.h` is included (project preprocessor options):

| Option | Meaning |
|---|---|
| `CANSAT_GAS_USE_BSEC=0` | Never use BSEC, even when it is installed |
| `CANSAT_GAS_BSEC_SOLUTION=1` | Air quality: IAQ, CO2-equivalent and breath-VOC-equivalent every 3 s (default) |
| `CANSAT_GAS_BSEC_SOLUTION=2` | Gas scan: class probabilities from a BME AI-Studio model |
| `CANSAT_GAS_BSEC_SUPPLY_V=33` or `18` | BME688 supply, which selects the air-quality configuration string (default 33) |

What the real library does with each, measured under ARM emulation:

| Solution | Sensor settings BSEC asks for | Output |
|---|---|---|
| Air quality (1) | one forced measurement every 3 s, heater 380 °C for 1 s, temperature ×2, humidity ×1, no pressure | IAQ, static IAQ, CO2-equivalent [ppm], breath-VOC-equivalent [ppm], gas percentage, compensated gas resistance, stabilisation and run-in flags |
| Gas scan (2) | sensor runs Bosch's heater profile HP-354 for 10.8 s, then sleeps 108 s, repeating every 118.65 s | four class probabilities, accuracy 0 ("collecting features") for at least the first four scans |

The gas-scan solution with Bosch's example model (`FieldAir_HandSanitizer`)
is therefore slow for a descent lasting one or two minutes. A model trained
in BME AI-Studio for the gases of interest replaces the example: export its
configuration string, add it to `inc/`, and set `CANSAT_GAS_BSEC_SOLUTION=2`
with the file name chosen in `cansat_gas.c`.

## Building with it

The pipeline finds BSEC through `__has_include("bsec_interface.h")`. Add
`inc/` to the compiler's include path and link the library that matches the
toolchain and float ABI. In the IAR project: project options → C/C++ Compiler
→ Preprocessor → Additional include directories, then add the library under
General Options → Library. Bosch also ships an IAR build of the library from
its download form. This project's build with IAR and BSEC has not been tried.

BSEC needs about 2 KB of stack; the project's stack is set to 8 KB.
