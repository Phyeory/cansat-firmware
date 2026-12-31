#!/usr/bin/env bash
# Check or install the non-Nix firmware toolchain:
#   arm-none-eabi-gcc + make  (build)
#   dfu-util                  (USB DFU flash)
#
#   ./setup_toolchain.sh --check     report what is installed
#   ./setup_toolchain.sh --print     print install commands for this system
#   ./setup_toolchain.sh --install   run the install command (may use sudo)
set -euo pipefail

missing=0
has() { command -v "$1" >/dev/null 2>&1; }

check_tools() {
  missing=0
  for tool in arm-none-eabi-gcc make dfu-util; do
    if has "$tool"; then
      if [ "$tool" = "arm-none-eabi-gcc" ]; then
        echo "  OK   $tool ($(arm-none-eabi-gcc --version | head -n 1))"
      else
        echo "  OK   $tool"
      fi
    else
      echo "  MISS $tool"
      missing=1
    fi
  done
  if [ "$missing" -eq 0 ]; then
    echo "Toolchain is ready."
  else
    echo "Some tools are missing; run ./setup_toolchain.sh --install (or --print)."
  fi
}

install_command() {
  os="$(uname -s)"
  if [ "$os" = "Darwin" ]; then
    echo "brew install arm-none-eabi-gcc dfu-util"
    return
  fi
  if [ -r /etc/os-release ]; then
    # shellcheck disable=SC1091
    . /etc/os-release
    case " ${ID:-} ${ID_LIKE:-} " in
      *" debian "*|*" ubuntu "*|*" linuxmint "*|*" pop "*)
        echo "sudo apt-get update && sudo apt-get install -y gcc-arm-none-eabi libnewlib-arm-none-eabi make dfu-util"
        return
        ;;
      *" fedora "*|*" rhel "*|*" centos "*)
        echo "sudo dnf install -y arm-none-eabi-gcc-cs arm-none-eabi-binutils-cs make dfu-util"
        return
        ;;
      *" arch "*|*" manjaro "*)
        echo "sudo pacman -S --needed arm-none-eabi-gcc arm-none-eabi-binutils make dfu-util"
        return
        ;;
      *" suse "*|*" opensuse "*)
        echo "sudo zypper install -y cross-arm-none-eabi-gcc make dfu-util"
        return
        ;;
      *" alpine "*)
        echo "sudo apk add gcc-arm-none-eabi newlib-arm-none-eabi make dfu-util"
        return
        ;;
    esac
  fi
  echo "No known package manager detected. Install the Arm GNU Toolchain from"
  echo "https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads (add its bin/ to PATH),"
  echo "plus GNU make and dfu-util."
}

cmd="${1:---check}"
case "$cmd" in
  --check|-c)
    check_tools
    exit "$missing"
    ;;
  --print|-p)
    install_command
    ;;
  --install|-i)
    command_line="$(install_command)"
    echo "$command_line"
    if [[ "$command_line" != sudo\ * && "$command_line" != brew\ * && "$command_line" != "No known"* ]]; then
      eval "$command_line"
    elif [[ "$command_line" == sudo\ * ]]; then
      if [ "$(id -u)" -eq 0 ]; then
        eval "${command_line#sudo }"
      else
        eval "$command_line"
      fi
    elif [[ "$command_line" == brew\ * ]]; then
      eval "$command_line"
    else
      exit 1
    fi
    check_tools
    ;;
  --help|-h)
    sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'
    ;;
  *)
    echo "usage: $0 [--check|--print|--install]" >&2
    exit 2
    ;;
esac