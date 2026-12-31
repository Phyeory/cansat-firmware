"""Command-line entry point for the CanSat ground station TUI."""

from __future__ import annotations

import argparse
import sys
from datetime import datetime
from pathlib import Path

from .receiver import SerialTransport, list_serial_ports
from .simulator import CanSatSimulator, SimulatedTransport
from .station import GroundStation
from .tui import run_tui


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="python -m ground_station",
        description=(
            "Atratus Aerospace CanSat ground station: receives binary telemetry from a "
            "serial LoRa receiver, a direct USB CDC serial link or the built-in "
            "simulator and runs a full-screen terminal UI with live plots, GNSS "
            "tracking, remote control and UK-legal radio settings."
        ),
    )
    parser.add_argument(
        "port",
        nargs="?",
        metavar="PORT",
        help="serial port of the LoRa receiver or USB CDC link (default: detected)",
    )
    parser.add_argument(
        "--sim",
        action="store_true",
        help="run the built-in simulated flight instead of a serial receiver",
    )
    parser.add_argument(
        "--usb",
        action="store_true",
        help="talk directly to the CanSat over its USB CDC serial port",
    )
    parser.add_argument(
        "--baud",
        type=int,
        default=115200,
        help="serial baud rate (default: 115200)",
    )
    parser.add_argument(
        "--list-ports",
        action="store_true",
        help="list serial ports and exit",
    )
    return parser


def _auto_port(usb: bool = False) -> str:
    ports = list_serial_ports()
    if not ports:
        raise RuntimeError(
            "no serial ports found; connect the LoRa receiver or the CanSat USB "
            "port, or pass --sim"
        )
    preferred = ("ttyACM", "usb") if usb else ("ttyUSB", "ttyACM", "usb")
    for device, description in ports:
        text = f"{device} {description}".lower()
        if any(token.lower() in text for token in preferred):
            return device
    return ports[0][0]


def _make_transport(args: argparse.Namespace):
    if args.sim:
        if args.port:
            raise ValueError("PORT cannot be combined with --sim")
        if args.usb:
            raise ValueError("--usb cannot be combined with --sim")
        return SimulatedTransport(CanSatSimulator())
    if args.usb:
        port = args.port or _auto_port(usb=True)
        return SerialTransport(port, args.baud, link="usb")
    port = args.port or _auto_port()
    return SerialTransport(port, args.baud, link="radio")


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

    if not (sys.stdin.isatty() and sys.stdout.isatty()):
        print("error: the ground station TUI needs an interactive terminal", file=sys.stderr)
        return 1

    try:
        transport = _make_transport(args)
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    station = GroundStation(transport)
    try:
        station.start()
    except Exception as exc:
        print(f"error: could not open receiver: {exc}", file=sys.stderr)
        return 1

    csv_path = Path(f"flight_{datetime.now():%Y%m%d_%H%M%S}.csv")
    exit_code = 0
    try:
        run_tui(station, csv_path=csv_path)
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        exit_code = 1
    finally:
        try:
            status = station.status()
        except Exception:
            status = None
        station.stop()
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
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
