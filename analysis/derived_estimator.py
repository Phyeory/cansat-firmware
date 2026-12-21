"""Gyroscope signal analysis from the configured LSM6DSV channels.

Formula-only, numpy/pandas, no scipy:

- `oscillation`   sliding-window per-axis FFT of the angular rate (window
                  mean removed, so steady spin/tumble doesn't mask the
                  pendulum) → strongest frequency in [fmin, fmax] + amplitude.
    python3 derived_estimator.py SD_LOG.csv --csv out/
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import pandas as pd

from cansat_data import CanSatData


def oscillation(d: CanSatData, win_s: float = 5.0, hop_s: float = 1.0,
                fmin: float = 0.2, fmax: float = 5.0) -> pd.DataFrame:
    """Node P6: dominant angular-oscillation frequency (Hz) + amplitude (°/s)
    per hop.  The window mean is removed per window (detrend), the rfft peak
    inside [fmin, fmax] picked on the anomaly magnitude ‖gyr − mean‖."""
    required = ("gyr_x", "gyr_y", "gyr_z")
    missing = [c for c in required if c not in d.df]
    if missing:
        raise ValueError("gyro FFT requires measured channels: " + ", ".join(missing))
    t = d.t
    if len(t) < 2 or not np.isfinite(np.diff(t)).all() or np.any(np.diff(t) <= 0):
        return pd.DataFrame(columns=["t", "osc_freq_hz", "osc_amp_dps"])
    gyr = d.df[["gyr_x", "gyr_y", "gyr_z"]].to_numpy(float)
    fs = 1.0 / float(np.median(np.diff(t)))
    n_win = max(4, int(round(win_s * fs)))
    if len(t) < n_win:
        return pd.DataFrame(columns=["t", "osc_freq_hz", "osc_amp_dps"])
    hop = max(1, int(round(hop_s * fs)))
    freqs = np.fft.rfftfreq(n_win, d=1.0 / fs)
    band = np.flatnonzero((freqs >= fmin) & (freqs <= fmax))
    if not len(band):
        return pd.DataFrame(columns=["t", "osc_freq_hz", "osc_amp_dps"])
    win_fn = np.hanning(n_win)

    rows = []
    for s in range(0, max(1, len(t) - n_win + 1), hop):
        w = gyr[s:s + n_win]
        if np.isfinite(w).sum() < 0.8 * w.size:
            rows.append((t[s + n_win // 2], np.nan, np.nan))
            continue
        # per-axis detrended rfft — a magnitude FFT would full-wave-rectify a
        # single-axis wobble and double its frequency
        specs = np.abs(np.fft.rfft((w - np.nanmean(w, 0)) * win_fn[:, None],
                                   axis=0))          # [freq, axis]
        flat = int(np.argmax(specs[band, :]))        # argmax is over the
        j, i_ax = band[flat // 3], flat % 3          # flattened block

        # Hann coherent gain 0.5: amp = 2·|X|/(0.5·N) → 4·|X|/N
        rows.append((t[s + n_win // 2], float(freqs[j]),
                     float(4.0 * specs[j, i_ax] / n_win)))
    return pd.DataFrame(rows, columns=["t", "osc_freq_hz", "osc_amp_dps"])


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("log")
    ap.add_argument("--csv", metavar="DIR")
    ap.add_argument("--win", type=float, default=5.0, help="FFT window, s")
    a = ap.parse_args(argv)

    d = CanSatData(a.log)
    stem = Path(a.log).stem
    try:
        osc = oscillation(d, win_s=a.win)
    except ValueError as exc:
        ap.error(str(exc))
    fin = osc["osc_freq_hz"].dropna()
    print("  oscillation (windowed FFT of gyro anomaly):")
    if len(fin):
        top = osc.loc[fin.idxmax()]
        print(f"    median {fin.median():.2f} Hz, max amp "
              f"{osc['osc_amp_dps'].max():.1f} °/s @ {top['osc_freq_hz']:.2f} Hz")
    if a.csv:
        out = Path(a.csv)
        out.mkdir(parents=True, exist_ok=True)
        f1 = out / f"{stem}_oscillation.csv"
        osc.to_csv(f1, index=False, float_format="%.4f")
        print(f"  wrote {f1}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
