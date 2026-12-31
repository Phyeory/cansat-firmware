{
  description = "Atratus Aerospace CanSat — firmware, ML training, analysis, ground station (per-component Nix dev shells + sandboxed checks; pinned to original versions)";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    # Original system channel (2026-07-23, rev e2587ca): Python 3.14.6,
    # gcc 15.3.0, gnu make 4.4.1.
    nixpkgs-orig.url = "github:NixOS/nixpkgs/e2587caef70cea85dd97d7daab492899902dbf5d";
  };

  outputs = { self, nixpkgs, nixpkgs-orig }:
    let
      systems = [ "aarch64-linux" "x86_64-linux" "aarch64-darwin" "x86_64-darwin" ];
      forAllSystems = nixpkgs.lib.genAttrs systems;

      # The C firmware/tests need the host compiler and the ARM cross
      # compiler (syntax check).  The Python parts each get their own
      # minimal, version-pinned package set so the components stay
      # independently contained:
      #   nix develop .#firmware        host C tests + ARM syntax check
      #   nix develop .#analysis        numpy/pandas/matplotlib/pytest
      #   nix develop .#ground_station  curses TUI + pyserial + pytest
      #   nix develop .#ML_training     numpy/pandas/scikit-learn/joblib
      #   nix develop                   everything (convenience shell)
      # pinned-python.nix pins every wheel to the exact version the old
      # .venv had (numpy 2.6.0, pandas 3.1.2, matplotlib 3.11.2,
      # pytest 9.2.0, ...) and builds them through Nix's wheel builder on
      # Python 3.14.6 from the original channel.  No pip, no venvs.
      mkForSystem = system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          origPkgs = nixpkgs-orig.legacyPackages.${system};
          inherit (pkgs) stdenv;

          mkPy = names: import ./pinned-python.nix { pkgs = origPkgs; inherit names; };

          pyAnalysis = mkPy [ "numpy" "pandas" "matplotlib" "pytest" ];
          pyGround = mkPy [ "pytest" "pyserial" ];
          pyML = mkPy [ "numpy" "pandas" "scikit-learn" "joblib" "scipy" "threadpoolctl" ];
          pyAll = mkPy null;

          # Source tree without build artefacts (tests/build, __pycache__,
          # .venv if it still exists).  Checks run against this copy, so
          # the working tree is never mutated by a Nix build.
          src = pkgs.lib.cleanSourceWith {
            name = "cansat-firmware-src";
            src = ./.;
            filter = path: type:
              let
                rel = nixpkgs.lib.removePrefix (toString ./.) (toString path);
                parts = nixpkgs.lib.splitString "/" rel;
              in
                !(nixpkgs.lib.elem "build" parts
                  || nixpkgs.lib.elem "__pycache__" parts
                  || nixpkgs.lib.elem ".venv" parts
                  || nixpkgs.lib.elem ".pytest_cache" parts
                  || nixpkgs.lib.elem ".git" parts);
          };

          firmwareCheck = pkgs.runCommand "cansat-firmware-host-tests" {
            nativeBuildInputs = [ origPkgs.gnumake origPkgs.gcc ];
          } ''
            export CC=gcc
            cp -r ${src}/. .
            chmod -R u+w .
            make -C tests clean test-all GAS_BUILD=iaq
            make -C tests clean test-all GAS_BUILD=classes
            make -C tests clean test-all GAS_BUILD=scan
            touch $out
          '';

          # ARM syntax check, same source list as run_tests.sh.
          armCheck = pkgs.runCommand "cansat-firmware-arm-syntax" {
            nativeBuildInputs = [ pkgs.gcc-arm-embedded ];
          } ''
            cp -r ${src}/. .
            chmod -R u+w .
            FW_SRCS=(
              firmware/Core/Src/main.c
              firmware/App/Common/src/cansat_frame.c
              firmware/App/Common/src/cansat_hardware_checks.c
              firmware/App/FlightStateMachine/src/cansat_app.c
              firmware/App/FlightStateMachine/src/cansat_actuator.c
              firmware/App/FlightStateMachine/src/cansat_state.c
              firmware/App/Telemetry/src/cansat_csv_log.c
              firmware/App/Telemetry/src/cansat_event_log.c
              firmware/App/Telemetry/src/cansat_event_queue.c
              firmware/App/Telemetry/src/cansat_init_failure.c
              firmware/App/Telemetry/src/cansat_protocol.c
              firmware/App/Telemetry/src/cansat_telemetry_format.c
              firmware/App/Telemetry/src/cansat_tx_queue.c
              firmware/Drivers/CanSat/src/bme688.c
              firmware/Drivers/CanSat/src/cansat_devices.c
              firmware/Drivers/CanSat/src/cansat_gas.c
              firmware/Drivers/CanSat/src/cansat_ground_cal.c
              firmware/Drivers/CanSat/src/cansat_link.c
              firmware/Drivers/CanSat/src/max_m10s.c
              firmware/Drivers/CanSat/src/radio.c
              firmware/Drivers/CanSat/src/sdcard.c
              firmware/Drivers/CanSat/src/servo.c
              firmware/Drivers/CanSat/src/usb_serial.c
            )
            arm-none-eabi-gcc -std=c11 -DSTM32G491xx -DUSE_HAL_DRIVER -fsyntax-only \
              -Ifirmware/Core/Inc \
              -Ifirmware/Drivers/STM32G4xx_HAL_Driver/Inc \
              -Ifirmware/Drivers/STM32G4xx_HAL_Driver/Inc/Legacy \
              -Ifirmware/Drivers/CMSIS/Device/ST/STM32G4xx/Include \
              -Ifirmware/Drivers/CMSIS/Include \
              -Ifirmware/App/Common/inc \
              -Ifirmware/App/FlightStateMachine/inc \
              -Ifirmware/App/Telemetry/inc \
              -Ifirmware/Drivers/CanSat/inc \
              -Ifirmware/Drivers/CanSat/third_party/bme68x \
              "''${FW_SRCS[@]}"
            touch $out
          '';

          analysisCheck = pkgs.runCommand "cansat-analysis-tests" { } ''
            cp -r ${src}/. .
            chmod -R u+w .
            ${pyAnalysis}/bin/python -m pytest tests/test_kalman.py tests/test_sd_readback.py -q
            touch $out
          '';

          groundCheck = pkgs.runCommand "cansat-ground-station-tests" { } ''
            cp -r ${src}/. .
            chmod -R u+w .
            ${pyGround}/bin/python -m pytest tests/test_ground_station.py -q
            touch $out
          '';

          mlCheck = pkgs.runCommand "cansat-ml-training-smoke" { } ''
            cp -r ${src}/ML_training/. .
            chmod -R u+w .
            ${pyML}/bin/python voc_dataset.py SIMULATED_flight.csv
            ${pyML}/bin/python main.py
            test -s voc_model.pkl
            touch $out
          '';
        in
        {
          __systems.${system} = {
          devShells.default = pkgs.mkShell {
            name = "cansat-all";
            packages = [
              origPkgs.gnumake origPkgs.gcc pkgs.gcc-arm-embedded pyAll
            ];
            shellHook = ''
              export CANSAT_IN_NIX=1
              export ARM_CC="$(command -v arm-none-eabi-gcc)"
              echo "[cansat] all components: firmware=host gcc+arm gcc, python=${pyAll}/bin/python"
              echo "[cansat] component shells: nix develop .#firmware|#analysis|#ground_station|#ML_training"
            '';
          };

          devShells.firmware = pkgs.mkShell {
            name = "cansat-firmware";
            packages = [ origPkgs.gnumake origPkgs.gcc pkgs.gcc-arm-embedded ];
            shellHook = ''
              export CANSAT_IN_NIX=1
              export ARM_CC="$(command -v arm-none-eabi-gcc)"
              export CC=gcc
              echo "[cansat-firmware] make -C tests clean test-all  (host C tests, gcc)"
              echo "[cansat-firmware] ARM_CC=$ARM_CC (run_tests.sh syntax check)"
            '';
          };

          devShells.analysis = pkgs.mkShell {
            name = "cansat-analysis";
            packages = [ pyAnalysis ];
            shellHook = ''
              export CANSAT_IN_NIX=1
              echo "[cansat-analysis] python -m pytest tests/test_kalman.py -q"
            '';
          };

          devShells.ground_station = pkgs.mkShell {
            name = "cansat-ground-station";
            packages = [ pyGround ];
            shellHook = ''
              export CANSAT_IN_NIX=1
              echo "[cansat-ground-station] python -m ground_station --sim"
              echo "[cansat-ground-station] python -m ground_station /dev/ttyUSB0"
              echo "[cansat-ground-station] press ? inside the TUI for keys"
            '';
          };

          devShells.ML_training = pkgs.mkShell {
            name = "cansat-ml-training";
            packages = [ pyML ];
            shellHook = ''
              export CANSAT_IN_NIX=1
              echo "[cansat-ML_training] cd ML_training && python voc_dataset.py SIMULATED_flight.csv && python main.py"
            '';
          };

          checks = {
            firmware-host-tests = firmwareCheck;
            firmware-arm-syntax = armCheck;
            analysis-tests = analysisCheck;
            ground-station-tests = groundCheck;
            ml-training-smoke = mlCheck;
          };

          packages = {
            inherit firmwareCheck armCheck analysisCheck groundCheck mlCheck;
            default = firmwareCheck;
          };
          };
        };

    in
    let
      perSystem = forAllSystems mkForSystem;
      pick = output: nixpkgs.lib.genAttrs systems (system: perSystem.${system}.__systems.${system}.${output});
    in {
      devShells = pick "devShells";
      checks = pick "checks";
      packages = pick "packages";
    };
}
