"""Tests for the host ground station package (protocol, radio, simulator, UI API)."""

from __future__ import annotations

import csv
import io
import json
import struct
import sys
import threading
import time
import urllib.error
import urllib.request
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
    SimulatedTransport,
    StationServer,
    StreamDecoder,
)
from ground_station import protocol  # noqa: E402
from ground_station.protocol import (  # noqa: E402
    CMD_DEPLOY_FINS,
    CMD_DEPLOY_PARACHUTE,
    CMD_PING,
    CMD_SET_ARMED,
    CMD_SET_RADIO,
    FLAG_ARMED,
    FLAG_FINS_DEPLOYED,
    FLAG_GAS_VALID,
    FLAG_PARACHUTE_DEPLOYED,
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
    ProtocolError,
    Telemetry,
    decode_ack,
    decode_command,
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


def http_get(url: str):
    with urllib.request.urlopen(url, timeout=2.0) as response:
        return response.status, response.headers, response.read()


def http_post(url: str, payload) -> tuple[int, dict]:
    request = urllib.request.Request(
        url,
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(request, timeout=3.0) as response:
            return response.status, json.loads(response.read())
    except urllib.error.HTTPError as exc:
        return exc.code, json.loads(exc.read())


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


def test_http_api_and_dashboard():
    transport = SimulatedTransport(make_sim(telemetry_period_s=0.02))
    station = GroundStation(transport, command_timeout=0.8)
    station.start()
    server = StationServer(station, "127.0.0.1", 0)
    server.start()
    base = server.url
    try:
        wait_until(lambda: station.status()["link"]["telemetry_received"] >= 2)
        station.handle_payload(b'{"t_ms":50,"type":2,"device":8,"status":1,"detail":4}')

        status_code, headers, body = http_get(base)
        assert status_code == 200
        assert b"Celestium CanSat" in body
        assert b"chartAltitude" in body
        assert b"/static/app.js" in body

        status_code, _, body = http_get(base + "static/app.js")
        assert status_code == 200 and b"function init" in body
        status_code, _, body = http_get(base + "static/style.css")
        assert status_code == 200 and b".topbar" in body
        with pytest.raises(urllib.error.HTTPError) as exc:
            http_get(base + "static/../station.py")
        assert exc.value.code == 404

        status_code, _, body = http_get(base + "api/status")
        data = json.loads(body)
        assert status_code == 200
        assert data["link"]["state"] == "connected"
        assert data["handshake"]["state"] == "ok"
        assert data["radio"]["limits"]["uk_max_power_dbm"] == 10
        assert data["protocol_version"] == 1

        status_code, _, body = http_get(base + "api/telemetry?since=0&limit=5000")
        telemetry = json.loads(body)
        assert status_code == 200
        assert len(telemetry["samples"]) >= 2
        assert telemetry["samples"][0]["seq"] == 1
        first_next = telemetry["next_index"]
        status_code, _, body = http_get(base + f"api/telemetry?since={first_next}")
        assert json.loads(body)["samples"] == []

        status_code, _, body = http_get(base + "api/events?since=0")
        events = json.loads(body)
        assert status_code == 200 and len(events["events"]) == 1
        assert events["events"][0]["device_name"] == "RADIO"

        status_code, _, body = http_get(base + "api/radio")
        radio = json.loads(body)
        assert status_code == 200
        assert radio["cansat"]["settings"] == RadioSettings().to_dict()
        assert radio["limits"]["supported_spreading_factors"] == list(range(7, 13))

        status_code, data = http_post(base + "api/command", {"action": "ping"})
        assert status_code == 200 and data["ok"] is True
        status_code, data = http_post(base + "api/command", {"action": "arm"})
        assert status_code == 200 and data["ack"]["flags_detail"]["armed"] is True
        status_code, data = http_post(base + "api/command", {"action": "deploy_fins"})
        assert status_code == 200 and data["ack"]["flags_detail"]["fins_deployed"] is True
        status_code, data = http_post(base + "api/command", {"action": "bogus"})
        assert status_code == 400 and data["ok"] is False

        status_code, data = http_post(
            base + "api/radio", {"frequency_mhz": 433.5, "power_dbm": 10}
        )
        assert status_code == 200 and data["ok"] is True
        assert data["ack"]["radio"]["frequency_hz"] == 433_500_000

        status_code, data = http_post(
            base + "api/radio", {"frequency_hz": 433_000_000}
        )
        assert status_code == 422
        assert data["ok"] is False and data["result_name"] == "REJECTED"
        assert "UK" in data["error"]

        status_code, data = http_post(base + "api/radio", {"power_dbm": 20})
        assert status_code == 422 and data["result_name"] == "INVALID"

        status_code, data = http_post(base + "api/radio", {"bogus": 1})
        assert status_code == 400 and "unknown radio fields" in data["error"]

        status_code, data = http_post(base + "api/radio", {"frequency_mhz": "x"})
        assert status_code == 400

        status_code, data = http_post(base + "api/handshake", {})
        assert status_code == 200 and data["ok"] is True

        status_code, _, body = http_get(base + "api/commands?limit=20")
        commands = json.loads(body)["commands"]
        assert any(item["command"] == "PING" and item["ok"] for item in commands)
        assert any(item["local_error"] for item in commands)

        status_code, headers, body = http_get(base + "api/export.csv")
        assert status_code == 200
        assert "text/csv" in headers["Content-Type"]
        assert "attachment" in headers["Content-Disposition"]
        rows = list(csv.reader(io.StringIO(body.decode("utf-8"))))
        assert rows[0][0] == "t_ms"
        assert len(rows) > 1

        with pytest.raises(urllib.error.HTTPError) as exc:
            http_get(base + "api/nope")
        assert exc.value.code == 404
    finally:
        server.stop()
        station.stop()
