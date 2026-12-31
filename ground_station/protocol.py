"""Binary link protocol shared with the firmware (cansat_protocol.h/.c).

All multibyte fields are little-endian. Every packet is::

    magic "CS" | version (1) | type (1) | seq (u32) | payload_len (u8)
    payload (payload_len bytes)
    crc16/CCITT-FALSE over header + payload (u16)

Telemetry packets are 80 bytes (69-byte payload), ACK packets 31 bytes
(20-byte payload), commands 12/13/24 bytes depending on the command.
"""

from __future__ import annotations

import json
import math
import struct
from dataclasses import dataclass, field
from typing import Any

from .radio import DEFAULT_RADIO, RadioSettings

MAGIC = b"CS"
VERSION = 1
HEADER_SIZE = 9
CRC_SIZE = 2
MAX_PACKET = 255
TELEMETRY_PAYLOAD = 69
ACK_PAYLOAD = 20
COMMAND_MAX_PAYLOAD = 13
DEBUG_PAYLOAD = 6
TELEMETRY_PACKET_LEN = HEADER_SIZE + TELEMETRY_PAYLOAD + CRC_SIZE
ACK_PACKET_LEN = HEADER_SIZE + ACK_PAYLOAD + CRC_SIZE
DEBUG_PACKET_LEN = HEADER_SIZE + DEBUG_PAYLOAD + CRC_SIZE

MSG_TELEMETRY = 1
MSG_COMMAND = 2
MSG_ACK = 3
MSG_DEBUG = 4

CMD_PING = 1
CMD_SET_ARMED = 2
CMD_DEPLOY_PARACHUTE = 3
CMD_DEPLOY_FINS = 4
CMD_SET_RADIO = 5
CMD_DEBUG = 6

RESULT_OK = 0
RESULT_FAILED = 1
RESULT_INVALID = 2
RESULT_UNARMED = 3
RESULT_REJECTED = 4

FLAG_ARMED = 1 << 0
FLAG_PARACHUTE_DEPLOYED = 1 << 1
FLAG_FINS_DEPLOYED = 1 << 2
FLAG_GAS_VALID = 1 << 3

FRAME_BMP581_VALID = 1 << 0
FRAME_BME688_VALID = 1 << 1
FRAME_LSM6DSV_VALID = 1 << 2
FRAME_MLX90395_VALID = 1 << 3
FRAME_SHT45_VALID = 1 << 4
FRAME_GNSS_VALID = 1 << 5
FRAME_BSEC_VALID = 1 << 6

STATE_INIT = 0
STATE_ASCENT = 1
STATE_DESCENT = 2
STATE_LANDING = 3

STATE_NAMES = ("INIT", "ASCENT", "DESCENT", "LANDING")
MESSAGE_TYPE_NAMES = {
    MSG_TELEMETRY: "TELEMETRY",
    MSG_COMMAND: "COMMAND",
    MSG_ACK: "ACK",
    MSG_DEBUG: "DEBUG",
}
COMMAND_NAMES = {
    CMD_PING: "PING",
    CMD_SET_ARMED: "SET_ARMED",
    CMD_DEPLOY_PARACHUTE: "DEPLOY_PARACHUTE",
    CMD_DEPLOY_FINS: "DEPLOY_FINS",
    CMD_SET_RADIO: "SET_RADIO",
    CMD_DEBUG: "DEBUG",
}
RESULT_NAMES = {
    RESULT_OK: "OK",
    RESULT_FAILED: "FAILED",
    RESULT_INVALID: "INVALID",
    RESULT_UNARMED: "UNARMED",
    RESULT_REJECTED: "REJECTED",
}
FLAG_NAMES = {
    FLAG_ARMED: "armed",
    FLAG_PARACHUTE_DEPLOYED: "parachute_deployed",
    FLAG_FINS_DEPLOYED: "fins_deployed",
    FLAG_GAS_VALID: "gas_valid",
}
VALID_NAMES = {
    FRAME_BMP581_VALID: "bmp581",
    FRAME_BME688_VALID: "bme688",
    FRAME_LSM6DSV_VALID: "lsm6dsv",
    FRAME_MLX90395_VALID: "mlx90395",
    FRAME_SHT45_VALID: "sht45",
    FRAME_GNSS_VALID: "gnss",
    FRAME_BSEC_VALID: "bsec",
}

