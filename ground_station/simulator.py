"""Deterministic simulated CanSat for tests and the `--sim` mode."""

from __future__ import annotations

import math
import random
import time
from typing import Callable

from .protocol import (
    CMD_DEBUG,
    CMD_DEPLOY_FINS,
    CMD_DEPLOY_PARACHUTE,
    CMD_PING,
    CMD_SET_ARMED,
    CMD_SET_RADIO,
    DEBUG_DEVICE_IDS,
    FLAG_ARMED,
    FLAG_FINS_DEPLOYED,
    FLAG_GAS_VALID,
    FLAG_PARACHUTE_DEPLOYED,
    FRAME_BME688_VALID,
    FRAME_BMP581_VALID,
    FRAME_GNSS_VALID,
    FRAME_LSM6DSV_VALID,
    FRAME_MLX90395_VALID,
    FRAME_SHT45_VALID,
    RESULT_INVALID,
    RESULT_OK,
    RESULT_REJECTED,
    RESULT_UNARMED,
    STATE_ASCENT,
    STATE_DESCENT,
    STATE_INIT,
    STATE_LANDING,
    Ack,
    Command,
    DebugResult,
    ProtocolError,
    Telemetry,
    decode_command,
)
from .radio import DEFAULT_RADIO, RadioSettings
from .receiver import ReceivedPayload

HEATER_PROFILE_TEMP_C = (320, 100, 100, 100, 200, 200, 200, 320, 320, 320)


