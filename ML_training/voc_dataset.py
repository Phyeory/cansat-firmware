"""Build voc_train.npz and voc_test.npz from CSV logs, ready for main.py.

Usage:  python voc_dataset.py FLIGHT1.csv [FLIGHT2.csv ...]

Each log needs t_ms and real voc_ppb readings. The first 80% of each flight
is used for training and the last 20% for testing.
"""

import sys
import numpy as np
import pandas as pd

TARGET = "voc_ppb"
# the bsec_* columns are left out on purpose: they are already estimates of
# air quality/VOC, so using them would give the model the answer.
SENSORS = ["temp_c", "pressure_hpa", "bme_temp_c", "bme_pressure_hpa", "rh_pct",
           "gas_resistance_ohm", "sht_temp_c", "sht_rh_pct", "co2_ppm"]
TRAIN_FRACTION = 0.8
WINDOW = 10    # rows per window in X_win
MAX_GAP = 5    # fill a sensor dropout with its last value for up to this many rows


def load(path):
    """Read one log, returning numeric columns sorted by time."""
    raw = pd.read_csv(path, dtype=str, comment="#")
    raw.columns = [c.strip() for c in raw.columns]
    for needed in ("t_ms", TARGET):
        if needed not in raw:
            sys.exit(f"{path}: no {needed} column, so it can't be used for VOC training")
    keep = [c for c in ["t_ms", TARGET, *SENSORS] if c in raw]
    df = raw[keep].apply(pd.to_numeric, errors="coerce")
    df = df.replace([np.inf, -np.inf], np.nan).dropna(subset=["t_ms"])
    df = df.sort_values("t_ms").drop_duplicates("t_ms", keep="last").reset_index(drop=True)
    if df[TARGET].notna().sum() == 0:
        sys.exit(f"{path}: the {TARGET} column is empty")
    df["t"] = (df["t_ms"] - df["t_ms"].iloc[0]) / 1000.0
    return df


def add_derived(df):
    """Air density, dew point and absolute humidity (same as the ozone files)."""
    if {"temp_c", "pressure_hpa"} <= set(df):
        df["rho_kgm3"] = df["pressure_hpa"] * 100 / (287.05 * (df["temp_c"] + 273.15)) # ideal gas law
    if {"sht_temp_c", "sht_rh_pct"} <= set(df):
        temp, rh = df["sht_temp_c"], df["sht_rh_pct"].clip(0.1, 100)
        vapour = rh / 100 * 6.112 * np.exp(17.62 * temp / (243.12 + temp))
        g = np.log(vapour / 6.112)
        df["t_dew_c"] = 243.12 * g / (17.62 - g)
        df["abs_hum_gm3"] = 216.7 * vapour / (temp + 273.15)
    return df


def make_windows(X_norm, y, flight):
    """Last WINDOW rows of inputs -> VOC at the final row, never mixing flights."""
    X_win, y_win = [], []
    for end in range(WINDOW, len(y) + 1):
        if flight[end - WINDOW] == flight[end - 1]:
            X_win.append(X_norm[end - WINDOW:end].T)
            y_win.append(y[end - 1])
    shape = (-1, X_norm.shape[1], WINDOW)
    return np.array(X_win, np.float32).reshape(shape), np.array(y_win, np.float32)


def main(paths):
    if not paths:
        sys.exit(__doc__)
    flights = [load(p) for p in paths]

    # use only sensors that are working (at least half the rows) in every flight
    sensors = [c for c in SENSORS if all(c in f and f[c].notna().mean() >= 0.5 for f in flights)]
    skipped = [c for c in SENSORS if c not in sensors]
    if skipped:
        print("Skipped (missing or mostly empty):", ", ".join(skipped))
    if not sensors:
        sys.exit("No usable sensor columns found")
    if "gas_resistance_ohm" in skipped:
        print("Warning: no gas_resistance_ohm, the main sensor that reacts to VOCs")

    train, test = [], []
    for number, (path, df) in enumerate(zip(paths, flights)):
        df = df[["t", TARGET, *sensors]].copy()
        df[sensors] = df[sensors].ffill(limit=MAX_GAP)   # inputs only, never the VOC answer
        df = add_derived(df).dropna().reset_index(drop=True)
        df["flight"] = number
        cut = int(len(df) * TRAIN_FRACTION)
        if cut < 1 or cut == len(df):
            sys.exit(f"{path}: only {len(df)} complete rows, not enough to split")
        train.append(df.iloc[:cut])
        test.append(df.iloc[cut:])
    train, test = pd.concat(train), pd.concat(test)
    names = [c for c in train if c not in ("t", TARGET, "flight")]

    # averages and spreads come from the training rows only
    x_mu, x_std = train[names].mean().to_numpy(), train[names].std(ddof=0).to_numpy()
    y_mu, y_std = train[TARGET].mean(), train[TARGET].std(ddof=0)
    x_std = np.where(x_std < 1e-6, 1.0, x_std)
    y_std = y_std if y_std > 1e-6 else 1.0

    for label, df in (("train", train), ("test", test)):
        X, y = df[names].to_numpy(float), df[TARGET].to_numpy(float)
        flight = df["flight"].to_numpy(np.int16)
        X_norm = (X - x_mu) / x_std
        X_win, y_win = make_windows(X_norm, y, flight)
        arrays = dict(X=X, X_norm=X_norm, y=y, y_norm=(y - y_mu) / y_std, t=df["t"],
                      x_mu=x_mu, x_std=x_std, y_mu=y_mu, y_std=y_std,
                      X_win=X_win, y_win=y_win)
        arrays = {k: np.asarray(v, dtype=np.float32) for k, v in arrays.items()}
        np.savez(f"voc_{label}.npz", flight=flight, feature_names=np.array(names), **arrays)
        print(f"voc_{label}.npz: {len(y)} rows, {len(names)} inputs, "
              f"VOC {y.min():.1f} to {y.max():.1f} ppb")


if __name__ == "__main__":
    main(sys.argv[1:])