EVENT_TYPE_NAMES = {1: "INIT_FAILURE", 2: "RUNTIME_FAILURE"}
EVENT_DEVICE_NAMES = {
    1: "BME688",
    2: "BMP581",
    3: "LSM6DSV",
    4: "MLX90395",
    5: "SHT45",
    6: "GNSS",
    7: "SDCARD",
    8: "RADIO",
    9: "SERVO1",
    10: "SERVO2",
    11: "ACTUATOR",
    12: "STATE_MACHINE",
    13: "GROUND_CAL",
    14: "CSV_LOG",
    15: "TELEMETRY",
}
# Hardware devices pinged by the DEBUG command; bit (id - 1) is OK.
DEBUG_DEVICE_IDS = tuple(range(1, 11))


class ProtocolError(ValueError):
    """Raised when a payload is not a valid link packet."""


def crc16(data: bytes | bytearray | memoryview) -> int:
    """CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF)."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def _round_half_away(value: float) -> int:
    if not math.isfinite(value):
        return 0
    return math.floor(value + 0.5) if value >= 0.0 else math.ceil(value - 0.5)


def _scale_signed(value: float, scale: float, bits: int) -> int:
    if value is None or value != value:
        return 0
    scaled = float(value) * scale
    if not math.isfinite(scaled):
        return 0
    lo = -(1 << (bits - 1))
    hi = (1 << (bits - 1)) - 1
    rounded = _round_half_away(scaled)
    return max(lo, min(hi, rounded))


def _scale_unsigned(value: float, scale: float, bits: int) -> int:
    if value is None or value != value:
        return 0
    scaled = float(value) * scale
    if not math.isfinite(scaled):
        return 0
    rounded = _round_half_away(scaled)
    return max(0, min((1 << bits) - 1, rounded))


def _flag_dict(value: int, names: dict[int, str]) -> dict[str, bool]:
    return {name: bool(value & bit) for bit, name in names.items()}


def state_name(state: int) -> str:
    return STATE_NAMES[state] if 0 <= state < len(STATE_NAMES) else f"UNKNOWN({state})"


def command_name(command_id: int) -> str:
    return COMMAND_NAMES.get(command_id, f"UNKNOWN({command_id})")


def result_name(result: int) -> str:
    return RESULT_NAMES.get(result, f"UNKNOWN({result})")


def encode_packet(msg_type: int, seq: int, payload: bytes) -> bytes:
    if not 1 <= len(payload) <= MAX_PACKET:
        raise ProtocolError("payload length out of range")
    total = HEADER_SIZE + len(payload) + CRC_SIZE
    if total > MAX_PACKET:
        raise ProtocolError("packet too large")
    header = struct.pack(
        "<2sBBIB", MAGIC, VERSION, msg_type & 0xFF, seq & 0xFFFFFFFF, len(payload)
    )
    body = header + bytes(payload)
    return body + struct.pack("<H", crc16(body))


@dataclass(frozen=True)
class Packet:
    msg_type: int
    seq: int
    payload: bytes

    def encode(self) -> bytes:
        return encode_packet(self.msg_type, self.seq, self.payload)


def decode_packet(data: bytes) -> Packet:
    data = bytes(data)
    if not HEADER_SIZE + CRC_SIZE <= len(data) <= MAX_PACKET:
        raise ProtocolError("packet size out of range")
    magic, version, msg_type, seq, payload_len = struct.unpack_from("<2sBBIB", data, 0)
    if magic != MAGIC:
        raise ProtocolError("bad magic")
    if version != VERSION:
        raise ProtocolError(f"unsupported protocol version {version}")
    if payload_len > MAX_PACKET - HEADER_SIZE - CRC_SIZE:
        raise ProtocolError("invalid payload length")
    total = HEADER_SIZE + payload_len + CRC_SIZE
    if total != len(data):
        raise ProtocolError("length mismatch")
    (expected_crc,) = struct.unpack_from("<H", data, total - CRC_SIZE)
    if crc16(memoryview(data)[: total - CRC_SIZE]) != expected_crc:
        raise ProtocolError("CRC mismatch")
    return Packet(msg_type, seq, data[HEADER_SIZE : HEADER_SIZE + payload_len])


@dataclass
class Telemetry:
    seq: int = 0
    t_ms: int = 0
    state: int = STATE_INIT
    flags: int = 0
    valid_mask: int = 0
    temp_c: float = 0.0
    pressure_hpa: float = 0.0
    bme_temp_c: float = 0.0
    bme_pressure_hpa: float = 0.0
    rh_pct: float = 0.0
    gas_resistance_ohm: float = 0.0
    sht_temp_c: float = 0.0
    sht_rh_pct: float = 0.0
    acc_x: float = 0.0
    acc_y: float = 0.0
    acc_z: float = 0.0
    gyr_x: float = 0.0
    gyr_y: float = 0.0
    gyr_z: float = 0.0
    lat_deg: float = 0.0
    lon_deg: float = 0.0
    gps_alt_m: float = 0.0
    sats: int = 0
    mag_x_uT: float = 0.0
    mag_y_uT: float = 0.0
    mag_z_uT: float = 0.0
    gas_heater_step: int = 0
    gas_heater_temp_c: int = 0

    @property
    def state_name(self) -> str:
        return state_name(self.state)

    @property
    def flags_detail(self) -> dict[str, bool]:
        return _flag_dict(self.flags, FLAG_NAMES)

    @property
    def valid(self) -> dict[str, bool]:
        return _flag_dict(self.valid_mask, VALID_NAMES)

    def encode(self) -> bytes:
        payload = bytearray(TELEMETRY_PAYLOAD)
        struct.pack_into("<I", payload, 0, self.t_ms & 0xFFFFFFFF)
        payload[4] = self.state & 0xFF
        payload[5] = self.flags & 0xFF
        payload[6] = self.valid_mask & 0xFF
        struct.pack_into("<h", payload, 7, _scale_signed(self.temp_c, 100.0, 16))
        struct.pack_into("<I", payload, 9, _scale_unsigned(self.pressure_hpa, 100.0, 32))
        struct.pack_into("<h", payload, 13, _scale_signed(self.bme_temp_c, 100.0, 16))
        struct.pack_into(
            "<I", payload, 15, _scale_unsigned(self.bme_pressure_hpa, 100.0, 32)
        )
        struct.pack_into("<H", payload, 19, _scale_unsigned(self.rh_pct, 100.0, 16))
        struct.pack_into(
            "<I", payload, 21, _scale_unsigned(self.gas_resistance_ohm, 1.0, 32)
        )
        struct.pack_into("<h", payload, 25, _scale_signed(self.sht_temp_c, 100.0, 16))
        struct.pack_into("<H", payload, 27, _scale_unsigned(self.sht_rh_pct, 100.0, 16))
        struct.pack_into("<h", payload, 29, _scale_signed(self.acc_x, 100.0, 16))
        struct.pack_into("<h", payload, 31, _scale_signed(self.acc_y, 100.0, 16))
        struct.pack_into("<h", payload, 33, _scale_signed(self.acc_z, 100.0, 16))
        struct.pack_into("<h", payload, 35, _scale_signed(self.gyr_x, 10.0, 16))
        struct.pack_into("<h", payload, 37, _scale_signed(self.gyr_y, 10.0, 16))
        struct.pack_into("<h", payload, 39, _scale_signed(self.gyr_z, 10.0, 16))
        struct.pack_into("<i", payload, 41, _scale_signed(self.lat_deg, 1e7, 32))
        struct.pack_into("<i", payload, 45, _scale_signed(self.lon_deg, 1e7, 32))
        struct.pack_into("<i", payload, 49, _scale_signed(self.gps_alt_m, 100.0, 32))
        payload[53] = self.sats & 0xFF
        struct.pack_into("<i", payload, 54, _scale_signed(self.mag_x_uT, 10.0, 32))
        struct.pack_into("<i", payload, 58, _scale_signed(self.mag_y_uT, 10.0, 32))
        struct.pack_into("<i", payload, 62, _scale_signed(self.mag_z_uT, 10.0, 32))
        payload[66] = self.gas_heater_step & 0xFF
        struct.pack_into(
            "<H", payload, 67, _scale_unsigned(self.gas_heater_temp_c, 1.0, 16)
        )
        return encode_packet(MSG_TELEMETRY, self.seq, bytes(payload))

    def to_dict(self) -> dict[str, Any]:
        return {
            "seq": self.seq,
            "t_ms": self.t_ms,
            "state": self.state,
            "state_name": self.state_name,
            "flags": self.flags,
            "flags_detail": self.flags_detail,
            "valid_mask": self.valid_mask,
            "valid": self.valid,
            "temp_c": self.temp_c,
            "pressure_hpa": self.pressure_hpa,
            "bme_temp_c": self.bme_temp_c,
            "bme_pressure_hpa": self.bme_pressure_hpa,
            "rh_pct": self.rh_pct,
            "gas_resistance_ohm": self.gas_resistance_ohm,
            "sht_temp_c": self.sht_temp_c,
            "sht_rh_pct": self.sht_rh_pct,
            "acc_x": self.acc_x,
            "acc_y": self.acc_y,
            "acc_z": self.acc_z,
            "gyr_x": self.gyr_x,
            "gyr_y": self.gyr_y,
            "gyr_z": self.gyr_z,
            "lat_deg": self.lat_deg,
            "lon_deg": self.lon_deg,
            "gps_alt_m": self.gps_alt_m,
            "sats": self.sats,
            "mag_x_uT": self.mag_x_uT,
            "mag_y_uT": self.mag_y_uT,
            "mag_z_uT": self.mag_z_uT,
            "gas_heater_step": self.gas_heater_step,
            "gas_heater_temp_c": self.gas_heater_temp_c,
        }


def decode_telemetry(data: bytes) -> Telemetry:
    packet = decode_packet(data)
    if packet.msg_type != MSG_TELEMETRY:
        raise ProtocolError("not a telemetry packet")
    if len(packet.payload) != TELEMETRY_PAYLOAD:
        raise ProtocolError("bad telemetry payload length")
    p = packet.payload

    def i16(offset: int) -> int:
        return struct.unpack_from("<h", p, offset)[0]

    def u16(offset: int) -> int:
        return struct.unpack_from("<H", p, offset)[0]

    def u32(offset: int) -> int:
        return struct.unpack_from("<I", p, offset)[0]

    def i32(offset: int) -> int:
        return struct.unpack_from("<i", p, offset)[0]

    return Telemetry(
        seq=packet.seq,
        t_ms=u32(0),
        state=p[4],
        flags=p[5],
        valid_mask=p[6],
        temp_c=i16(7) / 100.0,
        pressure_hpa=u32(9) / 100.0,
        bme_temp_c=i16(13) / 100.0,
        bme_pressure_hpa=u32(15) / 100.0,
        rh_pct=u16(19) / 100.0,
        gas_resistance_ohm=float(u32(21)),
        sht_temp_c=i16(25) / 100.0,
        sht_rh_pct=u16(27) / 100.0,
        acc_x=i16(29) / 100.0,
        acc_y=i16(31) / 100.0,
        acc_z=i16(33) / 100.0,
        gyr_x=i16(35) / 10.0,
        gyr_y=i16(37) / 10.0,
        gyr_z=i16(39) / 10.0,
        lat_deg=i32(41) / 1e7,
        lon_deg=i32(45) / 1e7,
        gps_alt_m=i32(49) / 100.0,
        sats=p[53],
        mag_x_uT=i32(54) / 10.0,
        mag_y_uT=i32(58) / 10.0,
        mag_z_uT=i32(62) / 10.0,
        gas_heater_step=p[66],
        gas_heater_temp_c=u16(67),
    )


@dataclass
class Command:
    seq: int = 0
    command_id: int = CMD_PING
    armed: bool = False
    radio: RadioSettings | None = None

    def encode(self) -> bytes:
        if self.command_id in (CMD_PING, CMD_DEPLOY_PARACHUTE, CMD_DEPLOY_FINS):
            payload = bytes([self.command_id & 0xFF])
        elif self.command_id == CMD_SET_ARMED:
            payload = bytes([self.command_id & 0xFF, 1 if self.armed else 0])
        elif self.command_id == CMD_SET_RADIO:
            if self.radio is None:
                raise ProtocolError("SET_RADIO command requires radio settings")
            r = self.radio
            if r.supported_errors():
                raise ProtocolError("unsupported radio settings")
            payload = struct.pack(
                "<BIBHBBBBB",
                self.command_id & 0xFF,
                r.frequency_hz & 0xFFFFFFFF,
                r.power_dbm & 0xFF,
                r.bandwidth_khz & 0xFFFF,
                r.spreading_factor & 0xFF,
                r.coding_rate_num & 0xFF,
                r.coding_rate_den & 0xFF,
                r.sync_word & 0xFF,
                r.crc_on & 0xFF,
            )
        else:
            payload = bytes([self.command_id & 0xFF])
        return encode_packet(MSG_COMMAND, self.seq, payload)

    @property
    def name(self) -> str:
        return command_name(self.command_id)


def decode_command(data: bytes) -> Command:
    packet = decode_packet(data)
    if packet.msg_type != MSG_COMMAND:
        raise ProtocolError("not a command packet")
    p = packet.payload
    if len(p) < 1:
        raise ProtocolError("empty command payload")
    command_id = p[0]
    command = Command(seq=packet.seq, command_id=command_id)
    if command_id in (CMD_PING, CMD_DEPLOY_PARACHUTE, CMD_DEPLOY_FINS):
        if len(p) != 1:
            raise ProtocolError("bad command payload length")
    elif command_id == CMD_SET_ARMED:
        if len(p) != 2:
            raise ProtocolError("bad SET_ARMED payload length")
        command.armed = p[1] != 0
    elif command_id == CMD_SET_RADIO:
        if len(p) != 13:
            raise ProtocolError("bad SET_RADIO payload length")
        frequency, power, bandwidth, sf, crn, crd, sync, crc_on = struct.unpack_from(
            "<IBHBBBBB", p, 1
        )
        try:
            command.radio = RadioSettings(
                frequency_hz=frequency,
                power_dbm=power,
                bandwidth_khz=bandwidth,
                spreading_factor=sf,
                coding_rate_num=crn,
                coding_rate_den=crd,
                sync_word=sync,
                crc_on=crc_on,
            )
        except ValueError as exc:
            raise ProtocolError(f"invalid radio settings: {exc}") from exc
    return command


@dataclass
class Ack:
    seq: int = 0
    acked_cmd: int = CMD_PING
    result: int = RESULT_OK
    state: int = STATE_INIT
    flags: int = 0
    radio: RadioSettings = field(default_factory=lambda: DEFAULT_RADIO)
    t_ms: int = 0

    @property
    def result_name(self) -> str:
        return result_name(self.result)

    @property
    def command_name(self) -> str:
        return command_name(self.acked_cmd)

    @property
    def state_name(self) -> str:
        return state_name(self.state)

    @property
    def flags_detail(self) -> dict[str, bool]:
        return _flag_dict(self.flags, FLAG_NAMES)

    def encode(self) -> bytes:
        r = self.radio
        payload = struct.pack(
            "<BBBBIBHBBBBBI",
            self.acked_cmd & 0xFF,
            self.result & 0xFF,
            self.state & 0xFF,
            self.flags & 0xFF,
            r.frequency_hz & 0xFFFFFFFF,
            r.power_dbm & 0xFF,
            r.bandwidth_khz & 0xFFFF,
            r.spreading_factor & 0xFF,
            r.coding_rate_num & 0xFF,
            r.coding_rate_den & 0xFF,
            r.sync_word & 0xFF,
            r.crc_on & 0xFF,
            self.t_ms & 0xFFFFFFFF,
        )
        return encode_packet(MSG_ACK, self.seq, payload)

    def to_dict(self) -> dict[str, Any]:
        return {
            "seq": self.seq,
            "acked_cmd": self.acked_cmd,
            "command_name": self.command_name,
            "result": self.result,
            "result_name": self.result_name,
            "state": self.state,
            "state_name": self.state_name,
            "flags": self.flags,
            "flags_detail": self.flags_detail,
            "radio": self.radio.to_dict(),
            "t_ms": self.t_ms,
        }


def decode_ack(data: bytes) -> Ack:
    packet = decode_packet(data)
    if packet.msg_type != MSG_ACK:
        raise ProtocolError("not an ACK packet")
    if len(packet.payload) != ACK_PAYLOAD:
        raise ProtocolError("bad ACK payload length")
    p = packet.payload
    (
        acked_cmd,
        result,
        state,
        flags,
        frequency,
        power,
        bandwidth,
        sf,
        crn,
        crd,
        sync,
        crc_on,
        t_ms,
    ) = struct.unpack_from("<BBBBIBHBBBBBI", p, 0)
    return Ack(
        seq=packet.seq,
        acked_cmd=acked_cmd,
        result=result,
        state=state,
        flags=flags,
        radio=RadioSettings(
            frequency_hz=frequency,
            power_dbm=power,
            bandwidth_khz=bandwidth,
            spreading_factor=sf,
            coding_rate_num=crn,
            coding_rate_den=crd,
            sync_word=sync,
            crc_on=crc_on,
        ),
        t_ms=t_ms,
    )


@dataclass
class DebugResult:
    """Per-device result of one DEBUG hardware ping."""

    seq: int = 0
    t_ms: int = 0
    ok_mask: int = 0

    @property
    def devices(self) -> dict[str, bool]:
        return {
            EVENT_DEVICE_NAMES[device]: bool(self.ok_mask & (1 << (device - 1)))
            for device in DEBUG_DEVICE_IDS
        }

    @property
    def all_ok(self) -> bool:
        return all(self.devices.values())

    def encode(self) -> bytes:
        payload = struct.pack(
            "<IH", self.t_ms & 0xFFFFFFFF, self.ok_mask & 0xFFFF
        )
        return encode_packet(MSG_DEBUG, self.seq, payload)

    def to_dict(self) -> dict[str, Any]:
        devices = self.devices
        return {
            "seq": self.seq,
            "t_ms": self.t_ms,
            "ok_mask": self.ok_mask,
            "all_ok": self.all_ok,
            "ok_count": sum(1 for ok in devices.values() if ok),
            "total": len(devices),
            "devices": [
                {
                    "id": device,
                    "name": EVENT_DEVICE_NAMES[device],
                    "ok": devices[EVENT_DEVICE_NAMES[device]],
                }
                for device in DEBUG_DEVICE_IDS
            ],
        }


def decode_debug(data: bytes) -> DebugResult:
    packet = decode_packet(data)
    if packet.msg_type != MSG_DEBUG:
        raise ProtocolError("not a DEBUG packet")
    if len(packet.payload) != DEBUG_PAYLOAD:
        raise ProtocolError("bad DEBUG payload length")
    t_ms, ok_mask = struct.unpack_from("<IH", packet.payload, 0)
    return DebugResult(seq=packet.seq, t_ms=t_ms, ok_mask=ok_mask)


@dataclass
class TelemetryEvent:
    t_ms: int
    type: int
    device: int
    status: int
    detail: int

    @property
    def type_name(self) -> str:
        return EVENT_TYPE_NAMES.get(self.type, f"UNKNOWN({self.type})")

    @property
    def device_name(self) -> str:
        return EVENT_DEVICE_NAMES.get(self.device, f"UNKNOWN({self.device})")

    def to_dict(self) -> dict[str, Any]:
        return {
            "t_ms": self.t_ms,
            "type": self.type,
            "type_name": self.type_name,
            "device": self.device,
            "device_name": self.device_name,
            "status": self.status,
            "detail": self.detail,
        }


def parse_event(payload: bytes | str) -> TelemetryEvent:
    if isinstance(payload, (bytes, bytearray, memoryview)):
        text = bytes(payload).decode("utf-8", errors="strict").strip()
    else:
        text = payload.strip()
    try:
        obj = json.loads(text)
    except ValueError as exc:
        raise ProtocolError("invalid event JSON") from exc
    if not isinstance(obj, dict) or "t_ms" not in obj or "type" not in obj:
        raise ProtocolError("not a telemetry event object")
    try:
        return TelemetryEvent(
            t_ms=int(obj.get("t_ms", 0)),
            type=int(obj.get("type", 0)),
            device=int(obj.get("device", 0)),
            status=int(obj.get("status", 0)),
            detail=int(obj.get("detail", 0)),
        )
    except (TypeError, ValueError) as exc:
        raise ProtocolError("invalid telemetry event fields") from exc


def classify_payload(
    payload: bytes,
) -> tuple[str, Telemetry | Ack | Command | TelemetryEvent | DebugResult]:
    """Decode one link payload and report its kind."""
    raw = bytes(payload)
    if raw.startswith(MAGIC):
        packet = decode_packet(raw)
        if packet.msg_type == MSG_TELEMETRY:
            return "telemetry", decode_telemetry(raw)
        if packet.msg_type == MSG_ACK:
            return "ack", decode_ack(raw)
        if packet.msg_type == MSG_COMMAND:
            return "command", decode_command(raw)
        if packet.msg_type == MSG_DEBUG:
            return "debug", decode_debug(raw)
        raise ProtocolError(f"unknown message type {packet.msg_type}")
    text = raw.strip()
    if text.startswith(b"{"):
        return "event", parse_event(text)
    raise ProtocolError("unrecognised payload")