class CanSatSimulator:
    """Models the firmware's link behaviour and a simple flight profile.

    The flight is deterministic: ``INIT`` for ``launch_delay_s``, ``ASCENT``
    for ``ascent_duration_s`` to ``apogee_altitude_m``, then a constant-rate
    parachute descent with ``LANDING`` once below ``landing_altitude_m``.
    """

    def __init__(
        self,
        *,
        start_lat: float = 50.8198,
        start_lon: float = -0.1233,
        ground_altitude_m: float = 50.0,
        telemetry_period_s: float = 1.0,
        launch_delay_s: float = 5.0,
        ascent_duration_s: float = 25.0,
        apogee_altitude_m: float = 800.0,
        descent_speed_mps: float = 12.0,
        landing_altitude_m: float = 50.0,
        loss_every: int = 0,
        seed: int = 7,
        radio: RadioSettings = DEFAULT_RADIO,
    ) -> None:
        self.start_lat = start_lat
        self.start_lon = start_lon
        self.ground_altitude_m = ground_altitude_m
        self.telemetry_period_s = telemetry_period_s
        self.launch_delay_s = launch_delay_s
        self.ascent_duration_s = ascent_duration_s
        self.apogee_altitude_m = apogee_altitude_m
        self.descent_speed_mps = descent_speed_mps
        self.landing_altitude_m = landing_altitude_m
        self.loss_every = loss_every
        self.radio = radio
        self._rng = random.Random(seed)
        self._start_time: float | None = None
        self._next_emit = telemetry_period_s
        self._seq = 0
        self.state = STATE_INIT
        self.armed = False
        self.parachute_deployed = False
        self.fins_deployed = False
        self._pending: list[bytes] = []

    @property
    def description(self) -> str:
        return "simulated CanSat"

    @property
    def descent_duration_s(self) -> float:
        return self.apogee_altitude_m / self.descent_speed_mps

    @property
    def flight_end_s(self) -> float:
        return self.launch_delay_s + self.ascent_duration_s + self.descent_duration_s

    def start(self, now_s: float) -> None:
        if self._start_time is None:
            self._start_time = now_s
            self._next_emit = self.telemetry_period_s

    def elapsed(self, now_s: float) -> float:
        if self._start_time is None:
            return 0.0
        return max(0.0, now_s - self._start_time)

    def flags(self) -> int:
        flags = 0
        if self.armed:
            flags |= FLAG_ARMED
        if self.parachute_deployed:
            flags |= FLAG_PARACHUTE_DEPLOYED
        if self.fins_deployed:
            flags |= FLAG_FINS_DEPLOYED
        flags |= FLAG_GAS_VALID
        return flags

    def _altitude_and_state(self, elapsed_s: float) -> tuple[float, int]:
        if elapsed_s <= self.launch_delay_s:
            return 0.0, STATE_INIT
        ascent_end = self.launch_delay_s + self.ascent_duration_s
        if elapsed_s < ascent_end:
            u = (elapsed_s - self.launch_delay_s) / self.ascent_duration_s
            altitude = self.apogee_altitude_m * (1.0 - (1.0 - u) ** 2)
            return altitude, STATE_ASCENT
        td = elapsed_s - ascent_end
        altitude = max(0.0, self.apogee_altitude_m - self.descent_speed_mps * td)
        if altitude > self.landing_altitude_m:
            return altitude, STATE_DESCENT
        return altitude, STATE_LANDING

    @property
    def landing_time_s(self) -> float:
        return self.launch_delay_s + self.ascent_duration_s + self.descent_duration_s

    def _horizontal_offset(self, elapsed_s: float) -> tuple[float, float]:
        t_move = min(elapsed_s, self.landing_time_s)
        if t_move <= self.launch_delay_s:
            return 0.0, 0.0
        tau = t_move - self.launch_delay_s
        heading0 = 0.8
        omega = 0.015
        speed = 2.2
        north = (speed / omega) * (math.sin(heading0 + omega * tau) - math.sin(heading0))
        east = (speed / omega) * (math.cos(heading0) - math.cos(heading0 + omega * tau))
        return north, east

    def _noise(self, sigma: float) -> float:
        return self._rng.gauss(0.0, sigma)

    def _build_telemetry(self, elapsed_s: float) -> Telemetry:
        altitude, state = self._altitude_and_state(elapsed_s)
        self.state = state
        north, east = self._horizontal_offset(elapsed_s)
        lat = self.start_lat + north / 111_320.0
        lon = self.start_lon + east / (111_320.0 * math.cos(math.radians(self.start_lat)))

        atmosphere = max(0.05, 1.0 - 2.25577e-5 * altitude)
        pressure = 1013.25 * atmosphere ** 5.25588 + self._noise(0.05)
        temp = 15.0 - 0.0065 * altitude + self._noise(0.05)
        bme_temp = temp + 0.4 + self._noise(0.05)
        bme_pressure = pressure - 0.6 + self._noise(0.05)
        rh = max(0.0, min(100.0, 55.0 + 5.0 * math.sin(elapsed_s * 0.4) + self._noise(0.2)))
        sht_rh = max(0.0, min(100.0, rh + 1.0 + self._noise(0.1)))
        gas_resistance = 60_000.0 + 15_000.0 * math.sin(elapsed_s * 0.2) + self._noise(200.0)

        if state == STATE_ASCENT:
            u = (elapsed_s - self.launch_delay_s) / self.ascent_duration_s
            v_up = (2.0 * self.apogee_altitude_m / self.ascent_duration_s) * (1.0 - u)
            acc_z = 9.81 - 2.0 * self.apogee_altitude_m / (self.ascent_duration_s ** 2)
            acc_x = self._noise(0.03)
            acc_y = self._noise(0.03)
            gyro_scale = 0.5
        elif state == STATE_DESCENT:
            v_up = -self.descent_speed_mps
            acc_z = 9.81
            acc_x = 0.12 * math.sin(elapsed_s * 2.4) + self._noise(0.02)
            acc_y = 0.10 * math.cos(elapsed_s * 1.9) + self._noise(0.02)
            gyro_scale = 3.0
        else:
            v_up = 0.0
            acc_z = 9.81
            acc_x = self._noise(0.01)
            acc_y = self._noise(0.01)
            gyro_scale = 0.2
        del v_up
        acc_z += self._noise(0.02)
        gyr_x = gyro_scale * math.sin(elapsed_s * 1.7) + self._noise(0.25)
        gyr_y = gyro_scale * math.cos(elapsed_s * 1.3) + self._noise(0.25)
        gyr_z = self._noise(0.2)

        mag_x = 20.0 + self._noise(0.3)
        mag_y = -10.0 + self._noise(0.3)
        mag_z = 40.0 + self._noise(0.3)
        sats = max(4, min(14, int(round(10 + 2 * math.sin(elapsed_s / 15.0)))))

        step = int(elapsed_s) % len(HEATER_PROFILE_TEMP_C)
        self._seq = (self._seq + 1) & 0xFFFFFFFF
        if self._seq == 0:
            self._seq = 1
        return Telemetry(
            seq=self._seq,
            t_ms=int(round(elapsed_s * 1000.0)),
            state=state,
            flags=self.flags(),
            valid_mask=(
                FRAME_BMP581_VALID
                | FRAME_BME688_VALID
                | FRAME_LSM6DSV_VALID
                | FRAME_MLX90395_VALID
                | FRAME_SHT45_VALID
                | FRAME_GNSS_VALID
            ),
            temp_c=temp,
            pressure_hpa=pressure,
            bme_temp_c=bme_temp,
            bme_pressure_hpa=bme_pressure,
            rh_pct=rh,
            gas_resistance_ohm=max(0.0, gas_resistance),
            sht_temp_c=temp + 0.1 + self._noise(0.05),
            sht_rh_pct=sht_rh,
            acc_x=acc_x,
            acc_y=acc_y,
            acc_z=acc_z,
            gyr_x=gyr_x,
            gyr_y=gyr_y,
            gyr_z=gyr_z,
            lat_deg=lat,
            lon_deg=lon,
            gps_alt_m=self.ground_altitude_m + altitude,
            sats=sats,
            mag_x_uT=mag_x,
            mag_y_uT=mag_y,
            mag_z_uT=mag_z,
            gas_heater_step=step,
            gas_heater_temp_c=HEATER_PROFILE_TEMP_C[step],
        )

    def tick(self, now_s: float) -> list[bytes]:
        if self._start_time is None:
            self.start(now_s)
        elapsed = self.elapsed(now_s)
        self.state = self._altitude_and_state(elapsed)[1]
        generated: list[bytes] = []
        max_burst = 10
        if elapsed + 1e-9 >= self._next_emit:
            missed = int(
                (elapsed + 1e-9 - self._next_emit) / self.telemetry_period_s
            ) + 1
            if missed > max_burst:
                self._next_emit += (missed - max_burst) * self.telemetry_period_s
        produced = 0
        while elapsed + 1e-9 >= self._next_emit and produced < max_burst:
            telemetry = self._build_telemetry(self._next_emit)
            self._next_emit += self.telemetry_period_s
            produced += 1
            if self.loss_every > 0 and telemetry.seq % self.loss_every == 0:
                continue
            generated.append(telemetry.encode())
        return generated

    def receive(self, payload: bytes, now_s: float) -> bytes | None:
        if self._start_time is None:
            self.start(now_s)
        elapsed = self.elapsed(now_s)
        _, self.state = self._altitude_and_state(elapsed)
        try:
            command = decode_command(payload)
        except ProtocolError:
            return None

        result = RESULT_INVALID
        reported: RadioSettings | None = None

        if command.command_id == CMD_PING:
            result = RESULT_OK
        elif command.command_id == CMD_SET_ARMED:
            if command.armed:
                self.armed = True
            else:
                self.armed = False
                self.parachute_deployed = False
                self.fins_deployed = False
            result = RESULT_OK
        elif command.command_id == CMD_DEPLOY_PARACHUTE:
            if not self.armed:
                result = RESULT_UNARMED
            else:
                self.parachute_deployed = True
                result = RESULT_OK
        elif command.command_id == CMD_DEPLOY_FINS:
            if not self.armed:
                result = RESULT_UNARMED
            else:
                self.fins_deployed = True
                result = RESULT_OK
        elif command.command_id == CMD_SET_RADIO:
            requested = command.radio
            if requested is None or requested.supported_errors():
                result = RESULT_INVALID
            elif requested.uk_errors():
                result = RESULT_REJECTED
            else:
                result = RESULT_OK
                reported = requested
        elif command.command_id == CMD_DEBUG:
            result = RESULT_OK
            ok_mask = 0
            for device in DEBUG_DEVICE_IDS:
                ok_mask |= 1 << (device - 1)
            self._pending.append(
                DebugResult(
                    seq=command.seq,
                    t_ms=int(round(elapsed * 1000.0)),
                    ok_mask=ok_mask,
                ).encode()
            )

        ack = Ack(
            seq=command.seq,
            acked_cmd=command.command_id,
            result=result,
            state=self.state,
            flags=self.flags(),
            radio=reported if reported is not None else self.radio,
            t_ms=int(round(elapsed * 1000.0)),
        )
        if result == RESULT_OK and reported is not None:
            self.radio = reported
        return ack.encode()

    def take_pending(self) -> list[bytes]:
        """Packets queued by the last command after its ACK (DEBUG result)."""
        pending = self._pending
        self._pending = []
        return pending


