"""Command-line entry point for the CanSat ground station."""

from __future__ import annotations

import argparse
import sys
import time
import webbrowser
from datetime import datetime
from pathlib import Path

from .radio import DEFAULT_RADIO
from .receiver import SerialTransport, list_serial_ports
from .server import StationServer
from .simulator import CanSatSimulator, SimulatedTransport
from .station import GroundStation


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="python -m ground_station",
        description=(
            "Celestium CanSat ground station: receives binary telemetry from a "
            "simulated CanSat or serial LoRa receiver and serves a local "
            "dashboard with live plots, GNSS tracking, state display, remote "
            "control and UK-legal radio settings."
        ),
    )
    parser.add_argument(
        "--receiver",
        choices=("simulated", "serial"),
        default="simulated",
        help="telemetry source (default: simulated demo flight)",
    )
    parser.add_argument("--serial", metavar="DEVICE", help="serial port for --receiver serial")
    parser.add_argument("--baud", type=int, default=115200, help="serial baud rate (default: 115200)")
    parser.add_argument(
        "--serial-hex",
        action="store_true",
        help="serial bridge expects/produces newline-terminated hex frames",
    )
    parser.add_argument("--host", default="127.0.0.1", help="HTTP bind address (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8080, help="HTTP port (default: 8080)")
    parser.add_argument(
        "--csv",
        metavar="PATH",
        help="CSV recording path (default: flight_<timestamp>.csv)",
    )
    parser.add_argument("--no-csv", action="store_true", help="disable CSV recording")
    parser.add_argument(
        "--no-handshake",
        action="store_true",
        help="disable automatic PING/ACK handshake attempts",
    )
    parser.add_argument(
        "--command-timeout",
        type=float,
        default=1.5,
        help="ACK timeout in seconds for commands (default: 1.5)",
    )
    parser.add_argument("--open", action="store_true", help="open the dashboard in a browser")
    parser.add_argument("--list-ports", action="store_true", help="list serial ports and exit")
    return parser


def _make_transport(args: argparse.Namespace):
    if args.receiver == "simulated":
        return SimulatedTransport(CanSatSimulator())
    if not args.serial:
        raise ValueError("--receiver serial requires --serial DEVICE")
    return SerialTransport(args.serial, args.baud, hex_framing=args.serial_hex)


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.list_ports:
        try:
            ports = list_serial_ports()
        except RuntimeError as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 1
        if not ports:
            print("no serial ports found")
            return 0
        for device, description in ports:
            print(f"{device}\t{description}")
        return 0

    try:
        transport = _make_transport(args)
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    csv_path: Path | None
    if args.no_csv:
        csv_path = None
    elif args.csv is not None:
        csv_path = Path(args.csv) if args.csv else None
    else:
        csv_path = Path(f"flight_{datetime.now():%Y%m%d_%H%M%S}.csv")

    station = GroundStation(
        transport,
        command_timeout=args.command_timeout,
        auto_handshake=not args.no_handshake,
    )
    try:
        station.start()
    except Exception as exc:
        print(f"error: could not open receiver: {exc}", file=sys.stderr)
        return 1

    try:
        server = StationServer(station, args.host, args.port)
    except Exception as exc:
        station.stop()
        print(f"error: could not start HTTP server: {exc}", file=sys.stderr)
        return 1
    server.start()

    radio = DEFAULT_RADIO
    print(f"Ground station listening on {server.url}")
    print(f"Receiver: {transport.description}")
    print(
        f"Radio defaults: {radio.frequency_mhz:.3f} MHz, {radio.power_dbm} dBm, "
        f"{radio.bandwidth_khz} kHz, SF{radio.spreading_factor}, "
        f"CR {radio.coding_rate_num}/{radio.coding_rate_den}: "
        f"{radio.airtime_ms():.1f} ms/packet, {radio.duty_cycle_percent():.2f}% duty"
    )
    if csv_path is not None:
        print(f"Recording telemetry to {csv_path} (also downloadable from /api/export.csv)")
    else:
        print("CSV recording disabled")

    if args.open:
        try:
            webbrowser.open(server.url)
        except Exception:
            pass

    status: dict | None = None
    try:
        while True:
            time.sleep(0.5)
    except KeyboardInterrupt:
        print()
    finally:
        try:
            status = station.status()
        except Exception:
            status = None
        server.stop()
        station.stop()
        if csv_path is not None:
            try:
                rows = station.export_csv(csv_path)
                print(f"Saved {rows} telemetry samples to {csv_path}")
            except Exception as exc:
                print(f"error: could not write CSV: {exc}", file=sys.stderr)
        if status is not None:
            link = status["link"]
            print(
                f"Received {link['telemetry_received']} telemetry packets, "
                f"{link['events_received']} events, "
                f"{link['loss_percent']:.1f}% packet loss"
            )

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
