"""Transport layer: stream decoding and serial receiver support."""

from __future__ import annotations

import re
import time
from dataclasses import dataclass, field
from typing import Any, Protocol

from .protocol import (
    CRC_SIZE,
    HEADER_SIZE,
    MAGIC,
    MSG_ACK,
    MSG_COMMAND,
    MSG_DEBUG,
    MSG_TELEMETRY,
    VERSION,
    ProtocolError,
    decode_packet,
)

MAX_PAYLOAD = 255
MAX_PAYLOAD_LEN = MAX_PAYLOAD - HEADER_SIZE - CRC_SIZE


@dataclass
class ReceivedPayload:
    """One payload delivered by the receiver, with optional link metadata."""

    data: bytes
    meta: dict[str, Any] = field(default_factory=dict)


class Transport(Protocol):
    @property
    def description(self) -> str: ...

    def open(self) -> None: ...

    def close(self) -> None: ...

    def send(self, payload: bytes) -> None: ...

    def poll(self) -> list[ReceivedPayload]: ...


_COMMENT_META_RE = re.compile(
    r"\b(rssi|snr)\s*[:=]\s*(-?\d+(?:\.\d+)?)", re.IGNORECASE
)
_HEX_PREFIX_RE = re.compile(r"^(?:rx|pkt|packet|data)\s*[:=]?\s*", re.IGNORECASE)


def _decode_hex_line(line: bytes) -> bytes | None:
    text = line.decode("ascii", errors="ignore").strip()
    if not text:
        return None
    text = _HEX_PREFIX_RE.sub("", text, count=1)
    text = re.sub(r"[\s:\-]", "", text)
    if len(text) < 4 or len(text) % 2:
        return None
    if not re.fullmatch(r"[0-9a-fA-F]+", text):
        return None
    decoded = bytes.fromhex(text)
    if not decoded.startswith(MAGIC):
        return None
    return decoded


class StreamDecoder:
    """Extract binary protocol packets and JSON events from a byte stream.

    Accepts:
      * raw binary packets (magic ``CS``, CRC validated),
      * newline-terminated JSON telemetry event objects,
      * newline-terminated hex-encoded protocol packets (``RX: 4353...`` ok),
      * ``#`` comment lines, optionally carrying ``rssi=...`` / ``snr=...``.
    """

    def __init__(self, max_line: int = 1024) -> None:
        self.max_line = max_line
        self._buffer = bytearray()
        self._meta: dict[str, Any] = {}
        self.comment_lines = 0
        self.dropped_bytes = 0
        self.dropped_lines = 0
        self.hex_lines = 0

    def _handle_comment(self, line: bytes) -> None:
        self.comment_lines += 1
        text = line.decode("utf-8", errors="replace")
        for key, value in _COMMENT_META_RE.findall(text):
            key = key.lower()
            try:
                number: float = float(value)
            except ValueError:
                continue
            if key == "rssi":
                self._meta["rssi_dbm"] = number
            elif key == "snr":
                self._meta["snr_db"] = number

    def _take_meta(self) -> dict[str, Any]:
        meta = self._meta
        self._meta = {}
        return meta

    def _resync(self, buf: bytearray) -> None:
        """Skip to the next MAGIC after an invalid packet candidate."""
        nxt = buf.find(MAGIC, 1)
        if nxt < 0:
            keep = 1 if buf[-1:] == MAGIC[:1] else 0
            drop = len(buf) - keep
        else:
            drop = nxt
        self.dropped_bytes += drop
        del buf[:drop]

    def feed(self, data: bytes) -> list[ReceivedPayload]:
        self._buffer.extend(data)
        out: list[ReceivedPayload] = []
        buf = self._buffer

        while buf:
            while buf and buf[0] in b"\r\n\t ":
                del buf[0]
            if not buf:
                break

            if buf.startswith(MAGIC):
                if len(buf) < HEADER_SIZE:
                    break
                version = buf[2]
                msg_type = buf[3]
                payload_len = buf[8]
                if (
                    version != VERSION
                    or msg_type not in (MSG_TELEMETRY, MSG_COMMAND, MSG_ACK, MSG_DEBUG)
                    or payload_len > MAX_PAYLOAD_LEN
                ):
                    self._resync(buf)
                    continue
                total = HEADER_SIZE + payload_len + CRC_SIZE
                if len(buf) < total:
                    break
                candidate = bytes(buf[:total])
                try:
                    decode_packet(candidate)
                except ProtocolError:
                    self._resync(buf)
                    continue
                del buf[:total]
                out.append(ReceivedPayload(candidate, self._take_meta()))
                continue

            if buf[0] == ord("#"):
                newline = buf.find(b"\n")
                if newline < 0:
                    if len(buf) > self.max_line:
                        line = bytes(buf)
                        buf.clear()
                        self._handle_comment(line)
                    break
                line = bytes(buf[:newline])
                del buf[: newline + 1]
                self._handle_comment(line)
                continue

            if 0x20 <= buf[0] < 0x7F:
                newline = buf.find(b"\n")
                scan_end = len(buf) if newline < 0 else newline
                bad_index = -1
                for i in range(scan_end):
                    byte = buf[i]
                    if not (0x20 <= byte < 0x7F or byte == 0x09):
                        bad_index = i
                        break
                if bad_index >= 0:
                    magic_at = buf.find(MAGIC, 0, bad_index)
                    if magic_at > 0:
                        self.dropped_bytes += magic_at
                        del buf[:magic_at]
                    else:
                        self.dropped_bytes += bad_index + 1
                        del buf[: bad_index + 1]
                    continue
                if newline < 0:
                    if len(buf) > self.max_line:
                        self.dropped_lines += 1
                        self.dropped_bytes += len(buf)
                        buf.clear()
                    break
                line = bytes(buf[:newline]).strip()
                del buf[: newline + 1]
                if not line:
                    continue
                if line.startswith(b"{"):
                    out.append(ReceivedPayload(line, self._take_meta()))
                    continue
                decoded = _decode_hex_line(line)
                if decoded is not None:
                    self.hex_lines += 1
                    out.append(ReceivedPayload(decoded, self._take_meta()))
                continue

            # Stray binary byte outside a packet; resynchronise on next byte.
            self.dropped_bytes += 1
            del buf[0]

        return out


