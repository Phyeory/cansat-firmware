"""Chemical sensor channels and physically honest derived gas/air metrics.

A BME688's metal-oxide gas element measures resistance response; it does not
identify individual VOC species or directly measure CO2 concentration. This
module reports resistance-derived features as response features only. Optional
CO2/VOC concentration and BSEC outputs are carried through only when they are
actually present in the input log.
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import pandas as pd

from cansat_data import CanSatData
from atmosphere_estimator import estimate as atmosphere_estimate


def estimate(d: CanSatData) -> pd.DataFrame:
    """Return measured chemistry channels plus conditional derived features."""
    out = pd.DataFrame({"t": d.t})
    for channel in (
        "gas_resistance_ohm", "co2_ppm", "voc_ppb", "bsec_iaq",
        "bsec_iaq_accuracy", "bsec_static_iaq", "bsec_co2_equivalent_ppm",
        "bsec_bvoc_equivalent_ppm", "bsec_gas_percentage",
        "bsec_comp_gas_ohm", "bsec_stabilized",
        "bsec_run_in", "bsec_gas_estimate_1", "bsec_gas_estimate_2",
        "bsec_gas_estimate_3", "bsec_gas_estimate_4",
        "bsec_gas_estimate_accuracy",
    ):
        if channel in d.df.columns and d.df[channel].notna().any():
            out[channel] = d.df[channel].to_numpy(dtype=float)
    atmosphere = atmosphere_estimate(d)
    for channel in atmosphere.columns:
        if channel != "t":
            out[channel] = atmosphere[channel].to_numpy(dtype=float)

    if "gas_resistance_ohm" in d.df.columns \
            and d.df["gas_resistance_ohm"].notna().any():
        resistance = d.df["gas_resistance_ohm"].to_numpy(dtype=float)
        valid = np.isfinite(resistance) & (resistance > 0)
        conductance = np.full(len(resistance), np.nan)
        log_resistance = np.full(len(resistance), np.nan)
        relative = np.full(len(resistance), np.nan)
        if valid.any():
            baseline = float(resistance[np.flatnonzero(valid)[0]])
            conductance[valid] = 1e6 / resistance[valid]  # µS
            log_resistance[valid] = np.log10(resistance[valid])
            relative[valid] = resistance[valid] / baseline
        out["gas_conductance_us"] = conductance
        out["gas_log10_resistance_ohm"] = log_resistance
        out["gas_resistance_ratio_first_sample"] = relative

    return out


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("log")
    parser.add_argument("--csv", metavar="DIR")
    args = parser.parse_args(argv)

    data = CanSatData(args.log)
    result = estimate(data)
    print("  available chemical measurements / calculated gas-response features:")
    print(", ".join(c for c in result.columns if c != "t") or "none")
    if "co2_ppm" not in result and "bsec_co2_equivalent_ppm" not in result:
        print("  CO2 concentration unavailable: no CO2 measurement/algorithm output in log")
    if "voc_ppb" not in result and "bsec_bvoc_equivalent_ppm" not in result:
        print("  VOC concentration unavailable: BME688 resistance is response, not species-specific concentration")
    if args.csv:
        output = Path(args.csv)
        output.mkdir(parents=True, exist_ok=True)
        path = output / f"{Path(args.log).stem}_chemistry.csv"
        result.to_csv(path, index=False, float_format="%.6g")
        print(f"  wrote {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
