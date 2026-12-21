"""Plot configured sensor measurements and calculations supported by a log.

Plots are generated conditionally: altitude profiles need pressure or GNSS;
filtered velocity needs altitude plus acceleration; attitude/gyro spectra need
the LSM6DSV channels. Nothing is fabricated for absent sensors.

    python3 plot_flight.py SD_LOG.csv --out plots/ [--pad-s 5]
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

from cansat_data import CanSatData
from atmosphere_estimator import estimate as atmosphere_estimate
from profile_estimator import binned_profile, gnss_baro_dh
from derived_estimator import oscillation
from chemical_estimator import estimate as chemical_estimate
import kalman as kf

CHANNELS = {
    "temp_c": "BMP581 temperature (°C)",
    "pressure_hpa": "BMP581 pressure (hPa)",
    "bme_temp_c": "BME688 temperature (°C)",
    "bme_pressure_hpa": "BME688 pressure (hPa)",
    "rh_pct": "BME688 relative humidity (%)",
    "sht_temp_c": "SHT45 temperature (°C)",
    "sht_rh_pct": "SHT45 relative humidity (%)",
    "gas_resistance_ohm": "BME688 gas resistance (Ω)",
    "co2_ppm": "Measured CO₂ (ppm)",
    "voc_ppb": "Measured VOC (ppb)",
    "bsec_iaq": "BSEC indoor-air-quality index (estimated)",
    "bsec_static_iaq": "BSEC static IAQ (estimated)",
    "bsec_bvoc_equivalent_ppm": "BSEC breath-VOC equivalent (ppm, estimated)",
    "bsec_co2_equivalent_ppm": "BSEC CO₂ equivalent (ppm, estimated)",
    "gas_conductance_us": "Calculated gas conductance (µS)",
    "gas_log10_resistance_ohm": "Log₁₀ gas resistance (Ω)",
    "gas_resistance_ratio_first_sample": "Gas resistance / first sample",
    "acc_x": "Accel X (m/s²)", "acc_y": "Accel Y (m/s²)",
    "acc_z": "Accel Z (m/s²)",
    "gyr_x": "Gyro X (°/s)", "gyr_y": "Gyro Y (°/s)",
    "gyr_z": "Gyro Z (°/s)",
    "lat": "GNSS latitude (°)", "lon": "GNSS longitude (°)",
    "gps_alt_m": "GNSS altitude (m)",
    "alt_m": "Calculated altitude (m)",
    "v_derivative_mps": "Calculated vertical velocity (m/s)",
    "gps_minus_baro_alt_m": "GNSS minus pressure altitude (m)",
    "rho_kgm3": "Calculated air density (kg/m³)",
    "t_dew_c": "Calculated dew point (°C)",
    "abs_hum_gm3": "Calculated absolute humidity (g/m³)",
    "water_vapor_pressure_hpa": "Calculated water-vapor pressure (hPa)",
    "mixing_ratio_g_per_kg": "Calculated mixing ratio (g/kg)",
    "specific_humidity_g_per_kg": "Calculated specific humidity (g/kg)",
    "rho_moist_kgm3": "Calculated moist-air density (kg/m³)",
    "v_smooth": "Estimated vertical velocity (m/s)",
    "osc_freq_hz": "Gyro spectral peak (Hz)",
    "osc_amp_dps": "Gyro spectral amplitude (°/s)",
}


def _asc_desc_split(h: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    i_ap = int(np.nanargmax(h))
    asc = np.arange(len(h)) <= i_ap
    return asc, ~asc


def _plot_channel(ax, h, y, label):
    """One channel vs altitude: ascent solid, descent dashed, NaN-safe."""
    ok = np.isfinite(h) & np.isfinite(y)
    asc, desc = _asc_desc_split(h)
    if ok[asc].sum() > 1:
        ax.plot(y[asc & ok], h[asc & ok], "-", label="ascent")
    if ok[desc].sum() > 1:
        ax.plot(y[desc & ok], h[desc & ok], "--", label="descent")
    ax.set_xlabel(label)
    ax.set_ylabel("Altitude (m)")
    ax.grid(alpha=0.3)


def make_plots(d: CanSatData, out: Path, pad_s: float = 5.0,
               stem: str = "flight") -> list[Path]:
    """Plot measured channels and explicitly labelled, input-backed calculations."""
    out.mkdir(parents=True, exist_ok=True)
    series = {name: d.df[name].to_numpy(float) for name in d.df.columns
              if name in CHANNELS and name != "alt_m"}
    altitude = d.df["alt_m"].to_numpy(float) if "alt_m" in d.df else None
    if altitude is not None:
        series["alt_m"] = altitude
    if {"gps_alt_m", "alt_m"}.issubset(d.df.columns) \
            and d.altitude_source == "pressure":
        series["gps_minus_baro_alt_m"] = gnss_baro_dh(d)["dh_m"].to_numpy(float)
    calculated = atmosphere_estimate(d)
    chemical = chemical_estimate(d)
    for frame in (calculated, chemical):
        for name in frame.columns:
            if name != "t":
                series[name] = frame[name].to_numpy(float)

    imu = {"acc_x", "acc_y", "acc_z", "gyr_x", "gyr_y", "gyr_z"}
    have_imu = imu.issubset(d.df.columns)
    if altitude is not None and "acc_z" in d.df \
            and d.altitude_source == "pressure":
        attitude = kf.attitude_filter(d, pad_s=pad_s) if have_imu else None
        alt_filter = kf.altitude_filter(d, att=attitude, pad_s=pad_s)
        series["h_smooth"] = alt_filter["h_smooth"].to_numpy(float)
        series["v_smooth"] = alt_filter["v_smooth"].to_numpy(float)
        altitude = series["h_smooth"]
    elif altitude is not None and len(d) > 1:
        _, series["v_derivative_mps"] = d.get_vel()

    if have_imu:
        attitude = kf.attitude_filter(d, pad_s=pad_s)
        for name in ("roll_deg", "pitch_deg", "yaw_deg", "sigma_tilt_deg"):
            series[name] = attitude[name].to_numpy(float)
        osc = oscillation(d)
        osc = osc.set_index("t").reindex(d.t).interpolate(
            limit_direction="both").reset_index()
        for name in ("osc_freq_hz", "osc_amp_dps"):
            series[name] = osc[name].to_numpy(float)

    written: list[Path] = []

    def save(fig, name):
        path = out / f"{stem}_{name}.png"
        fig.tight_layout()
        fig.savefig(path, dpi=150)
        plt.close(fig)
        written.append(path)

    # Plot each measured/calculated channel against altitude only when altitude exists.
    if altitude is not None and np.isfinite(altitude).sum() > 1:
        for channel, label in CHANNELS.items():
            if channel == "alt_m" or channel not in series \
                    or np.isfinite(series[channel]).sum() < 2:
                continue
            fig, ax = plt.subplots(figsize=(5, 7))
            _plot_channel(ax, altitude, series[channel], label)
            ax.set_title(f"{label} vs altitude")
            ax.legend(fontsize=8)
            save(fig, f"alt_{channel}")

        profile_channels = [name for name in CHANNELS if name in d.df
                            and name not in {"lat", "lon", "gps_alt_m", "alt_m"}]
        if profile_channels:
            profile = binned_profile(d, 50.0, profile_channels)
            mean_cols = [name for name in profile if name.endswith("_mean")]
            if len(profile) and mean_cols:
                values = profile[mean_cols].to_numpy(float)
                fig, ax = plt.subplots(figsize=(max(6, len(mean_cols) * 1.2), 5))
                image = ax.imshow(values, aspect="auto", cmap="viridis")
                ax.set_yticks(range(len(profile)))
                ax.set_yticklabels([f"{v:.0f}" for v in profile["bin_m"]])
                ax.set_xticks(range(len(mean_cols)))
                ax.set_xticklabels([c.removesuffix("_mean") for c in mean_cols],
                                   rotation=30, ha="right")
                ax.set_ylabel("Altitude bin centre (m)")
                ax.set_title("Measured channels binned by altitude")
                fig.colorbar(image, ax=ax, label="channel units")
                save(fig, "altitude_profile")

    # Always offer time-series plots for present, finite numeric channels.
    plot_channels = [name for name in CHANNELS if name in series
                     and np.isfinite(series[name]).sum() > 1]
    if plot_channels:
        ncols = 3
        nrows = int(np.ceil(len(plot_channels) / ncols))
        fig, axes = plt.subplots(nrows, ncols, figsize=(5 * ncols, 3 * nrows),
                                 squeeze=False)
        for ax, name in zip(axes.ravel(), plot_channels):
            ax.plot(d.t, series[name], linewidth=1)
            ax.set_title(CHANNELS[name])
            ax.set_xlabel("Time (s)")
            ax.grid(alpha=0.3)
        for ax in axes.ravel()[len(plot_channels):]:
            ax.axis("off")
        save(fig, "time_series")
    return written


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("log")
    ap.add_argument("--out", default="plots", help="output directory")
    ap.add_argument("--pad-s", type=float, default=5.0)
    a = ap.parse_args(argv)

    d = CanSatData(a.log)
    written = make_plots(d, Path(a.out), pad_s=a.pad_s,
                         stem=Path(a.log).stem)
    print(f"  {len(written)} plots written to {a.out}/ "
          f"(altitude = KF-smoothed, ascent solid / descent dashed)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
