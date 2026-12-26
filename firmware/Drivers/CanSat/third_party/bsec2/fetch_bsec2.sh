#!/usr/bin/env bash
# Fetch the Bosch BSEC 2 files the gas pipeline uses (cansat_gas.c).
#
# Bosch BSEC is closed-source software under Bosch's click-through licence.
# Read README.md next to this script first. Nothing it downloads is committed:
# the inc/ and lib/ directories are in .gitignore.
#
# Usage: ./fetch_bsec2.sh --i-accept-the-bosch-licence
set -euo pipefail

acceptance="${1:-}"
if [ "$acceptance" != "--i-accept-the-bosch-licence" ]; then
  echo "Read README.md and Bosch's licence terms, then run:" >&2
  echo "  $0 --i-accept-the-bosch-licence" >&2
  exit 1
fi

cd "$(dirname "$0")"

# BoschSensortec/Bosch-BSEC2-Library at BSEC 2.6.1.0. Each line is
#   path in that repository | destination here | sha256 of the file
commit=4f559a6aa450f0ce436e602b42dc384f52128c66
base="https://raw.githubusercontent.com/BoschSensortec/Bosch-BSEC2-Library/$commit"
files=(
  "src/inc/bsec_interface.h|inc/bsec_interface.h|7643d4dbc0958c9403d5477eb73f9453e54cf69d3ba99cab1c877a0cd4570ae1"
  "src/inc/bsec_datatypes.h|inc/bsec_datatypes.h|a632c78ca4e38ad7773fe3493ecb2ff2054a0a5eec429c091db9bfe7ed55f927"
  "src/config/bme688/bme688_sel_33v_3s_4d/bsec_selectivity.txt|inc/bme688_sel_33v_3s_4d.txt|65b0ea03a890d06445603e015cd085198d00f114568099fe251f0b4d232a4711"
  "src/config/bme688/bme688_sel_18v_3s_4d/bsec_selectivity.txt|inc/bme688_sel_18v_3s_4d.txt|3f1bfa44518aded2075a5545a25e9ea40e8d00898d6efed26c6d2bc58cc2a706"
  "src/config/FieldAir_HandSanitizer/bsec_selectivity.txt|inc/FieldAir_HandSanitizer.txt|a14fceb2e8e85ed24b7d2cb4c0d21128d23caaddd7591e9e899ec26a839b5675"
  "src/cortex-m4/libalgobsec.a|lib/cortex-m4-soft-float/libalgobsec.a|6bf158ee5bbd121f1d64c3168aa343e16b27c5e22218f1d67da74b7d503601a3"
  "src/cortex-m4/fpv4-sp-d16-hard/libalgobsec.a|lib/cortex-m4-hard-float-fpv4-sp-d16/libalgobsec.a|ad831fcb676e7cafd491542b2277b773113ce5f92ec022945bebb53dd8595650"
)

for tool in curl sha256sum install; do
  command -v "$tool" >/dev/null 2>&1 || { echo "missing tool: $tool" >&2; exit 1; }
done

# Downloads are checked before anything is put in place.
staging="$(mktemp -d)"
trap 'rm -rf "$staging"' EXIT

for entry in "${files[@]}"; do
  IFS='|' read -r source destination expected <<< "$entry"
  name="$(basename "$destination")"
  echo "fetching $source"
  curl -fsSL --retry 3 -o "$staging/$name" "$base/$source"
  actual="$(sha256sum "$staging/$name" | cut -d' ' -f1)"
  if [ "$actual" != "$expected" ]; then
    echo "checksum mismatch for $source" >&2
    echo "  expected $expected" >&2
    echo "  actual   $actual" >&2
    exit 1
  fi
done

for entry in "${files[@]}"; do
  IFS='|' read -r source destination expected <<< "$entry"
  install -Dm644 "$staging/$(basename "$destination")" "$destination"
done

echo "installed:"
for entry in "${files[@]}"; do
  IFS='|' read -r source destination expected <<< "$entry"
  echo "  $destination"
done
echo "The firmware picks BSEC up by itself: add $(pwd)/inc to the include path."