class SimulatedTransport:
    """In-process transport backed by :class:`CanSatSimulator`."""

    def __init__(
        self,
        simulator: CanSatSimulator | None = None,
        *,
        now_fn: Callable[[], float] = time.monotonic,
    ) -> None:
        self.simulator = simulator or CanSatSimulator()
        self._now = now_fn
        self._queue: list[ReceivedPayload] = []
        self._opened = False

    @property
    def description(self) -> str:
        return self.simulator.description

    def open(self) -> None:
        if not self._opened:
            self.simulator.start(self._now())
            self._opened = True

    def close(self) -> None:
        self._opened = False

    def send(self, payload: bytes) -> None:
        if not self._opened:
            self.open()
        now = self._now()
        for telemetry in self.simulator.tick(now):
            self._queue.append(ReceivedPayload(telemetry, {}))
        reply = self.simulator.receive(payload, now)
        if reply is not None:
            self._queue.append(ReceivedPayload(reply, {}))
        for followup in self.simulator.take_pending():
            self._queue.append(ReceivedPayload(followup, {}))

    def poll(self) -> list[ReceivedPayload]:
        if not self._opened:
            self.open()
        now = self._now()
        for telemetry in self.simulator.tick(now):
            self._queue.append(ReceivedPayload(telemetry, {}))
        out = self._queue
        self._queue = []
        return out
