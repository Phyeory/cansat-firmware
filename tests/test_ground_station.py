"""Tests for the host ground station package (protocol, radio, simulator, UI API)."""

from __future__ import annotations

import csv
import curses
import io
import re
import struct
import sys
import time
from dataclasses import FrozenInstanceError, replace
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from ground_station import (  # noqa: E402
    CanSatSimulator,
    GroundStation,
    RadioSettings,
    ReceivedPayload,
    SerialTransport,
    SimulatedTransport,
    StreamDecoder,
    TuiApp,
)
from ground_station.tui import Glyphs, Theme  # noqa: E402
from ground_station import protocol  # noqa: E402
from ground_station.protocol import (  # noqa: E402
    CMD_DEBUG,
    CMD_DEPLOY_FINS,
    CMD_DEPLOY_PARACHUTE,
    CMD_PING,
    CMD_SET_ARMED,
    CMD_SET_RADIO,
    DEBUG_DEVICE_IDS,
    DEBUG_PACKET_LEN,
    FLAG_ARMED,
    FLAG_FINS_DEPLOYED,
    FLAG_GAS_VALID,
    FLAG_PARACHUTE_DEPLOYED,
    MSG_DEBUG,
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
    classify_payload,
    decode_ack,
    decode_command,
    decode_debug,
    decode_packet,
    decode_telemetry,
    encode_packet,
    parse_event,
)

GOLDEN_TELEMETRY = bytes.fromhex(
    "435301012a0000004540e2010002083fe907cd8b01008408568a0100941180380100"
    "48085c129600ceffd5037d00e2ff0000d067b31ed07fecff122f000009c80000009c"
    "ffffff90010000037c012a5b"
)
GOLDEN_PING = bytes.fromhex("43530102640000000101165e")
GOLDEN_SET_ARMED = bytes.fromhex("43530102650000000202017809")
GOLDEN_SET_RADIO = bytes.fromhex("43530102c80000000d0560afd6190afa0007040512014ddb")
GOLDEN_ACK = bytes.fromhex(
    "435301036500000014020001018050de190afa0007040512018813000061e1"
)


def make_sim(**kwargs) -> CanSatSimulator:
    defaults = dict(
        telemetry_period_s=0.02,
        launch_delay_s=0.04,
        ascent_duration_s=0.08,
        apogee_altitude_m=20.0,
        descent_speed_mps=20.0,
        landing_altitude_m=2.0,
    )
    defaults.update(kwargs)
    return CanSatSimulator(**defaults)


def wait_until(predicate, timeout: float = 2.0, interval: float = 0.01) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(interval)
    raise AssertionError("condition was not met before timeout")


class FakeTerminal:
    """In-memory stand-in for the curses terminal used by the TUI."""

    def __init__(self, cols: int = 120, rows: int = 36) -> None:
        self.cols = cols
        self.rows = rows
        self.lines = [[" "] * cols for _ in range(rows)]

    def size(self) -> tuple[int, int]:
        return (self.rows, self.cols)

    def erase(self) -> None:
        self.lines = [[" "] * self.cols for _ in range(self.rows)]

    def addstr(self, y: int, x: int, text: str, attr: int = 0) -> None:
        if y < 0 or y >= self.rows or x >= self.cols:
            return
        for index, char in enumerate(text):
            if x + index >= self.cols:
                break
            if y == self.rows - 1 and x + index == self.cols - 1:
                break
            self.lines[y][x + index] = char

    def text(self) -> str:
        return "\n".join("".join(row) for row in self.lines)

    def refresh(self) -> None:
        pass


