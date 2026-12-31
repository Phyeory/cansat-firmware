"""Ground-station core: link handling, telemetry history and remote control."""

from __future__ import annotations

import csv
import io
import threading
import time
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
from typing import Any, Callable

from . import protocol
from .protocol import (
    CMD_DEBUG,
    CMD_DEPLOY_FINS,
    CMD_DEPLOY_PARACHUTE,
    CMD_PING,
    CMD_SET_ARMED,
    CMD_SET_RADIO,
    RESULT_FAILED,
    RESULT_INVALID,
    RESULT_OK,
    RESULT_REJECTED,
    STATE_INIT,
    VERSION,
    Ack,
    Command,
    DebugResult,
    ProtocolError,
    Telemetry,
    TelemetryEvent,
    command_name,
    classify_payload,
    result_name,
    state_name,
)
from .radio import (
    DEFAULT_RADIO,
    UK_LOW_POWER_DBM,
    UK_MAX_DUTY_PERCENT,
    UK_MAX_FREQUENCY_HZ,
    UK_MAX_POWER_DBM,
    UK_MIN_FREQUENCY_HZ,
    UK_TELEMETRY_PAYLOAD,
    MAX_RADIO_POWER_DBM,
    SUPPORTED_BANDWIDTHS_KHZ,
    SUPPORTED_CODING_RATES,
    TELEMETRY_PERIOD_MS,
    RadioSettings,
)
from .receiver import Transport

CSV_COLUMNS = (
    "t_ms",
    "seq",
    "temp_c",
    "pressure_hpa",
    "bme_temp_c",
    "bme_pressure_hpa",
    "rh_pct",
    "gas_resistance_ohm",
    "sht_temp_c",
    "sht_rh_pct",
    "acc_x",
    "acc_y",
    "acc_z",
    "gyr_x",
    "gyr_y",
    "gyr_z",
    "lat",
    "lon",
    "gps_alt_m",
    "sats",
    "mag_x",
    "mag_y",
    "mag_z",
    "gas_heater_step",
    "gas_heater_temp_c",
    "state",
    "flags",
    "valid_mask",
    "rx_time",
    "rx_unix",
)

_CSV_SOURCE_KEYS = {
    "lat": "lat_deg",
    "lon": "lon_deg",
    "mag_x": "mag_x_uT",
    "mag_y": "mag_y_uT",
    "mag_z": "mag_z_uT",
}


def _iso(timestamp: float | None) -> str | None:
    if timestamp is None:
        return None
    return datetime.fromtimestamp(timestamp).astimezone().isoformat(timespec="milliseconds")


def _flag_dict(value: int) -> dict[str, bool]:
    return {
        name: bool(value & bit) for bit, name in protocol.FLAG_NAMES.items()
    }


def _valid_dict(value: int) -> dict[str, bool]:
    return {
        name: bool(value & bit) for bit, name in protocol.VALID_NAMES.items()
    }


@dataclass
class CommandOutcome:
    seq: int | None
    command_id: int
    name: str
    armed: bool | None = None
    radio: dict[str, int] | None = None
    sent_unix: float | None = None
    sent_iso: str | None = None
    completed: bool = False
    ok: bool = False
    result: int | None = None
    ack: Ack | None = None
    error: str | None = None
    local_error: bool = False
    timed_out: bool = False
    latency_ms: float | None = None

    @property
    def result_name(self) -> str | None:
        return result_name(self.result) if self.result is not None else None

    def to_dict(self) -> dict[str, Any]:
        return {
            "seq": self.seq,
            "command_id": self.command_id,
            "command": self.name,
            "armed": self.armed,
            "radio": self.radio,
            "sent_time": self.sent_iso,
            "completed": self.completed,
            "ok": self.ok,
            "result": self.result,
            "result_name": self.result_name,
            "ack": self.ack.to_dict() if self.ack is not None else None,
            "error": self.error,
            "local_error": self.local_error,
            "timed_out": self.timed_out,
            "latency_ms": round(self.latency_ms, 2) if self.latency_ms is not None else None,
        }


