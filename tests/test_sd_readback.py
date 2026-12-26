"""Readback + analysis-loader tests for the raw-sector SD CSV layout."""
from __future__ import annotations

import sys
from pathlib import Path

import pandas as pd
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "analysis"))

import atmosphere_estimator as atmosphere
from cansat_data import CanSatData
from chemical_estimator import estimate as chemistry_estimate
from sd_readback import CSV_START_LBA, SECTOR_SIZE, extract_csv, read_raw_csv

# Mirrors CANSAT_CSV_HEADER in firmware/App/Telemetry/inc/cansat_telemetry_format.h.
# The first 23 columns are the original stream, unchanged, so logs written by
# older firmware still load.
BASE_HEADER = ("t_ms,seq,temp_c,pressure_hpa,bme_temp_c,bme_pressure_hpa,rh_pct,"
               "gas_resistance_ohm,sht_temp_c,sht_rh_pct,acc_x,acc_y,acc_z,gyr_x,"
               "gyr_y,gyr_z,lat,lon,gps_alt_m,sats,mag_x,mag_y,mag_z")
HEADER = (BASE_HEADER + ",gas_heater_step,gas_heater_temp_c,"
          "bsec_iaq,bsec_iaq_accuracy,bsec_static_iaq,bsec_co2_equivalent_ppm,"
          "bsec_bvoc_equivalent_ppm,bsec_gas_percentage,bsec_comp_gas_ohm,"
          "bsec_stabilized,bsec_run_in")
# Extra columns of the firmware built with the BSEC gas-scan solution.
GAS_CLASS_HEADER = (HEADER + ",bsec_gas_estimate_1,bsec_gas_estimate_2,"
                    "bsec_gas_estimate_3,bsec_gas_estimate_4,bsec_gas_estimate_accuracy")


def _make_image(tmp_path: Path, rows: list[str], blocks: int = 3, header: str = HEADER) -> Path:
    stream = (header + "\n" + "".join(row + "\n" for row in rows)).encode()
    chunks = [stream[i:i + SECTOR_SIZE] for i in range(0, len(stream), SECTOR_SIZE)]
    image = bytearray(b"\xff" * ((CSV_START_LBA + blocks) * SECTOR_SIZE))
    for index, chunk in enumerate(chunks):
        if len(chunk) < SECTOR_SIZE:
            chunk += b"\n" * (SECTOR_SIZE - len(chunk))
        offset = (CSV_START_LBA + index) * SECTOR_SIZE
        image[offset:offset + SECTOR_SIZE] = chunk
    path = tmp_path / "card.img"
    path.write_bytes(image)
    return path


def test_raw_sector_readback_loads_in_analysis(tmp_path):
    rows = [
        "1000,1,20.00,1013.25,20.10,1013.20,45.00,80000.0,20.05,46.00,"
        "0.00,0.00,9.81,0.00,0.00,0.00,,,,,,,",
        "1100,2,20.00,1013.00,20.10,1012.95,45.00,79900.0,20.05,46.00,"
        "0.01,0.00,9.80,0.10,0.00,0.00,51.50000,-1.30000,112.5,8,12.34,-2.00,45.00",
    ]
    path = _make_image(tmp_path, rows)
    out = tmp_path / "flight.csv"

    extract_csv(path, out)
    text = out.read_text()
    assert text.startswith(HEADER + "\n")
    assert len(text.strip().splitlines()) == 1 + len(rows)

    data = CanSatData(out)
    assert len(data) == len(rows)
    assert data.altitude_source == "pressure"
    assert data.df["sht_temp_c"].iloc[0] == pytest.approx(20.05)
    assert data.df["bme_pressure_hpa"].iloc[1] == pytest.approx(1012.95)
    assert data.df["sats"].iloc[1] == 8

    est = atmosphere.estimate(data)
    assert "rho_kgm3" in est.columns
    assert "t_dew_c" in est.columns


def test_readback_stops_at_erased_sector_and_trims_padding(tmp_path):
    path = _make_image(tmp_path, ["2000,1,20.00,1013.25,,,,,,,,,,,,,,,,,,,"], blocks=4)
    text = read_raw_csv(path)
    assert text.count("\n") == 2
    assert text.endswith("\n")


def test_readback_limit_and_errors(tmp_path):
    path = _make_image(tmp_path, ["3000,1,"], blocks=2)
    assert "3000,1" in read_raw_csv(path, max_blocks=1)

    empty = tmp_path / "erased.img"
    empty.write_bytes(b"\xff" * ((CSV_START_LBA + 2) * SECTOR_SIZE))
    with pytest.raises(ValueError):
        read_raw_csv(empty)
    with pytest.raises(ValueError):
        read_raw_csv(path, start_lba=-1)
    with pytest.raises(ValueError):
        read_raw_csv(path, max_blocks=0)

def test_readback_drops_padding_between_sectors(tmp_path):
    row1 = "1000,1,20.00,1013.25,,,,,,,,,,,,,,,,,,,"
    row2 = "1100,2,20.10,1013.20,,,,,,,,,,,,,,,,,,,"
    first = (HEADER + "\n" + row1 + "\n").encode()
    first = first.ljust(SECTOR_SIZE, b"\n")
    second = (row2 + "\n").encode().ljust(SECTOR_SIZE, b"\n")
    image = bytearray(b"\xff" * ((CSV_START_LBA + 2) * SECTOR_SIZE))
    image[CSV_START_LBA * SECTOR_SIZE:(CSV_START_LBA + 1) * SECTOR_SIZE] = first
    image[(CSV_START_LBA + 1) * SECTOR_SIZE:(CSV_START_LBA + 2) * SECTOR_SIZE] = second
    path = tmp_path / "padded.img"
    path.write_bytes(image)

    lines = read_raw_csv(path).splitlines()
    assert lines == [HEADER, row1, row2]