def pump_until(app: TuiApp, predicate, timeout: float = 2.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.poll()
        if predicate():
            return
        time.sleep(0.01)
    raise AssertionError("condition was not met before timeout")


class DummyTransport:
    description = "dummy transport"

    def __init__(self) -> None:
        self.sent: list[bytes] = []
        self.opened = False

    def open(self) -> None:
        self.opened = True

    def close(self) -> None:
        self.opened = False

    def send(self, payload: bytes) -> None:
        self.sent.append(bytes(payload))

    def poll(self) -> list[ReceivedPayload]:
        return []


def test_crc_and_golden_vectors():
    assert protocol.crc16(b"123456789") == 0x29B1
    assert protocol.crc16(b"") == 0xFFFF
    assert protocol.TELEMETRY_PACKET_LEN == 80
    assert protocol.ACK_PACKET_LEN == 31

    telemetry = decode_telemetry(GOLDEN_TELEMETRY)
    assert telemetry.seq == 42
    assert telemetry.t_ms == 123456
    assert telemetry.state == STATE_DESCENT
    assert telemetry.state_name == "DESCENT"
    assert telemetry.flags_detail == {
        "armed": False,
        "parachute_deployed": False,
        "fins_deployed": False,
        "gas_valid": True,
    }
    assert telemetry.valid_mask == 0x3F
    assert telemetry.temp_c == pytest.approx(20.25)
    assert telemetry.pressure_hpa == pytest.approx(1013.25)
    assert telemetry.bme_temp_c == pytest.approx(21.8)
    assert telemetry.bme_pressure_hpa == pytest.approx(1009.5)
    assert telemetry.rh_pct == pytest.approx(45.0)
    assert telemetry.gas_resistance_ohm == pytest.approx(80000.0)
    assert telemetry.sht_temp_c == pytest.approx(21.2)
    assert telemetry.sht_rh_pct == pytest.approx(47.0)
    assert telemetry.acc_x == pytest.approx(1.5)
    assert telemetry.acc_y == pytest.approx(-0.5)
    assert telemetry.acc_z == pytest.approx(9.81)
    assert telemetry.gyr_x == pytest.approx(12.5)
    assert telemetry.gyr_y == pytest.approx(-3.0)
    assert telemetry.gyr_z == pytest.approx(0.0)
    assert telemetry.lat_deg == pytest.approx(51.5074)
    assert telemetry.lon_deg == pytest.approx(-0.1278)
    assert telemetry.gps_alt_m == pytest.approx(120.5)
    assert telemetry.sats == 9
    assert telemetry.mag_x_uT == pytest.approx(20.0)
    assert telemetry.mag_y_uT == pytest.approx(-10.0)
    assert telemetry.mag_z_uT == pytest.approx(40.0)
    assert telemetry.gas_heater_step == 3
    assert telemetry.gas_heater_temp_c == 380
    assert telemetry.encode() == GOLDEN_TELEMETRY

    ping = decode_command(GOLDEN_PING)
    assert (ping.seq, ping.command_id, ping.armed) == (100, CMD_PING, False)
    assert ping.encode() == GOLDEN_PING

    armed = decode_command(GOLDEN_SET_ARMED)
    assert armed.command_id == CMD_SET_ARMED and armed.armed is True
    assert armed.encode() == GOLDEN_SET_ARMED

    radio_cmd = decode_command(GOLDEN_SET_RADIO)
    assert radio_cmd.command_id == CMD_SET_RADIO
    assert radio_cmd.radio == RadioSettings(frequency_hz=433500000, power_dbm=10)
    assert radio_cmd.encode() == GOLDEN_SET_RADIO

    ack = decode_ack(GOLDEN_ACK)
    assert ack.seq == 101
    assert ack.acked_cmd == CMD_SET_ARMED
    assert ack.result == RESULT_OK and ack.result_name == "OK"
    assert ack.state == STATE_ASCENT and ack.state_name == "ASCENT"
    assert ack.flags_detail["armed"] is True
    assert ack.radio == RadioSettings()
    assert ack.t_ms == 5000
    assert ack.encode() == GOLDEN_ACK

    assert protocol.classify_payload(GOLDEN_TELEMETRY)[0] == "telemetry"
    assert protocol.classify_payload(GOLDEN_ACK)[0] == "ack"
    assert protocol.classify_payload(GOLDEN_PING)[0] == "command"


def test_telemetry_codec_roundtrip_and_validation():
    source = Telemetry(
        seq=7,
        t_ms=999,
        state=STATE_LANDING,
        flags=FLAG_ARMED | FLAG_PARACHUTE_DEPLOYED | FLAG_FINS_DEPLOYED | FLAG_GAS_VALID,
        valid_mask=0x3F,
        temp_c=-12.34,
        pressure_hpa=987.65,
        bme_temp_c=45.67,
        bme_pressure_hpa=1000.01,
        rh_pct=88.88,
        gas_resistance_ohm=123456,
        sht_temp_c=-0.5,
        sht_rh_pct=12.25,
        acc_x=-2.5,
        acc_y=3.25,
        acc_z=9.8,
        gyr_x=-123.4,
        gyr_y=45.6,
        gyr_z=0.1,
        lat_deg=-33.8688,
        lon_deg=151.2093,
        gps_alt_m=-5.25,
        sats=12,
        mag_x_uT=-111.1,
        mag_y_uT=222.2,
        mag_z_uT=-333.3,
        gas_heater_step=9,
        gas_heater_temp_c=320,
    )
    encoded = source.encode()
    assert len(encoded) == 80
    decoded = decode_telemetry(encoded)
    assert decoded.seq == 7 and decoded.t_ms == 999
    assert decoded.state == STATE_LANDING
    assert decoded.flags == source.flags
    assert decoded.valid_mask == source.valid_mask
    assert decoded.temp_c == pytest.approx(source.temp_c, abs=0.01)
    assert decoded.pressure_hpa == pytest.approx(source.pressure_hpa, abs=0.01)
    assert decoded.bme_temp_c == pytest.approx(source.bme_temp_c, abs=0.01)
    assert decoded.bme_pressure_hpa == pytest.approx(source.bme_pressure_hpa, abs=0.01)
    assert decoded.rh_pct == pytest.approx(source.rh_pct, abs=0.01)
    assert decoded.gas_resistance_ohm == pytest.approx(source.gas_resistance_ohm)
    assert decoded.sht_temp_c == pytest.approx(source.sht_temp_c, abs=0.01)
    assert decoded.sht_rh_pct == pytest.approx(source.sht_rh_pct, abs=0.01)
    assert decoded.acc_x == pytest.approx(source.acc_x, abs=0.01)
    assert decoded.acc_y == pytest.approx(source.acc_y, abs=0.01)
    assert decoded.acc_z == pytest.approx(source.acc_z, abs=0.01)
    assert decoded.gyr_x == pytest.approx(source.gyr_x, abs=0.1)
    assert decoded.gyr_y == pytest.approx(source.gyr_y, abs=0.1)
    assert decoded.gyr_z == pytest.approx(source.gyr_z, abs=0.1)
    assert decoded.lat_deg == pytest.approx(source.lat_deg, abs=1e-7)
    assert decoded.lon_deg == pytest.approx(source.lon_deg, abs=1e-7)
    assert decoded.gps_alt_m == pytest.approx(source.gps_alt_m, abs=0.01)
    assert decoded.sats == 12
    assert decoded.mag_x_uT == pytest.approx(source.mag_x_uT, abs=0.1)
    assert decoded.mag_y_uT == pytest.approx(source.mag_y_uT, abs=0.1)
    assert decoded.mag_z_uT == pytest.approx(source.mag_z_uT, abs=0.1)
    assert decoded.gas_heater_step == 9
    assert decoded.gas_heater_temp_c == 320
    assert decoded.to_dict()["flags_detail"]["armed"] is True
    assert decoded.to_dict()["valid"]["gnss"] is True

    nan_telemetry = Telemetry(temp_c=float("nan"), pressure_hpa=float("nan"))
    nan_decoded = decode_telemetry(nan_telemetry.encode())
    assert nan_decoded.temp_c == 0.0
    assert nan_decoded.pressure_hpa == 0.0

    clamped = decode_telemetry(Telemetry(acc_x=1e9, rh_pct=-5, sats=300).encode())
    assert clamped.acc_x == pytest.approx(327.67)
    assert clamped.rh_pct == 0.0
    assert clamped.sats == 44

    corrupted = bytearray(encoded)
    corrupted[-1] ^= 0xFF
    with pytest.raises(ProtocolError):
        decode_telemetry(bytes(corrupted))
    with pytest.raises(ProtocolError):
        decode_telemetry(encoded[:-1])
    with pytest.raises(ProtocolError):
        decode_telemetry(GOLDEN_ACK)

    assert protocol.state_name(99).startswith("UNKNOWN")
    with pytest.raises(ProtocolError):
        decode_packet(b"XX" + encoded[2:])
    with pytest.raises(ProtocolError):
        decode_packet(encoded[:8])


def test_commands_and_ack_validation():
    assert len(Command(seq=1, command_id=CMD_PING).encode()) == 12
    assert len(Command(seq=1, command_id=CMD_DEPLOY_PARACHUTE).encode()) == 12
    assert len(Command(seq=1, command_id=CMD_DEPLOY_FINS).encode()) == 12
    assert len(Command(seq=1, command_id=CMD_SET_ARMED, armed=True).encode()) == 13
    assert (
        len(
            Command(
                seq=1, command_id=CMD_SET_RADIO, radio=RadioSettings()
            ).encode()
        )
        == 24
    )

    for command in (
        Command(seq=5, command_id=CMD_PING),
        Command(seq=6, command_id=CMD_SET_ARMED, armed=False),
        Command(seq=7, command_id=CMD_DEPLOY_PARACHUTE),
        Command(seq=8, command_id=CMD_DEPLOY_FINS),
        Command(
            seq=9,
            command_id=CMD_SET_RADIO,
            radio=RadioSettings(
                frequency_hz=433_500_000,
                power_dbm=1,
                bandwidth_khz=125,
                spreading_factor=12,
                coding_rate_num=4,
                coding_rate_den=8,
                sync_word=0x34,
                crc_on=0,
            ),
        ),
        Command(seq=10, command_id=99),
    ):
        decoded = decode_command(command.encode())
        assert decoded.seq == command.seq
        assert decoded.command_id == command.command_id
        assert decoded.armed == command.armed
        assert decoded.radio == command.radio

    with pytest.raises(ProtocolError):
        Command(seq=1, command_id=CMD_SET_RADIO).encode()
    with pytest.raises(ProtocolError):
        Command(
            seq=1, command_id=CMD_SET_RADIO, radio=RadioSettings(power_dbm=20)
        ).encode()
    # Known command with the wrong payload length.
    with pytest.raises(ProtocolError):
        decode_command(encode_packet(protocol.MSG_COMMAND, 1, b"\x02"))
    with pytest.raises(ProtocolError):
        decode_command(encode_packet(protocol.MSG_COMMAND, 1, b"\x05\x00"))
    with pytest.raises(ProtocolError):
        decode_command(encode_packet(protocol.MSG_COMMAND, 1, b"\x01\x00"))
    bad_crc = bytearray(Command(seq=1, command_id=CMD_PING).encode())
    bad_crc[-1] ^= 0x01
    with pytest.raises(ProtocolError):
        decode_command(bytes(bad_crc))

    ack = Ack(
        seq=12,
        acked_cmd=CMD_SET_RADIO,
        result=RESULT_REJECTED,
        state=STATE_DESCENT,
        flags=FLAG_GAS_VALID,
        radio=RadioSettings(frequency_hz=433_500_000, power_dbm=5),
        t_ms=12345,
    )
    decoded_ack = decode_ack(ack.encode())
    assert decoded_ack == ack
    payload = ack.to_dict()
    assert payload["command_name"] == "SET_RADIO"
    assert payload["result_name"] == "REJECTED"
    assert payload["radio"]["frequency_hz"] == 433_500_000
    with pytest.raises(ProtocolError):
        decode_ack(ack.encode()[:-1])
    with pytest.raises(ProtocolError):
        decode_ack(GOLDEN_TELEMETRY)


def test_event_parsing():
    line = b'{"t_ms":1234,"type":2,"device":8,"status":-1,"detail":42}'
    event = parse_event(line)
    assert event.t_ms == 1234
    assert event.type_name == "RUNTIME_FAILURE"
    assert event.device_name == "RADIO"
    assert event.status == -1 and event.detail == 42
    assert event.to_dict()["device_name"] == "RADIO"
    assert protocol.classify_payload(line)[0] == "event"
    assert parse_event('{"t_ms": 0, "type": 1, "device": 99}').device_name == "UNKNOWN(99)"
    with pytest.raises(ProtocolError):
        parse_event(b"{not json")
    with pytest.raises(ProtocolError):
        parse_event(b'{"type": 1}')
    with pytest.raises(ProtocolError):
        protocol.classify_payload(b"plain text")


def test_radio_settings_and_uk_rules():
    assert RadioSettings() == RadioSettings(
        frequency_hz=434_000_000,
        power_dbm=10,
        bandwidth_khz=250,
        spreading_factor=7,
        coding_rate_num=4,
        coding_rate_den=5,
        sync_word=0x12,
        crc_on=1,
    )
    assert RadioSettings().supported()
    assert RadioSettings().uk_legal()
    assert RadioSettings().airtime_ms() == pytest.approx(71.808, abs=0.05)
    assert RadioSettings().duty_cycle_percent() == pytest.approx(7.1808, abs=0.05)

    invalid_cases = [
        RadioSettings(spreading_factor=6),
        RadioSettings(spreading_factor=13),
        RadioSettings(bandwidth_khz=200),
        RadioSettings(coding_rate_num=5, coding_rate_den=5),
        RadioSettings(power_dbm=20),
        RadioSettings(power_dbm=-1),
        RadioSettings(sync_word=256),
        RadioSettings(crc_on=2),
        RadioSettings(frequency_hz=0),
    ]
    for settings in invalid_cases:
        assert settings.supported_errors(), settings
        assert not settings.supported()
        assert not settings.uk_legal()
        assert settings.airtime_ms() == -1.0
        assert settings.duty_cycle_percent() == -1.0

    assert RadioSettings(frequency_hz=433_050_000).uk_legal()
    assert RadioSettings(frequency_hz=434_790_000).uk_legal()
    assert not RadioSettings(frequency_hz=433_040_000).uk_legal()
    assert not RadioSettings(frequency_hz=434_800_000).uk_legal()
    assert not RadioSettings(power_dbm=11).uk_legal()
    assert RadioSettings(frequency_hz=433_500_000, power_dbm=10).uk_legal()
    assert not RadioSettings(
        bandwidth_khz=125, spreading_factor=9, power_dbm=10
    ).uk_legal()
    assert RadioSettings(
        bandwidth_khz=125, spreading_factor=9, power_dbm=1
    ).uk_legal()
    assert not RadioSettings(
        bandwidth_khz=125, spreading_factor=12, power_dbm=10
    ).uk_legal()
    assert RadioSettings(
        bandwidth_khz=125, spreading_factor=12, power_dbm=1
    ).uk_legal()

    candidate = RadioSettings().with_updates(frequency_hz=433_500_000, power_dbm=5)
    assert candidate.frequency_hz == 433_500_000
    assert RadioSettings.from_dict(candidate.to_dict()) == candidate
    with pytest.raises(FrozenInstanceError):
        candidate.power_dbm = 1  # type: ignore[misc]
    summary = candidate.summary()
    assert summary["settings"] == candidate.to_dict()
    assert summary["uk_legal"] is True
    assert summary["airtime_ms"] == pytest.approx(71.808, abs=0.05)
    illegal = replace(candidate, frequency_hz=433_000_000)
    assert illegal.summary()["uk_legal"] is False
    assert illegal.summary()["uk_errors"]


def test_stream_decoder():
    decoder = StreamDecoder()
    # Byte-by-byte binary packet.
    out: list[ReceivedPayload] = []
    for byte in GOLDEN_TELEMETRY:
        out.extend(decoder.feed(bytes([byte])))
    assert len(out) == 1
    assert out[0].data == GOLDEN_TELEMETRY
    assert out[0].meta == {}

    # JSON event line and hex line, with link metadata comment.
    out = decoder.feed(
        b'# receiver rssi=-91 snr=7.5\n'
        + GOLDEN_PING.hex().encode()
        + b"\n"
        + b'{"t_ms":10,"type":2,"device":8,"status":1,"detail":2}\n'
    )
    assert len(out) == 2
    assert out[0].data == GOLDEN_PING
    assert out[0].meta == {"rssi_dbm": -91.0, "snr_db": 7.5}
    assert out[1].data.startswith(b'{"t_ms":10')
    assert out[1].meta == {}
    assert decoder.comment_lines == 1

    # RX: prefix hex framing and corrupted packet resynchronisation.
    corrupted = bytearray(GOLDEN_TELEMETRY)
    corrupted[20] ^= 0xFF
    out = decoder.feed(
        b"\x00\xff junk" + bytes(corrupted) + GOLDEN_TELEMETRY + b"\n"
        b"RX: " + GOLDEN_ACK.hex().encode() + b"\n"
    )
    assert [item.data for item in out] == [GOLDEN_TELEMETRY, GOLDEN_ACK]
    assert decoder.dropped_bytes > 0

    # Partial JSON waits for newline.
    assert decoder.feed(b'{"t_ms":5,"type":1') == []
    out = decoder.feed(b',"device":2,"status":0,"detail":0}\n')
    assert len(out) == 1 and out[0].data.startswith(b'{"t_ms":5')

    # Non-packet noise lines are ignored.
    assert decoder.feed(b"boot complete\n1234\n") == []
    # Oversized line without newline is dropped.
    decoder.feed(b"x" * (decoder.max_line + 5))
    assert decoder.dropped_lines == 1


def test_simulator_flight_and_commands():
    sim = CanSatSimulator(
        telemetry_period_s=1.0,
        launch_delay_s=5.0,
        ascent_duration_s=25.0,
        apogee_altitude_m=800.0,
        descent_speed_mps=12.0,
        landing_altitude_m=50.0,
        seed=3,
    )
    sim.start(100.0)
    assert sim.tick(100.0) == []
    samples = []
    for second in range(1, 12):
        packets = sim.tick(100.0 + second)
        assert len(packets) == 1
        samples.append(decode_telemetry(packets[0]))
    assert [sample.seq for sample in samples] == list(range(1, 12))
    assert samples[0].state == STATE_INIT
    assert samples[4].state == STATE_INIT
    assert samples[4].gps_alt_m == pytest.approx(50.0, abs=0.5)
    assert samples[5].state == STATE_ASCENT
    assert samples[5].gps_alt_m > 50.0
    assert samples[10].state == STATE_ASCENT
    assert samples[10].gps_alt_m > samples[5].gps_alt_m
    assert samples[0].flags & FLAG_GAS_VALID
    assert samples[0].valid_mask == 0x3F
    assert samples[0].lat_deg != 0.0 and samples[0].lon_deg != 0.0
    assert samples[10].lat_deg != samples[0].lat_deg

    # Big time jump emits a bounded burst and later states progress.
    packets = sim.tick(100.0 + 34.0)
    assert 1 <= len(packets) <= 10
    mid = decode_telemetry(packets[0])
    assert mid.state in (STATE_ASCENT, STATE_DESCENT)
    packets = sim.tick(100.0 + 35.0)
    deep = decode_telemetry(packets[0])
    assert deep.state == STATE_DESCENT
    assert deep.gps_alt_m < 50.0 + 800.0

    packets = sim.tick(100.0 + 5 + 25 + 70.0)
    assert len(packets) >= 1
    landed = decode_telemetry(packets[-1])
    assert landed.state == STATE_LANDING
    assert landed.gps_alt_m == pytest.approx(50.0, abs=1.0)

    # Commands and ACK semantics mirror cansat_app.c.
    def send(command: Command, now: float = 110.0) -> Ack:
        reply = sim.receive(command.encode(), now)
        assert reply is not None
        return decode_ack(reply)

    ack = send(Command(seq=1, command_id=CMD_PING))
    assert ack.result == RESULT_OK and ack.acked_cmd == CMD_PING
    ack = send(Command(seq=2, command_id=CMD_DEPLOY_PARACHUTE))
    assert ack.result == RESULT_UNARMED
    ack = send(Command(seq=3, command_id=CMD_SET_ARMED, armed=True))
    assert ack.result == RESULT_OK and ack.flags & FLAG_ARMED
    assert sim.armed is True
    ack = send(Command(seq=4, command_id=CMD_DEPLOY_PARACHUTE))
    assert ack.result == RESULT_OK and ack.flags & FLAG_PARACHUTE_DEPLOYED
    ack = send(Command(seq=5, command_id=CMD_DEPLOY_FINS))
    assert ack.result == RESULT_OK and ack.flags & FLAG_FINS_DEPLOYED
    ack = send(Command(seq=6, command_id=CMD_SET_ARMED, armed=False))
    assert ack.result == RESULT_OK
    assert not (ack.flags & (FLAG_ARMED | FLAG_PARACHUTE_DEPLOYED | FLAG_FINS_DEPLOYED))
    assert sim.parachute_deployed is False and sim.fins_deployed is False
    ack = send(Command(seq=7, command_id=CMD_DEPLOY_FINS))
    assert ack.result == RESULT_UNARMED

    valid = RadioSettings(frequency_hz=433_500_000, power_dbm=10)
    ack = send(Command(seq=8, command_id=CMD_SET_RADIO, radio=valid))
    assert ack.result == RESULT_OK and ack.radio == valid
    assert sim.radio == valid
    illegal = RadioSettings(frequency_hz=433_000_000, power_dbm=10)
    ack = send(Command(seq=9, command_id=CMD_SET_RADIO, radio=illegal))
    assert ack.result == RESULT_REJECTED and ack.radio == valid
    assert sim.radio == valid
    unsupported = RadioSettings(power_dbm=20)
    raw_unsupported = encode_packet(
        protocol.MSG_COMMAND,
        10,
        bytes([CMD_SET_RADIO])
        + struct.pack(
            "<IBHBBBBB",
            unsupported.frequency_hz,
            unsupported.power_dbm,
            unsupported.bandwidth_khz,
            unsupported.spreading_factor,
            unsupported.coding_rate_num,
            unsupported.coding_rate_den,
            unsupported.sync_word,
            unsupported.crc_on,
        ),
    )
    reply = sim.receive(raw_unsupported, 110.0)
    assert reply is not None
    ack = decode_ack(reply)
    assert ack.result == RESULT_INVALID and ack.radio == valid
    assert sim.radio == valid
    ack = send(Command(seq=11, command_id=99))
    assert ack.result == RESULT_INVALID and ack.acked_cmd == 99
    assert sim.receive(b"not a packet", 110.0) is None

    # Loss simulation keeps sequence numbers advancing.
    lossy = make_sim(telemetry_period_s=1.0, loss_every=3, seed=1)
    lossy.start(0.0)
    seqs = []
    for second in range(1, 8):
        for packet in lossy.tick(float(second)):
            seqs.append(decode_telemetry(packet).seq)
    assert seqs == [1, 2, 4, 5, 7]

    # SimulatedTransport over a manual clock.
    clock = [0.0]
    transport = SimulatedTransport(make_sim(telemetry_period_s=1.0), now_fn=lambda: clock[0])
    transport.open()
    clock[0] = 1.0
    out = transport.poll()
    assert len(out) == 1 and decode_telemetry(out[0].data).seq == 1
    transport.send(Command(seq=55, command_id=CMD_PING).encode())
    out = transport.poll()
    assert len(out) == 1
    ack = decode_ack(out[0].data)
    assert ack.seq == 55 and ack.result == RESULT_OK


def test_station_link_handshake_and_commands():
    transport = SimulatedTransport(make_sim())
    station = GroundStation(transport, command_timeout=0.5, handshake_interval=0.15)
    station.start()
    try:
        wait_until(lambda: station.status()["link"]["telemetry_received"] >= 2)
        status = station.status()
        assert status["link"]["state"] == "connected"
        assert status["handshake"]["state"] == "ok"
        assert status["handshake"]["protocol_version"] == 1
        assert status["radio"]["cansat"]["settings"] == RadioSettings().to_dict()

        ping = station.ping()
        assert ping.ok and ping.result_name == "OK" and ping.ack is not None
        assert ping.ack.acked_cmd == CMD_PING

        arm = station.arm()
        assert arm.ok and arm.ack is not None
        assert station.status()["state"]["flags_detail"]["armed"] is True

        deploy = station.deploy_parachute()
        assert deploy.ok and deploy.ack.acked_cmd == CMD_DEPLOY_PARACHUTE
        assert station.status()["state"]["flags_detail"]["parachute_deployed"] is True

        fins = station.deploy_fins()
        assert fins.ok
        assert station.status()["state"]["flags_detail"]["fins_deployed"] is True
        # Deployed flags only appear in status after the next telemetry.
        wait_until(
            lambda: station.status()["state"]["flags_detail"]["fins_deployed"]
        )

        disarm = station.disarm()
        assert disarm.ok
        unarmed = station.deploy_fins()
        assert not unarmed.ok and unarmed.result_name == "UNARMED"
        assert unarmed.ack is not None and unarmed.ack.result == RESULT_UNARMED

        before = station.status()["radio"]["cansat"]["settings"]
        illegal = station.set_radio(RadioSettings(frequency_hz=433_000_000))
        assert not illegal.ok and illegal.local_error is True
        assert illegal.result_name == "REJECTED"
        assert illegal.seq is None
        assert station.status()["radio"]["cansat"]["settings"] == before
        unsupported = station.set_radio(RadioSettings(power_dbm=20))
        assert not unsupported.ok and unsupported.local_error
        assert unsupported.result_name == "INVALID"

        legal = station.set_radio(
            RadioSettings(frequency_hz=433_500_000, power_dbm=10)
        )
        assert legal.ok and legal.ack is not None
        assert legal.ack.radio.frequency_hz == 433_500_000
        radio_status = station.status()["radio"]
        assert radio_status["cansat"]["settings"]["frequency_hz"] == 433_500_000
        assert radio_status["receiver"]["settings"]["frequency_hz"] == 433_500_000
        assert radio_status["cansat"]["uk_legal"] is True

        history = station.command_history(10)
        assert history[-1]["command"] == "SET_RADIO"
        assert any(item["local_error"] for item in history)
    finally:
        station.stop()


def test_station_timeout_when_no_ack():
    transport = DummyTransport()
    station = GroundStation(
        transport,
        command_timeout=0.1,
        auto_handshake=False,
        pump_interval=0.01,
    )
    station.start()
    try:
        outcome = station.ping()
        assert outcome.completed and outcome.timed_out and not outcome.ok
        assert outcome.error and "no ACK" in outcome.error
        assert station.status()["handshake"]["state"] == "failed"
        assert len(transport.sent) >= 1
    finally:
        station.stop()


def test_station_loss_accounting_and_events():
    transport = DummyTransport()
    clock = [0.0]
    station = GroundStation(
        transport,
        now=lambda: clock[0],
        wall=lambda: 1_700_000_000.0 + clock[0],
        auto_handshake=False,
    )
    station.start()
    try:
        def telemetry(seq: int, t_ms: int = 1000) -> bytes:
            return Telemetry(seq=seq, t_ms=t_ms, state=STATE_ASCENT).encode()

        for seq in (1, 2, 5):
            assert station.handle_payload(telemetry(seq)) == "telemetry"
        status = station.status()["link"]
        assert status["telemetry_received"] == 3
        assert status["telemetry_lost"] == 2
        assert status["loss_percent"] == pytest.approx(40.0)
        assert station.handle_payload(telemetry(5)) == "telemetry"
        assert station.status()["link"]["duplicates"] == 1
        assert station.status()["link"]["telemetry_received"] == 3
        assert station.handle_payload(telemetry(4)) == "telemetry"
        assert station.status()["link"]["out_of_order"] == 1
        assert station.handle_payload(b"garbage") is None
        assert station.status()["link"]["invalid_packets"] == 1

        event_payload = b'{"t_ms":1500,"type":2,"device":8,"status":-1,"detail":9}'
        assert station.handle_payload(event_payload, {"rssi_dbm": -80.0, "snr_db": 6.5}) == "event"
        status = station.status()
        assert status["link"]["events_received"] == 1
        assert status["link"]["rssi_dbm"] == -80.0
        assert status["link"]["snr_db"] == 6.5

        sample_data = station.telemetry_since(0)
        assert sample_data["next_index"] == 3
        assert [sample["seq"] for sample in sample_data["samples"]] == [1, 2, 5]
        assert station.telemetry_since(1)["samples"][0]["seq"] == 2
        assert station.telemetry_since(3)["samples"] == []

        event_data = station.events_since(0)
        assert event_data["next_index"] == 1
        assert event_data["events"][0]["device_name"] == "RADIO"
        assert event_data["events"][0]["type_name"] == "RUNTIME_FAILURE"

        clock[0] = 10.0
        assert station.status()["link"]["state"] == "disconnected"

        text = station.export_csv_text()
        rows = list(csv.reader(io.StringIO(text)))
        assert rows[0][:5] == ["t_ms", "seq", "temp_c", "pressure_hpa", "bme_temp_c"]
        assert len(rows) == 4
        assert rows[1][1] == "1"
    finally:
        station.stop()


def test_station_csv_export(tmp_path):
    transport = SimulatedTransport(make_sim(telemetry_period_s=0.02))
    station = GroundStation(transport, command_timeout=0.5)
    station.start()
    try:
        wait_until(lambda: station.status()["link"]["telemetry_received"] >= 2)
        target = tmp_path / "flight.csv"
        count = station.export_csv(target)
        assert count >= 2
        text = target.read_text(encoding="utf-8")
        rows = list(csv.reader(io.StringIO(text)))
        assert len(rows) == count + 1
        assert rows[0][0] == "t_ms" and "rx_time" in rows[0]
        assert rows[1][1] == "1"
    finally:
        station.stop()



def test_serial_transport_auto_framing():
    transport = SerialTransport("/dev/ttyFAKE")
    assert "auto framing" in transport.description
    assert transport.hex_framing is None
    sent: list[bytes] = []

    class FakeSerial:
        def write(self, data: bytes) -> None:
            sent.append(bytes(data))

        def flush(self) -> None:
            pass

    transport._serial = FakeSerial()
    transport.send(b"\x01\x02")
    assert sent[-1] == b"\x01\x02"

    decoder = StreamDecoder()
    out = decoder.feed(GOLDEN_PING.hex().encode() + b"\n")
    assert len(out) == 1 and decoder.hex_lines == 1
    transport._decoder = decoder
    transport.send(b"\x01\x02")
    assert sent[-1] == b"0102\n"

    raw = SerialTransport("/dev/ttyFAKE", hex_framing=False)
    raw._serial = FakeSerial()
    raw.send(b"\x03")
    assert sent[-1] == b"\x03"


def test_tui_renders_all_tabs_and_fallbacks():
    transport = SimulatedTransport(make_sim())
    station = GroundStation(transport, command_timeout=0.5, handshake_interval=0.15)
    station.start()
    try:
        wait_until(lambda: station.status()["link"]["telemetry_received"] >= 3)
        wait_until(lambda: station.status()["handshake"]["state"] == "ok")
        station.handle_payload(b'{"t_ms":50,"type":2,"device":8,"status":1,"detail":4}')
        app = TuiApp(station, unicode=True)
        app.poll()
        term = FakeTerminal(130, 40)
        app.render(term)
        text = term.text()
        for expected in (
            "ATRATUS AEROSPACE CANSAT",
            "CONNECTED",
            "1 Flight",
            "5 Logs",
            "Flight state",
            "Remote control",
            "Latest telemetry",
            "Altitude vs time",
            "GNSS altitude",
            "Pressure",
            "Temperature",
            "Gas resistance",
            "SHT45 T/RH",
            "Acceleration",
            "Magnetometer",
            "Satellites",
            "Heater",
            "ARMED",
            "PARACHUTE",
            "FINS",
            "GAS VALID",
            "BMP",
            "BSEC",
        ):
            assert expected in text, expected
        assert re.search(r"Gas resistance \d", text)
        assert "Terminal too small" not in text

        app.handle_key(ord("2"))
        app.render(term)
        text = term.text()
        assert "Temperature vs altitude" in text
        assert "Pressure vs time" in text
        assert "Acceleration" in text

        app.handle_key(ord("3"))
        app.render(term)
        text = term.text()
        assert "GNSS track" in text and "from start" in text and "N" in text

        app.handle_key(ord("4"))
        app.render(term)
        text = term.text()
        assert "Radio settings" in text and "UK LEGAL" in text
        assert "Airtime (80 B)" in text and "71.8 ms" in text
        assert "7.18 %" in text
        assert "CanSat" in text and "Receiver" in text
        assert "Apply to CanSat" in text and "Defaults" in text

        app.handle_key(ord("5"))
        app.render(term)
        text = term.text()
        assert "Telemetry events" in text and "RUNTIME_FAILURE" in text and "RADIO" in text
        assert "Command log" in text

        app.handle_key(ord("?"))
        assert app.modal == ("help",)
        app.render(term)
        text = term.text()
        assert "HELP" in text and "Press any key to close" in text
        app.handle_key(ord("1"))
        assert app.modal is None
        assert app.tab == 4  # the help key closes the overlay only

        app.tab = 0
        app.render(term, Theme(), Glyphs(False))
        ascii_text = term.text()
        assert "+- Flight state" in ascii_text
        assert not [char for char in ascii_text if ord(char) > 127]

        small = FakeTerminal(60, 20)
        app.render(small)
        assert "Terminal too small" in small.text()
    finally:
        station.stop()


def test_tui_controls_confirm_export_and_radio(tmp_path):
    station = GroundStation(
        SimulatedTransport(make_sim()), command_timeout=0.5, handshake_interval=0.15
    )
    station.start()
    csv_path = tmp_path / "tui_flight.csv"
    try:
        wait_until(lambda: station.status()["link"]["state"] == "connected")
        app = TuiApp(station, csv_path=csv_path, unicode=True)
        app.poll()
        term = FakeTerminal(120, 36)
        app.render(term)

        # Arm requires confirmation; declining leaves the CanSat disarmed.
        app.handle_key(ord("a"))
        assert app.modal is not None and app.modal[0] == "confirm"
        app.render(term)
        text = term.text()
        assert "Confirm" in text and "Arm the CanSat" in text and "[Y] Yes" in text
        app.handle_key(ord("n"))
        app.poll()
        assert app.modal is None and not app.busy
        assert station.status()["state"]["flags_detail"]["armed"] is False

        app.handle_key(ord("a"))
        app.handle_key(ord("y"))
        pump_until(app, lambda: not app.busy)
        assert "Arm OK" in app.last_command[0], app.last_command
        assert station.status()["state"]["flags_detail"]["armed"] is True

        app.handle_key(ord("f"))
        assert app.modal is not None and app.modal[0] == "confirm"
        app.handle_key(ord("y"))
        pump_until(app, lambda: not app.busy)
        assert "Deploy fins OK" in app.last_command[0], app.last_command

        app.handle_key(ord("x"))
        pump_until(app, lambda: not app.busy)
        assert "PING OK" in app.last_command[0], app.last_command

        app.handle_key(ord("d"))
        pump_until(app, lambda: not app.busy)
        assert "Disarm OK" in app.last_command[0], app.last_command

        # Deploying while disarmed is refused locally, without a modal.
        app.handle_key(ord("p"))
        assert app.modal is None
        assert "arm first" in app.message[0]

        # Export writes CSV immediately.
        app.handle_key(ord("e"))
        assert csv_path.exists()
        rows = list(csv.reader(io.StringIO(csv_path.read_text(encoding="utf-8"))))
        assert rows[0][0] == "t_ms" and len(rows) >= 2
        assert "Saved" in app.message[0]

        # Radio form: edit frequency, preview legality, apply, reset.
        app.handle_key(ord("4"))
        app.render(term)
        assert app.tab == 3 and app.radio_sel == 0
        app.handle_key(10)  # Enter starts editing the selected numeric field
        assert app.edit_field == "frequency" and app.edit_buffer == "434.000"
        app.handle_key(21)  # Ctrl-U clears the pre-filled value
        for char in "433.500":
            app.handle_key(ord(char))
        app.handle_key(10)
        assert app.edit_field is None
        assert app.radio_values["frequency_hz"] == 433_500_000

        app.handle_key(10)
        app.handle_key(21)
        for char in "433.000":
            app.handle_key(ord(char))
        app.handle_key(10)
        supported, uk = app._radio_errors()
        assert not supported and uk
        app.render(term)
        text = term.text()
        assert "NOT LEGAL" in text and "433.05-434.79" in text
        app.handle_key(ord("s"))
        app.poll()
        assert not app.busy
        assert "Fix radio errors" in app.message[0]
        assert station.radio_settings().frequency_hz == 434_000_000

        app.handle_key(ord("r"))
        assert app.radio_values["frequency_hz"] == 434_000_000

        app.radio_sel = 0
        app.handle_key(10)
        app.handle_key(21)
        for char in "433.500":
            app.handle_key(ord(char))
        app.handle_key(10)
        for _ in range(7):
            app.handle_key(curses.KEY_DOWN)
        assert app.radio_sel == 7
        app.render(term)
        assert "Apply to CanSat" in term.text()
        app.handle_key(10)
        pump_until(app, lambda: not app.busy)
        assert station.radio_settings().frequency_hz == 433_500_000
        assert "SET_RADIO OK" in app.last_command[0], app.last_command

        # Bad manual input keeps the field in edit mode and shows the error.
        app.radio_sel = 0
        app.handle_key(10)
        app.handle_key(21)
        for char in "abc":
            app.handle_key(ord(char))
        app.handle_key(10)
        assert app.edit_field == "frequency"
        app.render(term)
        assert "Invalid value for Frequency" in term.text()
        app.handle_key(27)  # Esc cancels
        assert app.edit_field is None
    finally:
        station.stop()


def test_tui_logs_scroll_and_quit():
    station = GroundStation(DummyTransport(), auto_handshake=False)
    station.start()
    try:
        for index in range(5):
            station.handle_payload(
                f'{{"t_ms":{index},"type":2,"device":8,"status":1,"detail":{index}}}'.encode()
            )
        app = TuiApp(station, unicode=True)
        app.poll()
        app.tab = 4
        term = FakeTerminal(120, 32)
        app.render(term)
        text = term.text()
        assert "Telemetry events" in text and "RUNTIME_FAILURE" in text
        assert "5 events" in text
        app.handle_key(curses.KEY_PPAGE)
        assert app.log_scroll == 1
        app.render(term)
        assert "-1" in term.text()
        app.handle_key(curses.KEY_NPAGE)
        assert app.log_scroll == 0

        small = FakeTerminal(60, 20)
        app.render(small)
        assert "Terminal too small" in small.text()
        assert app.handle_key(ord("1")) is True
        assert app.handle_key(ord("q")) is False
        app.tab = 0
        app.render(term)
        assert app.handle_key(ord("q")) is False
    finally:
        station.stop()


def test_debug_protocol_and_simulator():
    all_mask = 0
    for device in DEBUG_DEVICE_IDS:
        all_mask |= 1 << (device - 1)
    result = DebugResult(seq=21, t_ms=1234, ok_mask=all_mask ^ (1 << 5))
    packet = result.encode()
    assert len(packet) == DEBUG_PACKET_LEN == 17
    assert packet[3] == MSG_DEBUG
    decoded = decode_debug(packet)
    assert decoded.seq == 21 and decoded.t_ms == 1234
    assert decoded.ok_mask == result.ok_mask
    assert decoded.devices["BMP581"] is True
    assert decoded.devices["GNSS"] is False
    assert decoded.all_ok is False
    row = decoded.to_dict()
    assert row["ok_count"] == len(DEBUG_DEVICE_IDS) - 1
    assert row["devices"][0]["name"] == "BME688"
    assert row["devices"][0]["ok"] is True
    assert [device["id"] for device in row["devices"]] == list(DEBUG_DEVICE_IDS)

    kind, obj = classify_payload(packet)
    assert kind == "debug" and isinstance(obj, DebugResult)
    decoder = StreamDecoder()
    out = decoder.feed(packet)
    assert len(out) == 1 and out[0].data == packet
    bad = bytearray(packet)
    bad[-1] ^= 0x01
    assert decoder.feed(bytes(bad)) == []
    with pytest.raises(ProtocolError):
        decode_debug(Telemetry(seq=1).encode())
    with pytest.raises(ProtocolError):
        decode_packet(encode_packet(MSG_DEBUG, 1, b"\x00" * 5))
        decode_debug(encode_packet(MSG_DEBUG, 1, b"\x00" * 5))

    sim = make_sim()
    sim.start(10.0)
    reply = sim.receive(Command(seq=7, command_id=CMD_DEBUG).encode(), 10.0)
    assert reply is not None
    ack = decode_ack(reply)
    assert ack.result == RESULT_OK and ack.acked_cmd == CMD_DEBUG
    pending = sim.take_pending()
    assert len(pending) == 1
    debug = decode_debug(pending[0])
    assert debug.seq == 7
    assert debug.all_ok is True
    assert sim.take_pending() == []


def test_station_debug_command_and_tui_tab():
    station = GroundStation(
        SimulatedTransport(make_sim()), command_timeout=0.5, handshake_interval=0.15
    )
    station.start()
    try:
        wait_until(lambda: station.status()["link"]["state"] == "connected")
        assert station.debug_status()["latest"] is None
        outcome = station.debug()
        assert outcome.ok and outcome.ack is not None
        wait_until(lambda: station.debug_status()["latest"] is not None)
        latest = station.debug_status()["latest"]
        assert latest["all_ok"] is True
        assert latest["seq"] == outcome.seq
        assert len(latest["devices"]) == len(DEBUG_DEVICE_IDS)

        # Inject a failing result to check how the tab shows [FAIL].
        failing_mask = 0
        for device in DEBUG_DEVICE_IDS:
            if device != 6:
                failing_mask |= 1 << (device - 1)
        assert station.handle_payload(
            DebugResult(seq=99, t_ms=500, ok_mask=failing_mask).encode()
        ) == "debug"
        assert station.debug_status()["runs"] == 2
        broken = station.debug_status()["latest"]
        assert broken["all_ok"] is False
        assert {d["name"]: d["ok"] for d in broken["devices"]}["GNSS"] is False

        app = TuiApp(station, unicode=True)
        app.poll()
        term = FakeTerminal(120, 36)
        app.render(term)
        assert "6 Debug" in term.text()

        app.handle_key(ord("6"))
        assert app.tab == 5
        pump_until(app, lambda: not app.busy)
        app.poll()
        assert app.debug_info is not None
        app.render(term)
        text = term.text()
        assert "Debug results" in text
        assert "[OK]" in text and "[FAIL]" in text
        assert "GNSS" in text and "BMP581" in text
        assert "2 runs" in text or "3 runs" in text

        # r reruns the hardware ping through the same command path.
        runs_before = app.debug_info["runs"]
        app.handle_key(ord("r"))
        pump_until(app, lambda: not app.busy)
        pump_until(app, lambda: app.debug_info["runs"] > runs_before)
        assert "DEBUG OK" in app.last_command[0], app.last_command
    finally:
        station.stop()


def test_usb_serial_transport_and_cli():
    transport = SerialTransport("/dev/ttyACM0", link="usb")
    assert transport.link == "usb"
    assert transport.hex_framing is False
    assert "USB serial" in transport.description
    with pytest.raises(ValueError):
        SerialTransport("/dev/ttyFAKE", link="wifi")

    sent: list[bytes] = []

    class FakeSerial:
        def write(self, data: bytes) -> None:
            sent.append(bytes(data))

        def flush(self) -> None:
            pass

    transport._serial = FakeSerial()
    # Even after hex-line input is seen, USB CDC sends raw protocol bytes.
    decoder = StreamDecoder()
    decoder.feed(GOLDEN_PING.hex().encode() + b"\n")
    transport._decoder = decoder
    transport.send(b"\x43\x53\x01")
    assert sent[-1] == b"\x43\x53\x01"

    from ground_station.cli import _make_transport, build_parser

    parser = build_parser()
    args = parser.parse_args(["--usb", "/dev/ttyACM0"])
    built = _make_transport(args)
    assert isinstance(built, SerialTransport)
    assert built.link == "usb" and built.port == "/dev/ttyACM0"
    sim_args = parser.parse_args(["--sim"])
    assert isinstance(_make_transport(sim_args), SimulatedTransport)
    with pytest.raises(ValueError):
        _make_transport(parser.parse_args(["--sim", "--usb"]))
