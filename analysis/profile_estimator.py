"""Altitude-binned science profiles and GNSS/barometric altitude error."""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import pandas as pd

from cansat_data import CanSatData

SCIENCE = ("temp_c", "pressure_hpa", "bme_temp_c", "bme_pressure_hpa",
           "rh_pct", "sht_temp_c", "sht_rh_pct", "gas_resistance_ohm",
           "co2_ppm", "voc_ppb",
           "bsec_iaq", "bsec_static_iaq", "bsec_bvoc_equivalent_ppm",
           "bsec_co2_equivalent_ppm")


def gnss_baro_dh(d: CanSatData) -> pd.DataFrame:
    """Node ERR: Δh = h_GNSS − h_baro, NaN where there is no fix
    (sats > 0, same rule as cansat_data.get_gps)."""
    required = {"gps_alt_m", "alt_m"}
    has_pressure = any(name in d.df for name in ("pressure_hpa", "bme_pressure_hpa"))
    if not required.issubset(d.df.columns) or not has_pressure:
        raise ValueError("GNSS/barometer difference requires GNSS and pressure-derived altitude")
    fix = np.array(d.df["gps_alt_m"].notna().to_numpy(), dtype=bool, copy=True)
    if "lat" in d.df:
        fix &= d.df["lat"].notna().to_numpy()
    if "lon" in d.df:
        fix &= d.df["lon"].notna().to_numpy()
    if "sats" in d.df:
        fix &= (d.df["sats"].fillna(0) > 0).to_numpy()
    dh = d.df["gps_alt_m"].to_numpy(float) - d.df["alt_m"].to_numpy(float)
    dh[~fix] = np.nan
    return pd.DataFrame({"t": d.t, "dh_m": dh})


def binned_profile(d: CanSatData, bin_m: float = 50.0, channels=None,
                   min_n: int = 3, phase: str = "all") -> pd.DataFrame:
    """DataFrame with one row per altitude bin: bin_m (centre), n, and
    <channel>_mean for every requested channel present in the log.
    phase: 'all' | 'ascent' | 'descent' (split at the raw altitude peak —
    science profiles usually want 'descent')."""
    if "alt_m" not in d.df:
        raise ValueError("altitude profile requires pressure- or GPS-derived altitude")
    alt = d.df["alt_m"].to_numpy(float)
    finite_alt = np.isfinite(alt)
    if not finite_alt.any():
        raise ValueError("altitude profile has no finite altitude samples")
    m = np.ones(len(d.t), bool)
    if phase != "all":
        i_ap = int(np.nanargmax(alt))
        m = (np.arange(len(d.t)) <= i_ap) if phase == "ascent" \
            else (np.arange(len(d.t)) > i_ap)
    chans = [c for c in (SCIENCE if channels is None else channels)
             if c in d.df.columns]
    edges = np.arange(np.floor(np.nanmin(alt[finite_alt]) / bin_m) * bin_m,
                      np.nanmax(alt[finite_alt]) + bin_m, bin_m)
    which = np.digitize(alt, edges) - 1
    rows = []
    for k in range(len(edges) - 1):
        sel = m & (which == k)
        if sel.sum() >= min_n:
            row = {"bin_m": 0.5 * (edges[k] + edges[k + 1]), "n": int(sel.sum())}
            for c in chans:
                v = d.df[c].to_numpy(float)[sel]
                v = v[np.isfinite(v)]
                if v.size:
                    row[f"{c}_mean"] = float(v.mean())
            rows.append(row)
    return pd.DataFrame(rows)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("log")
    ap.add_argument("--bin", type=float, default=50.0, help="bin size, m")
    ap.add_argument("--phase", choices=("all", "ascent", "descent"),
                    default="all")
    ap.add_argument("--dh", action="store_true",
                    help="print the GNSS−baro Δh stats too")
    ap.add_argument("--csv", metavar="DIR")
    a = ap.parse_args(argv)

    d = CanSatData(a.log)
    prof = binned_profile(d, a.bin, phase=a.phase)
    cols = ["bin_m", "n"] + [c for c in prof.columns if c.endswith("_mean")]
    print(f"  {a.bin:.0f} m binned profile ({a.phase}):")
    print(prof[cols].round(2).to_string(index=False))
    if a.dh:
        dh = gnss_baro_dh(d)["dh_m"].to_numpy(float)
        dh = dh[np.isfinite(dh)]
        if len(dh):
            print(f"  GNSS − baro Δh: mean {dh.mean():+.1f} m, "
                  f"max |Δh| {np.abs(dh).max():.1f} m ({len(dh)} fixes)")
    if a.csv:
        out = Path(a.csv)
        out.mkdir(parents=True, exist_ok=True)
        f = out / f"{Path(a.log).stem}_profile.csv"
        prof.to_csv(f, index=False, float_format="%.3f")
        print(f"  wrote {f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
