from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pandas as pd

MEASURED_COLUMNS = (
    "temp_c", "pressure_hpa", "bme_temp_c", "bme_pressure_hpa",
    "rh_pct", "sht_temp_c", "sht_rh_pct", "gas_resistance_ohm",
    "acc_x", "acc_y", "acc_z",
    "gyr_x", "gyr_y", "gyr_z", "lat", "lon", "gps_alt_m",
)
OPTIONAL_CHEMICAL_MEASUREMENTS = ("co2_ppm", "voc_ppb")
# Bosch BSEC outputs: algorithm estimates and equivalents, not direct gas concentrations.
ALGORITHM_COLUMNS = (
    "bsec_iaq", "bsec_iaq_accuracy", "bsec_static_iaq", "bsec_co2_equivalent_ppm",
    "bsec_bvoc_equivalent_ppm", "bsec_gas_percentage", "bsec_comp_gas_ohm",
    "bsec_stabilized", "bsec_run_in",
    # Present only in logs from the firmware built with the gas-scan solution.
    "bsec_gas_estimate_1", "bsec_gas_estimate_2", "bsec_gas_estimate_3",
    "bsec_gas_estimate_4", "bsec_gas_estimate_accuracy",
)
# Which heater step of the BME688 gas scan produced a row's BME688 fields.
GAS_SCAN_COLUMNS = ("gas_heater_step", "gas_heater_temp_c")
METADATA_COLUMNS = ("seq", "sats", *GAS_SCAN_COLUMNS)
SUPPORTED_COLUMNS = ("t_ms", *METADATA_COLUMNS, *MEASURED_COLUMNS,
                     *OPTIONAL_CHEMICAL_MEASUREMENTS, *ALGORITHM_COLUMNS)


def pressure_altitude(pressure_hpa, reference_hpa: float):
    """Approximate ISA altitude relative to a measured pad-pressure reference."""
    if not np.isfinite(reference_hpa) or reference_hpa <= 0:
        raise ValueError("reference pressure must be a positive finite value")
    pressure = np.asarray(pressure_hpa, dtype=float)
    ratio = np.clip(pressure / reference_hpa, 1e-6, None)
    return 44330.77 * (1.0 - ratio ** 0.190263)