def list_serial_ports() -> list[tuple[str, str]]:
    try:
        from serial.tools import list_ports
    except ImportError as exc:
        raise RuntimeError(
            "pyserial is required for serial receivers: "
            "python3 -m pip install pyserial"
        ) from exc
    return [(port.device, port.description) for port in list_ports.comports()]


class SerialTransport:
    """Read/write protocol payloads over one serial port.

    ``link="radio"`` talks to a serial-attached LoRa receiver bridge (the
    bridge may frame packets as raw binary, hex lines or JSON events, so
    framing is auto-detected). ``link="usb"`` talks directly to the CanSat's
    USB CDC virtual serial port, which carries the same binary packets with
    no bridge framing.
    """

    def __init__(
        self,
        port: str,
        baudrate: int = 115200,
        *,
        link: str = "radio",
        hex_framing: bool | None = None,
        reconnect_delay_s: float = 2.0,
    ) -> None:
        if link not in ("radio", "usb"):
            raise ValueError("link must be 'radio' or 'usb'")
        self.port = port
        self.baudrate = baudrate
        self.link = link
        self.hex_framing = False if link == "usb" else hex_framing
        self.reconnect_delay_s = reconnect_delay_s
        self._serial: Any = None
        self._decoder = StreamDecoder()
        self._last_open_attempt = 0.0
        self.last_error: str | None = None

    @property
    def description(self) -> str:
        if self.link == "usb":
            return f"USB serial {self.port} (raw binary)"
        if self.hex_framing is True:
            mode = "hex lines"
        elif self.hex_framing is False:
            mode = "raw binary"
        else:
            mode = "auto framing"
        return f"serial {self.port} @ {self.baudrate} baud ({mode})"

    @property
    def decoder(self) -> StreamDecoder:
        return self._decoder

    def open(self) -> None:
        try:
            import serial
        except ImportError as exc:
            raise RuntimeError(
                "pyserial is required for serial receivers: "
                "python3 -m pip install pyserial"
            ) from exc
        self._last_open_attempt = time.monotonic()
        try:
            self._serial = serial.Serial(self.port, self.baudrate, timeout=0.0)
            self.last_error = None
        except Exception as exc:
            self._serial = None
            self.last_error = str(exc)
            raise

    def _try_reopen(self) -> None:
        now = time.monotonic()
        if now - self._last_open_attempt < self.reconnect_delay_s:
            return
        try:
            self.open()
        except Exception:
            pass

    def close(self) -> None:
        if self._serial is not None:
            try:
                self._serial.close()
            except Exception:
                pass
            self._serial = None

    def send(self, payload: bytes) -> None:
        if self._serial is None:
            self._try_reopen()
        if self._serial is None:
            raise RuntimeError(f"serial port {self.port} is not open: {self.last_error}")
        use_hex = (
            self.link == "radio"
            and (
                self.hex_framing
                if self.hex_framing is not None
                else self._decoder.hex_lines > 0
            )
        )
        if use_hex:
            data = bytes(payload).hex().encode("ascii") + b"\n"
        else:
            data = bytes(payload)
        try:
            self._serial.write(data)
            self._serial.flush()
        except Exception as exc:
            self.last_error = str(exc)
            self.close()
            raise RuntimeError(f"serial write failed: {exc}") from exc

    def poll(self) -> list[ReceivedPayload]:
        if self._serial is None:
            self._try_reopen()
            if self._serial is None:
                return []
        try:
            waiting = int(getattr(self._serial, "in_waiting", 0) or 0)
            data = self._serial.read(waiting if waiting > 0 else 1)
        except Exception as exc:
            self.last_error = str(exc)
            self.close()
            return []
        if not data:
            return []
        return self._decoder.feed(data)
