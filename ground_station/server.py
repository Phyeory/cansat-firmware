"""Local HTTP API and dashboard server for the ground station."""

from __future__ import annotations

import json
import posixpath
import threading
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any
from urllib.parse import parse_qs, urlsplit

from .radio import RadioSettings
from .station import CommandOutcome, GroundStation

STATIC_DIR = Path(__file__).resolve().parent / "static"
CONTENT_TYPES = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".svg": "image/svg+xml",
    ".json": "application/json",
    ".png": "image/png",
}
RADIO_FIELDS = (
    "frequency_hz",
    "power_dbm",
    "bandwidth_khz",
    "spreading_factor",
    "coding_rate_num",
    "coding_rate_den",
    "sync_word",
    "crc_on",
)


def _outcome_status(outcome: CommandOutcome) -> int:
    if outcome.local_error:
        return 422
    if outcome.timed_out:
        return 504
    if outcome.ack is None:
        return 502
    return 200


class _Handler(BaseHTTPRequestHandler):
    station: GroundStation
    server_version = "CanSatGroundStation/0.1"

    def log_message(self, format: str, *args: Any) -> None:
        return

    def _send_bytes(
        self, status: int, body: bytes, content_type: str, extra: dict[str, str] | None = None
    ) -> None:
        try:
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            if extra:
                for key, value in extra.items():
                    self.send_header(key, value)
            self.end_headers()
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def _send_json(self, payload: Any, status: int = 200) -> None:
        body = json.dumps(payload).encode("utf-8")
        self._send_bytes(status, body, "application/json; charset=utf-8")

    def _send_error_json(self, status: int, message: str, **extra: Any) -> None:
        payload: dict[str, Any] = {"ok": False, "error": message}
        payload.update(extra)
        self._send_json(payload, status)

    def _read_json(self) -> Any:
        try:
            length = int(self.headers.get("Content-Length", "0") or 0)
        except ValueError as exc:
            raise ValueError("invalid Content-Length") from exc
        if length < 0 or length > 1_000_000:
            raise ValueError("request body too large")
        raw = self.rfile.read(length) if length else b"{}"
        try:
            return json.loads(raw.decode("utf-8") or "{}")
        except (UnicodeDecodeError, ValueError) as exc:
            raise ValueError("invalid JSON body") from exc

    def _query_int(self, query: dict[str, list[str]], name: str, default: int) -> int:
        values = query.get(name)
        if not values:
            return default
        try:
            return int(values[0])
        except ValueError as exc:
            raise ValueError(f"{name} must be an integer") from exc

    def _serve_static(self, relative_path: str) -> None:
        normalized = posixpath.normpath("/" + relative_path).lstrip("/")
        target = (STATIC_DIR / normalized).resolve()
        try:
            target.relative_to(STATIC_DIR.resolve())
        except ValueError:
            self._send_error_json(404, "not found")
            return
        if not target.is_file():
            self._send_error_json(404, "not found")
            return
        content_type = CONTENT_TYPES.get(target.suffix, "application/octet-stream")
        self._send_bytes(200, target.read_bytes(), content_type)

    def do_GET(self) -> None:  # noqa: N802
        parts = urlsplit(self.path)
        path = parts.path
        query = parse_qs(parts.query)

        if path in ("/", "/index.html"):
            self._serve_static("index.html")
            return
        if path.startswith("/static/"):
            self._serve_static(path[len("/static/") :])
            return
        if path == "/favicon.ico":
            self._send_bytes(204, b"", "image/x-icon")
            return

        try:
            if path == "/api/status":
                self._send_json(self.station.status())
                return
            if path == "/api/telemetry":
                since = self._query_int(query, "since", 0)
                limit = self._query_int(query, "limit", 5000)
                self._send_json(self.station.telemetry_since(since, limit))
                return
            if path == "/api/events":
                since = self._query_int(query, "since", 0)
                limit = self._query_int(query, "limit", 500)
                self._send_json(self.station.events_since(since, limit))
                return
            if path == "/api/radio":
                self._send_json(self.station.radio_status())
                return
            if path == "/api/commands":
                limit = self._query_int(query, "limit", 50)
                self._send_json({"commands": self.station.command_history(limit)})
                return
            if path == "/api/export.csv":
                text = self.station.export_csv_text()
                filename = f"flight_{datetime.now():%Y%m%d_%H%M%S}.csv"
                self._send_bytes(
                    200,
                    text.encode("utf-8"),
                    "text/csv; charset=utf-8",
                    {"Content-Disposition": f'attachment; filename="{filename}"'},
                )
                return
        except ValueError as exc:
            self._send_error_json(400, str(exc))
            return
        except Exception as exc:
            self._send_error_json(500, f"internal error: {exc}")
            return
        self._send_error_json(404, "not found")

    def do_POST(self) -> None:  # noqa: N802
        parts = urlsplit(self.path)
        path = parts.path
        try:
            body = self._read_json()
        except ValueError as exc:
            self._send_error_json(400, str(exc))
            return
        if not isinstance(body, dict):
            self._send_error_json(400, "JSON body must be an object")
            return

        try:
            if path == "/api/command":
                self._handle_command(body)
                return
            if path == "/api/radio":
                self._handle_radio(body)
                return
            if path == "/api/handshake":
                outcome = self.station.handshake()
                self._send_json(outcome.to_dict(), _outcome_status(outcome))
                return
        except Exception as exc:
            self._send_error_json(500, f"internal error: {exc}")
            return
        self._send_error_json(404, "not found")

    def _handle_command(self, body: dict[str, Any]) -> None:
        action = body.get("action")
        handlers = {
            "ping": self.station.ping,
            "handshake": self.station.handshake,
            "arm": self.station.arm,
            "disarm": self.station.disarm,
            "deploy_parachute": self.station.deploy_parachute,
            "deploy_fins": self.station.deploy_fins,
        }
        handler = handlers.get(action) if isinstance(action, str) else None
        if handler is None:
            self._send_error_json(
                400,
                "unknown action; expected one of: " + ", ".join(sorted(handlers)),
            )
            return
        outcome = handler()
        self._send_json(outcome.to_dict(), _outcome_status(outcome))

    def _handle_radio(self, body: dict[str, Any]) -> None:
        allowed = set(RADIO_FIELDS) | {"frequency_mhz"}
        unknown = sorted(set(body) - allowed)
        if unknown:
            self._send_error_json(400, "unknown radio fields: " + ", ".join(unknown))
            return
        values = self.station.radio_settings().to_dict()
        if "frequency_mhz" in body and "frequency_hz" not in body:
            try:
                values["frequency_hz"] = int(round(float(body["frequency_mhz"]) * 1_000_000))
            except (TypeError, ValueError):
                self._send_error_json(400, "frequency_mhz must be a number")
                return
        for field in RADIO_FIELDS:
            if field in body:
                value = body[field]
                if isinstance(value, bool):
                    value = int(value)
                if not isinstance(value, (int, float, str)):
                    self._send_error_json(400, f"{field} must be an integer")
                    return
                try:
                    values[field] = int(value)
                except (TypeError, ValueError):
                    self._send_error_json(400, f"{field} must be an integer")
                    return
        try:
            candidate = RadioSettings.from_dict(values)
        except (TypeError, ValueError) as exc:
            self._send_error_json(400, f"invalid radio settings: {exc}")
            return
        outcome = self.station.set_radio(candidate)
        self._send_json(outcome.to_dict(), _outcome_status(outcome))


class StationServer:
    """Threaded local HTTP server exposing the station API and dashboard."""

    def __init__(self, station: GroundStation, host: str = "127.0.0.1", port: int = 8080) -> None:
        self.station = station
        self.host = host
        handler = type("BoundStationHandler", (_Handler,), {"station": station})
        self.httpd = ThreadingHTTPServer((host, port), handler)
        self.httpd.daemon_threads = True
        self.port = self.httpd.server_address[1]
        self._thread: threading.Thread | None = None

    @property
    def url(self) -> str:
        host = self.host
        if host in ("0.0.0.0", "::"):
            host = "127.0.0.1"
        return f"http://{host}:{self.port}/"

    def start(self) -> None:
        if self._thread is not None:
            return
        self._thread = threading.Thread(
            target=self.httpd.serve_forever,
            kwargs={"poll_interval": 0.2},
            name="cansat-http",
            daemon=True,
        )
        self._thread.start()

    def serve_forever(self) -> None:
        self.httpd.serve_forever(poll_interval=0.2)

    def stop(self) -> None:
        self.httpd.shutdown()
        self.httpd.server_close()
        if self._thread is not None:
            self._thread.join(timeout=2.0)
            self._thread = None