@dataclass
class _Pending:
    outcome: CommandOutcome
    command: Command
    event: threading.Event
    sent_mono: float
    timeout: float


class GroundStation:
    """Bidirectional station state on top of a receiver transport."""

    def __init__(
        self,
        transport: Transport,
        *,
        now: Callable[[], float] = time.monotonic,
        wall: Callable[[], float] = time.time,
        command_timeout: float = 1.5,
        auto_handshake: bool = True,
        handshake_interval: float = 2.0,
        offline_timeout: float = 3.5,
        max_telemetry: int = 100_000,
        max_events: int = 2_000,
        max_commands: int = 100,
        pump_interval: float = 0.03,
    ) -> None:
        self._transport = transport
        self._now = now
        self._wall = wall
        self._command_timeout = command_timeout
        self._auto_handshake = auto_handshake
        self._handshake_interval = handshake_interval
        self._offline_timeout = offline_timeout
        self._max_telemetry = max_telemetry
        self._max_events = max_events
        self._max_commands = max_commands
        self._pump_interval = pump_interval

        self._lock = threading.RLock()
        self._io_lock = threading.Lock()
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self._started = False
        self._transport_error: str | None = None

        self._next_seq = 1
        self._pending: dict[int, _Pending] = {}
        self._commands: list[CommandOutcome] = []

        self._cansat_radio = DEFAULT_RADIO
        self._receiver_radio = DEFAULT_RADIO

        self._telemetry: list[dict[str, Any]] = []
        self._telemetry_samples = 0
        self._first_seq: int | None = None
        self._last_seq: int | None = None
        self._telemetry_received = 0
        self._telemetry_lost = 0
        self._duplicates = 0
        self._out_of_order = 0
        self._events: list[dict[str, Any]] = []
        self._events_count = 0
        self._debug_result: dict[str, Any] | None = None
        self._debug_runs = 0
        self._invalid_packets = 0
        self._acks_received = 0
        self._unmatched_acks = 0
        self._events_received = 0

        self._last_rx_mono: float | None = None
        self._last_rx_wall: float | None = None
        self._last_telemetry_mono: float | None = None
        self._last_rssi_dbm: float | None = None
        self._last_snr_db: float | None = None

        self._last_state: int | None = None
        self._last_flags: int | None = None
        self._last_valid_mask: int | None = None
        self._last_t_ms: int | None = None

        self._handshake_state = "unknown"
        self._handshake_latency_ms: float | None = None
        self._handshake_acked_mono: float | None = None
        self._handshake_error: str | None = None
        self._last_auto_ping_mono: float | None = None
        self._started_mono = self._now()

    # ------------------------------------------------------------------ lifecycle

    @property
    def started(self) -> bool:
        with self._lock:
            return self._started

    @property
    def transport(self) -> Transport:
        return self._transport

    def start(self) -> None:
        with self._lock:
            if self._started:
                return
        self._transport.open()
        with self._lock:
            self._started = True
            self._stop.clear()
            self._started_mono = self._now()
            self._thread = threading.Thread(
                target=self._pump_loop, name="cansat-station-pump", daemon=True
            )
            self._thread.start()

    def stop(self) -> None:
        with self._lock:
            self._stop.set()
            self._started = False
            thread = self._thread
            self._thread = None
            pending = list(self._pending.values())
            self._pending.clear()
        if thread is not None and thread is not threading.current_thread():
            thread.join(timeout=2.0)
        for item in pending:
            if not item.outcome.completed:
                item.outcome.completed = True
                item.outcome.error = "station stopped"
                item.event.set()
        try:
            self._transport.close()
        finally:
            self._transport_error = None

    def _pump_loop(self) -> None:
        while not self._stop.is_set():
            self.pump_once()
            self._stop.wait(self._pump_interval)

    def pump_once(self) -> None:
        """Drain transport input, expire pending commands and run auto handshake."""
        with self._io_lock:
            try:
                payloads = self._transport.poll()
            except Exception as exc:
                payloads = []
                self._transport_error = str(exc)
            else:
                self._transport_error = None
        for item in payloads:
            self.handle_payload(item.data, item.meta)
        now = self._now()
        self._expire_pending(now)
        self._maybe_auto_handshake(now)

    # ------------------------------------------------------------------ dispatch

    def _pick_seq_locked(self) -> int:
        seq = self._next_seq
        self._next_seq = (seq + 1) & 0xFFFFFFFF
        if self._next_seq == 0:
            self._next_seq = 1
        return seq

    def _record_outcome_locked(self, outcome: CommandOutcome) -> None:
        self._commands.append(outcome)
        if len(self._commands) > self._max_commands:
            del self._commands[: len(self._commands) - self._max_commands]

    def _local_failure(
        self,
        command_id: int,
        *,
        armed: bool | None,
        radio: RadioSettings | None,
        result: int,
        error: str,
    ) -> CommandOutcome:
        wall_now = self._wall()
        outcome = CommandOutcome(
            seq=None,
            command_id=command_id,
            name=command_name(command_id),
            armed=armed,
            radio=radio.to_dict() if radio is not None else None,
            sent_unix=wall_now,
            sent_iso=_iso(wall_now),
            completed=True,
            ok=False,
            result=result,
            error=error,
            local_error=True,
        )
        with self._lock:
            self._record_outcome_locked(outcome)
        return outcome

    def _dispatch(
        self,
        command_id: int,
        *,
        armed: bool = False,
        radio: RadioSettings | None = None,
        timeout: float | None = None,
    ) -> _Pending:
        now = self._now()
        wall_now = self._wall()
        effective_timeout = timeout if timeout is not None else self._command_timeout
        with self._lock:
            seq = self._pick_seq_locked()
            command = Command(seq=seq, command_id=command_id, armed=armed, radio=radio)
            payload = command.encode()
            outcome = CommandOutcome(
                seq=seq,
                command_id=command_id,
                name=command.name,
                armed=armed if command_id == CMD_SET_ARMED else None,
                radio=radio.to_dict() if radio is not None else None,
                sent_unix=wall_now,
                sent_iso=_iso(wall_now),
            )
            if command_id == CMD_PING:
                self._handshake_state = "pending"
                self._handshake_error = None
            pending = _Pending(
                outcome=outcome,
                command=command,
                event=threading.Event(),
                sent_mono=now,
                timeout=effective_timeout,
            )
            self._pending[seq] = pending
            self._record_outcome_locked(outcome)
        try:
            with self._io_lock:
                self._transport.send(payload)
        except Exception as exc:
            with self._lock:
                self._pending.pop(seq, None)
                if not outcome.completed:
                    outcome.completed = True
                    outcome.error = f"send failed: {exc}"
                    if command_id == CMD_PING:
                        self._handshake_state = "failed"
                        self._handshake_error = outcome.error
                    pending.event.set()
        return pending

    def send_command(
        self,
        command_id: int,
        *,
        armed: bool = False,
        radio: RadioSettings | None = None,
        timeout: float | None = None,
    ) -> CommandOutcome:
        if command_id == CMD_SET_RADIO:
            if radio is None:
                return self._local_failure(
                    command_id,
                    armed=None,
                    radio=None,
                    result=RESULT_INVALID,
                    error="radio settings are required for SET_RADIO",
                )
            supported = radio.supported_errors()
            if supported:
                return self._local_failure(
                    command_id,
                    armed=None,
                    radio=radio,
                    result=RESULT_INVALID,
                    error="invalid radio settings: " + "; ".join(supported),
                )
            illegal = radio.uk_errors()
            if illegal:
                return self._local_failure(
                    command_id,
                    armed=None,
                    radio=radio,
                    result=RESULT_REJECTED,
                    error="not UK 433 MHz legal: " + "; ".join(illegal),
                )
        try:
            pending = self._dispatch(
                command_id, armed=armed, radio=radio, timeout=timeout
            )
        except ProtocolError as exc:
            return self._local_failure(
                command_id,
                armed=armed if command_id == CMD_SET_ARMED else None,
                radio=radio,
                result=RESULT_INVALID,
                error=str(exc),
            )
        effective_timeout = timeout if timeout is not None else self._command_timeout
        if not pending.event.wait(effective_timeout + 0.5):
            self._expire_one(pending.outcome.seq, pending)
        return pending.outcome

    def _expire_one(self, seq: int | None, pending: _Pending) -> None:
        if seq is None:
            return
        with self._lock:
            current = self._pending.pop(seq, None)
            if current is None and pending.outcome.completed:
                return
            if not pending.outcome.completed:
                pending.outcome.completed = True
                pending.outcome.timed_out = True
                pending.outcome.error = f"no ACK within {pending.timeout:.1f} s"
                if pending.command.command_id == CMD_PING:
                    self._handshake_state = "failed"
                    self._handshake_error = pending.outcome.error
            pending.event.set()

    def _expire_pending(self, now: float) -> None:
        with self._lock:
            expired = [
                (seq, item)
                for seq, item in self._pending.items()
                if now - item.sent_mono >= item.timeout
            ]
            for seq, item in expired:
                self._pending.pop(seq, None)
                if not item.outcome.completed:
                    item.outcome.completed = True
                    item.outcome.timed_out = True
                    item.outcome.error = f"no ACK within {item.timeout:.1f} s"
                    if item.command.command_id == CMD_PING:
                        self._handshake_state = "failed"
                        self._handshake_error = item.outcome.error
                item.event.set()

    def _maybe_auto_handshake(self, now: float) -> None:
        if not self._auto_handshake:
            return
        with self._lock:
            if any(
                item.command.command_id == CMD_PING for item in self._pending.values()
            ):
                return
            last_rx = self._last_rx_mono
            if last_rx is not None and now - last_rx <= self._handshake_interval:
                return
            if (
                self._last_auto_ping_mono is not None
                and now - self._last_auto_ping_mono < self._handshake_interval
            ):
                return
            self._last_auto_ping_mono = now
        try:
            self._dispatch(CMD_PING)
        except ProtocolError:
            pass

    def ping(self, timeout: float | None = None) -> CommandOutcome:
        return self.send_command(CMD_PING, timeout=timeout)

    def handshake(self, timeout: float | None = None) -> CommandOutcome:
        return self.ping(timeout=timeout)

    def arm(self, timeout: float | None = None) -> CommandOutcome:
        return self.send_command(CMD_SET_ARMED, armed=True, timeout=timeout)

    def disarm(self, timeout: float | None = None) -> CommandOutcome:
        return self.send_command(CMD_SET_ARMED, armed=False, timeout=timeout)

    def deploy_parachute(self, timeout: float | None = None) -> CommandOutcome:
        return self.send_command(CMD_DEPLOY_PARACHUTE, timeout=timeout)

    def deploy_fins(self, timeout: float | None = None) -> CommandOutcome:
        return self.send_command(CMD_DEPLOY_FINS, timeout=timeout)

    def set_radio(
        self, settings: RadioSettings, timeout: float | None = None
    ) -> CommandOutcome:
        return self.send_command(CMD_SET_RADIO, radio=settings, timeout=timeout)

    def radio_settings(self) -> RadioSettings:
        with self._lock:
            return self._cansat_radio

    def debug(self, timeout: float | None = None) -> CommandOutcome:
        """Ask the CanSat to ping every chip/sensor and return its results."""
        return self.send_command(CMD_DEBUG, timeout=timeout)

    # ------------------------------------------------------------------ inbound

    def handle_payload(self, payload: bytes, meta: dict[str, Any] | None = None) -> str | None:
        meta = meta or {}
        now = self._now()
        wall_now = self._wall()
        try:
            kind, obj = classify_payload(payload)
        except ProtocolError:
            with self._lock:
                self._invalid_packets += 1
            return None
        if kind == "telemetry":
            self._handle_telemetry(obj, now, wall_now, meta)
        elif kind == "ack":
            self._handle_ack(obj, now, wall_now, meta)
        elif kind == "event":
            self._handle_event(obj, now, wall_now, meta)
        elif kind == "debug":
            self._handle_debug(obj, now, wall_now, meta)
        return kind

    def _apply_meta_locked(self, meta: dict[str, Any]) -> None:
        rssi = meta.get("rssi_dbm")
        if isinstance(rssi, (int, float)):
            self._last_rssi_dbm = float(rssi)
        snr = meta.get("snr_db")
        if isinstance(snr, (int, float)):
            self._last_snr_db = float(snr)

    def _handle_telemetry(
        self, telemetry: Telemetry, now: float, wall_now: float, meta: dict[str, Any]
    ) -> None:
        with self._lock:
            self._last_rx_mono = now
            self._last_rx_wall = wall_now
            self._apply_meta_locked(meta)
            if self._first_seq is None:
                self._first_seq = telemetry.seq
                self._last_seq = telemetry.seq
            else:
                diff = (telemetry.seq - self._last_seq) & 0xFFFFFFFF
                if diff == 0:
                    self._duplicates += 1
                    return
                if diff >= 0x80000000:
                    self._out_of_order += 1
                    return
                if diff > 1:
                    self._telemetry_lost += diff - 1
                self._last_seq = telemetry.seq
            self._telemetry_received += 1
            self._last_telemetry_mono = now
            self._last_state = telemetry.state
            self._last_flags = telemetry.flags
            self._last_valid_mask = telemetry.valid_mask
            self._last_t_ms = telemetry.t_ms
            row = telemetry.to_dict()
            row["index"] = self._telemetry_samples
            row["rx_time"] = _iso(wall_now)
            row["rx_unix"] = wall_now
            if "rssi_dbm" in meta:
                row["rssi_dbm"] = meta["rssi_dbm"]
            if "snr_db" in meta:
                row["snr_db"] = meta["snr_db"]
            self._telemetry_samples += 1
            self._telemetry.append(row)
            if len(self._telemetry) > self._max_telemetry:
                del self._telemetry[: len(self._telemetry) - self._max_telemetry]

    def _handle_ack(self, ack: Ack, now: float, wall_now: float, meta: dict[str, Any]) -> None:
        with self._lock:
            self._last_rx_mono = now
            self._last_rx_wall = wall_now
            self._apply_meta_locked(meta)
            self._acks_received += 1
            pending = self._pending.pop(ack.seq, None)
            if pending is not None:
                outcome = pending.outcome
                outcome.ack = ack
                outcome.result = ack.result
                outcome.completed = True
                outcome.ok = ack.result == RESULT_OK
                outcome.latency_ms = (now - pending.sent_mono) * 1000.0
                if not outcome.ok and outcome.error is None:
                    outcome.error = f"CanSat returned {ack.result_name}"
                if pending.command.command_id == CMD_PING:
                    self._handshake_state = "ok" if ack.result == RESULT_OK else "failed"
                    self._handshake_latency_ms = outcome.latency_ms
                    self._handshake_acked_mono = now
                    self._handshake_error = (
                        None if outcome.ok else outcome.error
                    )
                pending.event.set()
            else:
                self._unmatched_acks += 1
                if ack.acked_cmd == CMD_PING:
                    self._handshake_acked_mono = now
                    if ack.result == RESULT_OK:
                        self._handshake_state = "ok"
                        self._handshake_error = None
            self._cansat_radio = ack.radio
            if ack.acked_cmd == CMD_SET_RADIO and ack.result == RESULT_OK:
                self._receiver_radio = ack.radio
            self._last_state = ack.state
            self._last_flags = ack.flags

    def _handle_event(
        self, event: TelemetryEvent, now: float, wall_now: float, meta: dict[str, Any]
    ) -> None:
        with self._lock:
            self._last_rx_mono = now
            self._last_rx_wall = wall_now
            self._apply_meta_locked(meta)
            self._events_received += 1
            row = event.to_dict()
            row["index"] = self._events_count
            row["rx_time"] = _iso(wall_now)
            row["rx_unix"] = wall_now
            self._events_count += 1
            self._events.append(row)
            if len(self._events) > self._max_events:
                del self._events[: len(self._events) - self._max_events]

    def _handle_debug(
        self, result: DebugResult, now: float, wall_now: float, meta: dict[str, Any]
    ) -> None:
        with self._lock:
            self._last_rx_mono = now
            self._last_rx_wall = wall_now
            self._apply_meta_locked(meta)
            row = result.to_dict()
            row["index"] = self._debug_runs
            row["rx_time"] = _iso(wall_now)
            row["rx_unix"] = wall_now
            self._debug_runs += 1
            self._debug_result = row

    # ------------------------------------------------------------------ queries

    def telemetry_since(self, since: int = 0, limit: int = 5000) -> dict[str, Any]:
        limit = max(1, min(int(limit), 20_000))
        with self._lock:
            if not self._telemetry:
                return {"next_index": self._telemetry_samples, "samples": []}
            first_index = self._telemetry[0]["index"]
            if since < first_index:
                since = first_index
            start = since - first_index
            samples = self._telemetry[start : start + limit]
            next_index = (
                samples[-1]["index"] + 1
                if samples
                else max(since, self._telemetry_samples)
            )
            return {"next_index": next_index, "samples": [dict(s) for s in samples]}

    def events_since(self, since: int = 0, limit: int = 500) -> dict[str, Any]:
        limit = max(1, min(int(limit), 5000))
        with self._lock:
            if not self._events:
                return {"next_index": self._events_count, "events": []}
            first_index = self._events[0]["index"]
            if since < first_index:
                since = first_index
            start = since - first_index
            events = self._events[start : start + limit]
            next_index = (
                events[-1]["index"] + 1
                if events
                else max(since, self._events_count)
            )
            return {"next_index": next_index, "events": [dict(e) for e in events]}

    def command_history(self, limit: int = 50) -> list[dict[str, Any]]:
        with self._lock:
            return [item.to_dict() for item in self._commands[-limit:]]

    def debug_status(self) -> dict[str, Any]:
        with self._lock:
            return {
                "runs": self._debug_runs,
                "latest": dict(self._debug_result)
                if self._debug_result is not None
                else None,
            }

    def _radio_status_locked(self) -> dict[str, Any]:
        return {
            "cansat": self._cansat_radio.summary(),
            "receiver": self._receiver_radio.summary(),
            "defaults": DEFAULT_RADIO.to_dict(),
            "limits": {
                "uk_min_frequency_hz": UK_MIN_FREQUENCY_HZ,
                "uk_max_frequency_hz": UK_MAX_FREQUENCY_HZ,
                "uk_max_power_dbm": UK_MAX_POWER_DBM,
                "uk_low_power_dbm": UK_LOW_POWER_DBM,
                "uk_max_duty_percent": UK_MAX_DUTY_PERCENT,
                "uk_telemetry_payload_bytes": UK_TELEMETRY_PAYLOAD,
                "telemetry_period_ms": TELEMETRY_PERIOD_MS,
                "max_radio_power_dbm": MAX_RADIO_POWER_DBM,
                "supported_bandwidths_khz": list(SUPPORTED_BANDWIDTHS_KHZ),
                "supported_spreading_factors": list(range(7, 13)),
                "supported_coding_rates": [list(rate) for rate in SUPPORTED_CODING_RATES],
            },
        }

    def radio_status(self) -> dict[str, Any]:
        with self._lock:
            return self._radio_status_locked()

    def status(self) -> dict[str, Any]:
        with self._lock:
            now = self._now()
            last_rx_age = (
                now - self._last_rx_mono if self._last_rx_mono is not None else None
            )
            if last_rx_age is not None and last_rx_age <= self._offline_timeout:
                link_state = "connected"
            elif self._handshake_state == "pending":
                link_state = "handshaking"
            else:
                link_state = "disconnected"
            total = self._telemetry_received + self._telemetry_lost
            loss_percent = 100.0 * self._telemetry_lost / total if total else 0.0
            handshake_age = (
                now - self._handshake_acked_mono
                if self._handshake_acked_mono is not None
                else None
            )
            telemetry_age = (
                now - self._last_telemetry_mono
                if self._last_telemetry_mono is not None
                else None
            )
            transport_error = self._transport_error or getattr(
                self._transport, "last_error", None
            )
            state = self._last_state if self._last_state is not None else STATE_INIT
            flags = self._last_flags if self._last_flags is not None else 0
            valid_mask = self._last_valid_mask if self._last_valid_mask is not None else 0
            return {
                "protocol_version": VERSION,
                "link": {
                    "state": link_state,
                    "transport": self._transport.description,
                    "started": self._started,
                    "last_rx_age_s": round(last_rx_age, 3) if last_rx_age is not None else None,
                    "last_rx_time": _iso(self._last_rx_wall),
                    "last_telemetry_age_s": round(telemetry_age, 3)
                    if telemetry_age is not None
                    else None,
                    "telemetry_received": self._telemetry_received,
                    "telemetry_lost": self._telemetry_lost,
                    "loss_percent": round(loss_percent, 2),
                    "duplicates": self._duplicates,
                    "out_of_order": self._out_of_order,
                    "invalid_packets": self._invalid_packets,
                    "acks_received": self._acks_received,
                    "unmatched_acks": self._unmatched_acks,
                    "events_received": self._events_received,
                    "rssi_dbm": self._last_rssi_dbm,
                    "snr_db": self._last_snr_db,
                    "transport_error": transport_error,
                },
                "handshake": {
                    "state": self._handshake_state,
                    "ok": self._handshake_state == "ok",
                    "latency_ms": round(self._handshake_latency_ms, 2)
                    if self._handshake_latency_ms is not None
                    else None,
                    "last_ack_age_s": round(handshake_age, 3)
                    if handshake_age is not None
                    else None,
                    "last_error": self._handshake_error,
                    "protocol_version": VERSION,
                },
                "state": {
                    "available": self._last_state is not None,
                    "state": state if self._last_state is not None else None,
                    "state_name": state_name(state) if self._last_state is not None else None,
                    "flags": flags,
                    "flags_detail": _flag_dict(flags),
                    "valid_mask": valid_mask,
                    "valid": _valid_dict(valid_mask),
                    "t_ms": self._last_t_ms,
                },
                "radio": self._radio_status_locked(),
                "latest": dict(self._telemetry[-1]) if self._telemetry else None,
                "telemetry_count": self._telemetry_samples,
                "events_count": self._events_count,
                "commands_pending": len(self._pending),
            }

    # ------------------------------------------------------------------ export

    def export_csv_text(self) -> str:
        with self._lock:
            rows = [dict(row) for row in self._telemetry]
        buffer = io.StringIO()
        writer = csv.writer(buffer, lineterminator="\n")
        writer.writerow(CSV_COLUMNS)
        for row in rows:
            values: list[Any] = []
            for column in CSV_COLUMNS:
                source = _CSV_SOURCE_KEYS.get(column, column)
                value = row.get(source, "")
                if isinstance(value, float):
                    value = f"{value:.7f}".rstrip("0").rstrip(".")
                values.append(value)
            writer.writerow(values)
        return buffer.getvalue()

    def export_csv(self, path: str | Path) -> int:
        text = self.export_csv_text()
        Path(path).write_text(text, encoding="utf-8")
        with self._lock:
            return len(self._telemetry)
