"""Atmosphere estimators for logged CanSat data."""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import pandas as pd

from cansat_data import CanSatData

R_D = 287.05
R_V = 461.495
EPSILON = 0.622
_MAG_A, _MAG_B = 17.62, 243.12


def air_density(p_hpa, t_c):
    """ρ = P / (Rs·T) in kg/m³ (P in hPa, T in °C)."""
    return np.asarray(p_hpa, float) * 100.0 / (R_D * (np.asarray(t_c, float) + 273.15))


def vapour_pressure(t_c, rh_pct):
    """Water-vapour pressure e = RH/100 · es(T) in hPa (Magnus)."""
    rh = np.clip(np.asarray(rh_pct, float), 1e-3, 100.0)
    return rh / 100.0 * 6.112 * np.exp(_MAG_A * t_c / (_MAG_B + t_c))


def dew_point(t_c, rh_pct):
    """Magnus dew point (°C): γ = ln(RH/100) + aT/(b+T), Td = bγ/(a−γ)."""
    rh = np.clip(np.asarray(rh_pct, float), 1e-3, 100.0)
    gam = np.log(rh / 100.0) + _MAG_A * t_c / (_MAG_B + t_c)
    return _MAG_B * gam / (_MAG_A - gam)


def abs_humidity(t_c, rh_pct):
    """Absolute humidity AH = 216.7·es/(T+273.15) in g/m³."""
    return 216.7 * vapour_pressure(t_c, rh_pct) / (np.asarray(t_c, float) + 273.15)


def moist_air_properties(p_hpa, t_c, rh_pct) -> dict[str, np.ndarray]:
    """Calculate water-vapor pressure, humidity ratios, and moist-air density."""
    p = np.asarray(p_hpa, dtype=float)
    t_k = np.asarray(t_c, dtype=float) + 273.15
    e = np.minimum(vapour_pressure(t_c, rh_pct), p)
    dry_pressure = np.maximum(p - e, 0.0)
    mixing_ratio = EPSILON * e / np.maximum(p - e, 1e-12)
    specific_humidity = mixing_ratio / (1.0 + mixing_ratio)
    rho = (dry_pressure * 100.0 / (R_D * t_k)
           + e * 100.0 / (R_V * t_k))
    return {
        "water_vapor_pressure_hpa": e,
        "mixing_ratio_g_per_kg": mixing_ratio * 1000.0,
        "specific_humidity_g_per_kg": specific_humidity * 1000.0,
        "rho_moist_kgm3": rho,
    }


def lapse_rate(d: CanSatData, bin_m: float = 50.0, min_n: int = 3):
    """Γ = −ΔT/Δz between consecutive 50 m-bin mean temperatures (°C/km).

    Descent-only by default — the samples between the raw altitude peak
    and the raw minimum.  The pad and ground-rest clusters pile hundreds
    of samples into the lowest bins and would bias their means.
    Returns (per-bin DataFrame, Γ from the first to the last bin)."""
    temp_col = next((name for name in ("temp_c", "bme_temp_c", "sht_temp_c")
                     if name in d.df and d.df[name].notna().any()), None)
    if "alt_m" not in d.df or temp_col is None:
        raise ValueError("lapse rate requires altitude and measured temperature")
    alt = d.df["alt_m"].to_numpy(float)
    t = d.df[temp_col].to_numpy(float)
    ok = np.isfinite(alt) & np.isfinite(t)
    alt, t = alt[ok], t[ok]
    if not len(alt):
        return pd.DataFrame(columns=["bin_m", "n", "temp_mean_c"]), float("nan")
    i_ap = int(np.argmax(alt))
    i_min = i_ap + int(np.argmin(alt[i_ap:]))
    alt, t = alt[i_ap:i_min], t[i_ap:i_min]
    edges = np.arange(np.floor(alt.min() / bin_m) * bin_m, alt.max() + bin_m, bin_m)
    which = np.digitize(alt, edges) - 1
    rows = []
    for k in range(len(edges) - 1):
        m = which == k
        if m.sum() >= min_n:
            rows.append({"bin_m": 0.5 * (edges[k] + edges[k + 1]),
                         "n": int(m.sum()),
                         "temp_mean_c": float(t[m].mean())})
    table = pd.DataFrame(rows)
    gamma = float("nan")
    if len(table) >= 2:
        dt = table["temp_mean_c"].diff(-1)
        dz = table["bin_m"].diff(-1)
        table["gamma_c_per_km"] = -dt / dz * 1000.0
        dz_all = table["bin_m"].iloc[-1] - table["bin_m"].iloc[0]
        if dz_all > 0:
            gamma = (-(table["temp_mean_c"].iloc[-1]
                       - table["temp_mean_c"].iloc[0]) / dz_all) * 1000.0
    return table, gamma