COLUMNS = HEADER.split(",")


def _row(header, **fields):
    """Build one CSV row from named fields; unlisted ones stay empty."""
    names = header.split(",")
    values = {names.index(name) + 1: str(value) for name, value in fields.items()}
    return ",".join(values.get(index, "") for index in range(1, len(names) + 1))


def test_gas_scan_and_bsec_columns_load(tmp_path):
    """A heater-step row, a BSEC row and an empty row, as the firmware writes them."""
    quiet = dict(temp_c=20.00, pressure_hpa=1013.25, sht_temp_c=20.05,
                 sht_rh_pct=46.00, acc_z=9.81)
    rows = [
        # BME688 heater step 3 (100 degC) with a valid gas reading; no BSEC output yet.
        _row(HEADER, **{**quiet, "t_ms": 1000, "seq": 1, "bme_temp_c": 21.80,
                        "bme_pressure_hpa": 1013.00, "rh_pct": 45.00,
                        "gas_resistance_ohm": 80000.0, "gas_heater_step": 3,
                        "gas_heater_temp_c": 100}),
        # Same scan, step 4 (200 degC), but the gas reading was invalid and stays empty.
        _row(HEADER, **{**quiet, "t_ms": 1100, "seq": 2, "bme_temp_c": 21.81,
                        "bme_pressure_hpa": 1013.01, "rh_pct": 45.10,
                        "gas_heater_step": 4, "gas_heater_temp_c": 200}),
        # No new heater step; BSEC produced its air-quality outputs.
        _row(HEADER, **{**quiet, "t_ms": 1200, "seq": 3, "bsec_iaq": 25.00,
                        "bsec_iaq_accuracy": 0, "bsec_static_iaq": 25.00,
                        "bsec_co2_equivalent_ppm": 400.0,
                        "bsec_bvoc_equivalent_ppm": 0.500,
                        "bsec_gas_percentage": 50.0, "bsec_comp_gas_ohm": 60000.0,
                        "bsec_stabilized": 0, "bsec_run_in": 0}),
        # Nothing new on either channel.
        _row(HEADER, **{**quiet, "t_ms": 1300, "seq": 4}),
    ]
    assert all(row.count(",") == len(COLUMNS) - 1 for row in rows)
    path = _make_image(tmp_path, rows)
    out = tmp_path / "flight.csv"

    extract_csv(path, out)

    data = CanSatData(out)
    assert len(data) == len(rows)
    assert data.df["gas_heater_step"].tolist()[:2] == [3, 4]
    assert data.df["gas_heater_temp_c"].iloc[1] == 200
    assert data.df["bme_pressure_hpa"].iloc[0] == pytest.approx(1013.00)
    assert data.df["gas_resistance_ohm"].iloc[0] == pytest.approx(80000.0)
    assert data.df["gas_resistance_ohm"].iloc[1:].isna().all()
    assert data.df["bme_temp_c"].iloc[2:].isna().all()
    assert data.df["bsec_iaq"].iloc[2] == pytest.approx(25.0)
    assert data.df["bsec_iaq_accuracy"].iloc[2] == 0
    assert data.df["bsec_co2_equivalent_ppm"].iloc[2] == pytest.approx(400.0)
    assert data.df["bsec_bvoc_equivalent_ppm"].iloc[2] == pytest.approx(0.5)
    assert data.df["bsec_comp_gas_ohm"].iloc[2] == pytest.approx(60000.0)
    assert data.df["bsec_iaq"].iloc[[0, 1, 3]].isna().all()
    assert "bsec_gas_estimate_1" not in data.df.columns

    result = chemistry_estimate(data)
    assert "bsec_comp_gas_ohm" in result.columns
    assert "bsec_stabilized" in result.columns
    assert "gas_conductance_us" in result.columns


def test_gas_class_columns_load(tmp_path):
    """Firmware built with the gas-scan solution appends the class-probability columns."""
    row = _row(GAS_CLASS_HEADER, t_ms=1000, seq=1, gas_heater_step=9, gas_heater_temp_c=320,
               bsec_gas_estimate_1=0.050, bsec_gas_estimate_2=0.950,
               bsec_gas_estimate_accuracy=3)
    assert row.count(",") == GAS_CLASS_HEADER.count(",")
    path = _make_image(tmp_path, [row], header=GAS_CLASS_HEADER)
    out = tmp_path / "gas_classes.csv"

    extract_csv(path, out)

    data = CanSatData(out)
    assert data.df["bsec_gas_estimate_2"].iloc[0] == pytest.approx(0.950)
    assert data.df["bsec_gas_estimate_accuracy"].iloc[0] == 3
    assert data.df["bsec_gas_estimate_3"].isna().all()


def test_legacy_23_column_log_still_loads(tmp_path):
    rows = ["1000,1,20.00,1013.25,,,,,,,,,,,,,,,,,,,"]
    assert BASE_HEADER.split(",") == HEADER.split(",")[:23]
    path = _make_image(tmp_path, rows, header=BASE_HEADER)
    out = tmp_path / "legacy.csv"

    extract_csv(path, out)

    data = CanSatData(out)
    assert len(data) == 1
    assert data.altitude_source == "pressure"
    # The loader keeps only the columns a log actually carries.
    assert "gas_heater_step" not in data.df.columns
    assert "bsec_iaq" not in data.df.columns
