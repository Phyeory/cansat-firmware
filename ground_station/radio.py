"""UK 433 MHz ISM radio settings, validation and airtime model."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace
from typing import Any, Mapping

DEFAULT_FREQUENCY_HZ = 434_000_000
DEFAULT_POWER_DBM = 10
DEFAULT_BANDWIDTH_KHZ = 250
DEFAULT_SPREADING_FACTOR = 7
DEFAULT_CODING_RATE_NUM = 4
DEFAULT_CODING_RATE_DEN = 5
DEFAULT_SYNC_WORD = 0x12
DEFAULT_CRC_ON = 1

UK_MIN_FREQUENCY_HZ = 433_050_000
UK_MAX_FREQUENCY_HZ = 434_790_000
UK_MAX_POWER_DBM = 10
UK_LOW_POWER_DBM = 1
UK_MAX_DUTY_PERCENT = 10.0
UK_TELEMETRY_PAYLOAD = 80
TELEMETRY_PERIOD_MS = 1000.0

SUPPORTED_BANDWIDTHS_KHZ = (125, 250, 500)
SUPPORTED_SPREADING_FACTORS = range(7, 13)
SUPPORTED_CODING_RATES = ((4, 5), (4, 6), (4, 7), (4, 8))
MAX_RADIO_POWER_DBM = 17


@dataclass(frozen=True)
class RadioSettings:
    frequency_hz: int = DEFAULT_FREQUENCY_HZ
    power_dbm: int = DEFAULT_POWER_DBM
    bandwidth_khz: int = DEFAULT_BANDWIDTH_KHZ
    spreading_factor: int = DEFAULT_SPREADING_FACTOR
    coding_rate_num: int = DEFAULT_CODING_RATE_NUM
    coding_rate_den: int = DEFAULT_CODING_RATE_DEN
    sync_word: int = DEFAULT_SYNC_WORD
    crc_on: int = DEFAULT_CRC_ON

    @property
    def frequency_mhz(self) -> float:
        return self.frequency_hz / 1_000_000.0

    def supported_errors(self) -> list[str]:
        errors: list[str] = []
        if not isinstance(self.frequency_hz, int) or self.frequency_hz <= 0:
            errors.append("frequency_hz must be a positive integer")
        if not isinstance(self.power_dbm, int) or not 0 <= self.power_dbm <= MAX_RADIO_POWER_DBM:
            errors.append(f"power_dbm must be between 0 and {MAX_RADIO_POWER_DBM} dBm")
        if self.bandwidth_khz not in SUPPORTED_BANDWIDTHS_KHZ:
            errors.append("bandwidth_khz must be one of 125, 250, 500 kHz")
        if self.spreading_factor not in SUPPORTED_SPREADING_FACTORS:
            errors.append("spreading_factor must be between 7 and 12")
        if (self.coding_rate_num, self.coding_rate_den) not in SUPPORTED_CODING_RATES:
            errors.append("coding rate must be one of 4/5, 4/6, 4/7, 4/8")
        if self.sync_word not in range(0, 256):
            errors.append("sync_word must be a byte (0x00-0xFF)")
        if self.crc_on not in (0, 1):
            errors.append("crc_on must be 0 or 1")
        return errors

    def supported(self) -> bool:
        return not self.supported_errors()

    def airtime_ms(self, payload_len: int = UK_TELEMETRY_PAYLOAD) -> float:
        if not self.supported() or payload_len < 0:
            return -1.0
        sf = self.spreading_factor
        low_data_rate = 1 if (sf >= 11 and self.bandwidth_khz == 125) else 0
        crc_bytes = 16 if self.crc_on else 0
        numerator = 8 * payload_len - 4 * sf + 28 + crc_bytes
        denominator = 4 * (sf - 2 * low_data_rate)
        blocks = 0 if numerator <= 0 else (numerator + denominator - 1) // denominator
        coding_gain = 4 + (self.coding_rate_den - self.coding_rate_num)
        payload_symbols = 8 + blocks * coding_gain
        symbol_ms = (1 << sf) / float(self.bandwidth_khz)
        preamble_symbols = 8.0 + 4.25
        return (preamble_symbols + payload_symbols) * symbol_ms

    def duty_cycle_percent(self, payload_len: int = UK_TELEMETRY_PAYLOAD) -> float:
        airtime = self.airtime_ms(payload_len)
        if airtime < 0.0:
            return -1.0
        return airtime / TELEMETRY_PERIOD_MS * 100.0

    def uk_errors(self) -> list[str]:
        errors = self.supported_errors()
        if errors:
            return errors
        if not UK_MIN_FREQUENCY_HZ <= self.frequency_hz <= UK_MAX_FREQUENCY_HZ:
            errors.append(
                f"frequency must be within {UK_MIN_FREQUENCY_HZ / 1e6:.2f}-"
                f"{UK_MAX_FREQUENCY_HZ / 1e6:.2f} MHz for the UK 433 MHz ISM band"
            )
        if self.power_dbm > UK_MAX_POWER_DBM:
            errors.append(f"power_dbm must not exceed {UK_MAX_POWER_DBM} dBm ERP")
        if self.power_dbm > UK_LOW_POWER_DBM:
            duty = self.duty_cycle_percent()
            if duty > UK_MAX_DUTY_PERCENT:
                errors.append(
                    f"duty cycle {duty:.2f}% exceeds {UK_MAX_DUTY_PERCENT:.0f}% "
                    f"at {self.power_dbm} dBm; use <= {UK_LOW_POWER_DBM} dBm "
                    "for continuous operation"
                )
        return errors

    def uk_legal(self) -> bool:
        return not self.uk_errors()

    def with_updates(self, **changes: Any) -> "RadioSettings":
        return replace(self, **changes)

    def to_dict(self) -> dict[str, int]:
        return {
            "frequency_hz": self.frequency_hz,
            "power_dbm": self.power_dbm,
            "bandwidth_khz": self.bandwidth_khz,
            "spreading_factor": self.spreading_factor,
            "coding_rate_num": self.coding_rate_num,
            "coding_rate_den": self.coding_rate_den,
            "sync_word": self.sync_word,
            "crc_on": self.crc_on,
        }

    @classmethod
    def from_dict(cls, values: Mapping[str, Any]) -> "RadioSettings":
        defaults = cls()
        return cls(
            frequency_hz=int(values.get("frequency_hz", defaults.frequency_hz)),
            power_dbm=int(values.get("power_dbm", defaults.power_dbm)),
            bandwidth_khz=int(values.get("bandwidth_khz", defaults.bandwidth_khz)),
            spreading_factor=int(values.get("spreading_factor", defaults.spreading_factor)),
            coding_rate_num=int(values.get("coding_rate_num", defaults.coding_rate_num)),
            coding_rate_den=int(values.get("coding_rate_den", defaults.coding_rate_den)),
            sync_word=int(values.get("sync_word", defaults.sync_word)),
            crc_on=int(values.get("crc_on", defaults.crc_on)),
        )

    def summary(self) -> dict[str, Any]:
        airtime = self.airtime_ms()
        duty = self.duty_cycle_percent()
        errors = self.uk_errors()
        return {
            "settings": self.to_dict(),
            "frequency_mhz": round(self.frequency_mhz, 6),
            "airtime_ms": round(airtime, 3) if airtime >= 0 else None,
            "duty_cycle_percent": round(duty, 3) if duty >= 0 else None,
            "uk_legal": not errors,
            "uk_errors": errors,
            "supported_errors": self.supported_errors(),
        }


DEFAULT_RADIO = RadioSettings()