def estimate(d: CanSatData) -> pd.DataFrame:
    """Calculate only quantities whose required measured inputs are present."""
    out = pd.DataFrame({"t": d.t})
    temp_col = next((name for name in ("temp_c", "bme_temp_c")
                     if name in d.df and d.df[name].notna().any()), None)
    pressure_col = next((name for name in ("pressure_hpa", "bme_pressure_hpa")
                         if name in d.df and d.df[name].notna().any()), None)
    if temp_col and pressure_col:
        out["rho_kgm3"] = air_density(d.df[pressure_col].to_numpy(float),
                                      d.df[temp_col].to_numpy(float))
    humidity_temp_col = next((name for name in
                              ("sht_temp_c", "bme_temp_c", "temp_c")
                              if name in d.df.columns and d.df[name].notna().any()), None)
    humidity_col = next((name for name in ("sht_rh_pct", "rh_pct")
                         if name in d.df.columns and d.df[name].notna().any()), None)
    if humidity_temp_col and humidity_col:
        t_hum = d.df[humidity_temp_col].to_numpy(float)
        rh = d.df[humidity_col].to_numpy(float)
        out["t_dew_c"] = dew_point(t_hum, rh)
        out["abs_hum_gm3"] = abs_humidity(t_hum, rh)
        if pressure_col:
            props = moist_air_properties(
                d.df[pressure_col].to_numpy(float), t_hum, rh)
            for name, values in props.items():
                out[name] = values
    return out


def _line(d: CanSatData, est: pd.DataFrame, label: str, i: int) -> str:
    """One summary line at sample index i (5-sample mean around it)."""
    sl = slice(max(0, i - 2), i + 3)
    line = f"  {label:<8} t={d.t[i]:6.1f} s"
    temp_col = next((name for name in ("temp_c", "bme_temp_c")
                     if name in d.df and d.df[name].notna().any()), None)
    pressure_col = next((name for name in ("pressure_hpa", "bme_pressure_hpa")
                         if name in d.df and d.df[name].notna().any()), None)
    if temp_col:
        line += f"  T={d.df[temp_col].to_numpy(float)[sl].mean():6.1f} °C"
    if pressure_col:
        line += f"  P={d.df[pressure_col].to_numpy(float)[sl].mean():7.1f} hPa"
    if "rho_kgm3" in est:
        line += f"  rho={est['rho_kgm3'].iloc[sl].mean():6.3f} kg/m³"
    if "t_dew_c" in est:
        line += (f"  Td={est['t_dew_c'].iloc[sl].mean():5.1f} °C"
                 f"  AH={est['abs_hum_gm3'].iloc[sl].mean():5.2f} g/m³")
    return line


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("log")
    ap.add_argument("--bin", type=float, default=50.0, help="lapse bin, m")
    ap.add_argument("--csv", metavar="DIR")
    a = ap.parse_args(argv)

    d = CanSatData(a.log)
    est = estimate(d)
    for label, i in (("first", 0), ("last", len(d.t) - 1)):
        print(_line(d, est, label, i))
    if "alt_m" in d.df and any(name in d.df and d.df[name].notna().any()
                               for name in ("temp_c", "bme_temp_c", "sht_temp_c")):
        table, gamma = lapse_rate(d, a.bin)
        print(f"  lapse rate (first→last bin): {gamma:.1f} °C/km")
        print(table.round(1).to_string(index=False))
    if a.csv:
        out = Path(a.csv)
        out.mkdir(parents=True, exist_ok=True)
        f = out / f"{Path(a.log).stem}_atmosphere.csv"
        est.to_csv(f, index=False, float_format="%.4f")
        print(f"  wrote {f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