class CanSatData:
    """One flight's log, with per-channel accessors.

    `d.t` is seconds since the first record; every getter takes an optional
    time: omit it to get the whole channel as (time, values) arrays for
    plotting, or pass a time to get the interpolated value at that instant.
    """

    def __init__(self, path):
        self.df = self._load(Path(path))
        self.altitude_source = self.df.attrs.get("altitude_source")
        self.t = (self.df["t_ms"] - self.df["t_ms"].iloc[0]).to_numpy() / 1000.0

    def __len__(self):
        return len(self.df)

    def __repr__(self):
        return f"CanSatData({len(self)} records, {self.t[-1]:.0f} s)"

    @staticmethod
    def _load(path: Path) -> pd.DataFrame:
        """Read canonical CSV or JSON-lines records into a measured-channel table."""
        with path.open("r", errors="replace") as fh:
            head = next((ln.strip() for ln in fh
                         if ln.strip() and not ln.strip().startswith("#")), "")
        if head.startswith("{"):
            rows = []
            for ln in path.open("r", errors="replace"):
                ln = ln.strip()
                try:
                    pkt = json.loads(ln)
                except ValueError:
                    continue
                if isinstance(pkt, dict) and "t_ms" in pkt:
                    rows.append(pkt)
            df = pd.DataFrame(rows)
        elif "t_ms" in head:
            raw = pd.read_csv(path, dtype=str, comment="#", skip_blank_lines=True)
            raw.columns = [c.strip() for c in raw.columns]
            df = pd.DataFrame({name: pd.to_numeric(raw[name], errors="coerce")
                               for name in SUPPORTED_COLUMNS if name in raw.columns})
        else:
            raise ValueError(f"{path.name}: not a CanSat log (header: {head[:60]!r})")
        allowed = set(SUPPORTED_COLUMNS)
        df = df[[name for name in df.columns if name in allowed]]
        if "t_ms" not in df:
            raise ValueError(f"{path.name}: log has no supported timestamp field")
        for c in df.columns:
            df[c] = pd.to_numeric(df[c], errors="coerce")
        df = df.dropna(subset=["t_ms"]).sort_values("t_ms").reset_index(drop=True)
        df = df.drop_duplicates("t_ms", keep="last").reset_index(drop=True)
        if df.empty:
            raise ValueError(f"{path.name}: no telemetry rows found")
        pressure = next((name for name in ("pressure_hpa", "bme_pressure_hpa")
                         if name in df and df[name].notna().any()), None)
        if pressure:
            t_s = (df["t_ms"] - df["t_ms"].iloc[0]) / 1000.0
            pad = df.loc[t_s <= min(5.0, float(t_s.iloc[-1])), pressure].dropna()
            p0 = float(pad.median() if not pad.empty else df[pressure].dropna().iloc[0])
            df["alt_m"] = pressure_altitude(df[pressure], p0)
            df.attrs["altitude_source"] = "pressure"
        elif "gps_alt_m" in df and df["gps_alt_m"].notna().any():
            valid = df["gps_alt_m"].dropna()
            df["alt_m"] = df["gps_alt_m"] - float(valid.iloc[0])
            df.attrs["altitude_source"] = "gnss"
        else:
            df.attrs["altitude_source"] = None
        return df

    def get(self, channel: str, t=None):
        """Any column by canonical name; same t=None / t semantics as below."""
        y = self.df[channel].to_numpy(dtype=float)
        if t is None:
            return self.t, y
        return float(np.interp(t, self.t, y, left=np.nan, right=np.nan))

    def get_temp(self, t=None):
        channel = "temp_c" if "temp_c" in self.df and \
            self.df["temp_c"].notna().any() else "bme_temp_c"
        return self.get(channel, t)

    def get_pressure(self, t=None):
        channel = "pressure_hpa" if "pressure_hpa" in self.df and \
            self.df["pressure_hpa"].notna().any() else "bme_pressure_hpa"
        return self.get(channel, t)

    def get_alt(self, t=None):
        return self.get("alt_m", t)

    def get_vel(self, t=None):
        """d(alt)/dt, smoothed over ~1 s — raw single-step gradients of a
        10 Hz barometric series are pure noise."""
        if "alt_m" not in self.df:
            raise ValueError("velocity requires pressure- or GNSS-derived altitude")
        alt = self.df["alt_m"].to_numpy(dtype=float)
        dt = float(np.median(np.diff(self.t))) if len(self.t) > 1 else 0.1
        w = max(5, int(round(1.0 / max(dt, 1e-3))))
        w += w % 2 == 0
        sm = pd.Series(alt).rolling(w, center=True, min_periods=1).median()
        v = pd.Series(np.gradient(sm.to_numpy(), self.t))
        v = v.rolling(w, center=True, min_periods=1).mean().to_numpy()
        if t is None:
            return self.t, v
        return float(np.interp(t, self.t, v, left=np.nan, right=np.nan))

    def get_acc(self, axis="z", t=None):
        return self.get(f"acc_{axis}", t)

    def get_gyr(self, axis="z", t=None):
        return self.get(f"gyr_{axis}", t)

    def get_rh(self, t=None):
        return self.get("rh_pct", t)

    def get_gps(self, t=None, max_age_s: float = 5.0):
        """(lat, lon, alt_m) from the nearest fix within max_age_s of the
        requested time; None before the first fix or if the fix is stale.
        Satellite count, when present, gates the fix."""
        required = {"lat", "lon", "gps_alt_m"}
        if not required.issubset(self.df.columns):
            return None
        ok = self.df["lat"].notna() & self.df["lon"].notna() \
            & self.df["gps_alt_m"].notna()
        if "sats" in self.df:
            ok &= self.df["sats"].fillna(0) > 0
        if not ok.any():
            return None
        idx = ok.to_numpy().nonzero()[0]
        t_want = self.t[-1] if t is None else t
        i = idx[int(np.argmin(np.abs(self.t[idx] - t_want)))]
        if t is not None and abs(self.t[i] - t_want) > max_age_s:
            return None
        return (float(self.df["lat"].iloc[i]), float(self.df["lon"].iloc[i]),
                float(self.df["gps_alt_m"].iloc[i]))

