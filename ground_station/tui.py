"""Full-screen terminal UI for the Atratus Aerospace CanSat ground station.

Standard-library :mod:`curses` only. The layout uses Unicode box drawing and
braille-resolution charts when the terminal supports UTF-8, and falls back to
plain ASCII otherwise. It covers live flight state and flags, sensor
readouts, charts, GNSS track, radio settings with UK legality preview,
events/commands logs and remote control.
"""

from __future__ import annotations

import curses
import locale
import math
import os
import queue
import sys
import threading
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
from typing import Any, Callable, Sequence

from .protocol import CMD_SET_RADIO, STATE_NAMES
from .radio import (
    DEFAULT_RADIO,
    MAX_RADIO_POWER_DBM,
    SUPPORTED_BANDWIDTHS_KHZ,
    SUPPORTED_CODING_RATES,
    TELEMETRY_PERIOD_MS,
    UK_LOW_POWER_DBM,
    UK_MAX_DUTY_PERCENT,
    UK_MAX_FREQUENCY_HZ,
    UK_MAX_POWER_DBM,
    UK_MIN_FREQUENCY_HZ,
    RadioSettings,
)
from .station import GroundStation

TABS = ("Flight", "Charts", "Map", "Radio", "Logs", "Debug")
MIN_COLS = 92
MIN_ROWS = 28

RADIO_ROWS = (
    "frequency",
    "power",
    "bandwidth",
    "spreading_factor",
    "coding_rate",
    "sync_word",
    "crc",
    "apply",
    "defaults",
)
RADIO_LABELS = {
    "frequency": "Frequency",
    "power": "Power",
    "bandwidth": "Bandwidth",
    "spreading_factor": "Spreading factor",
    "coding_rate": "Coding rate",
    "sync_word": "Sync word",
    "crc": "CRC",
    "apply": "Apply to CanSat",
    "defaults": "Defaults",
}

# Short labels for the 7 validity bits, in protocol order (BMP581...BSEC).
SENSOR_SHORT = {
    "bmp581": "BMP",
    "bme688": "BME",
    "lsm6dsv": "IMU",
    "mlx90395": "MAG",
    "sht45": "SHT",
    "gnss": "GNSS",
    "bsec": "BSEC",
}

READOUT_FIELDS = (
    ("GNSS altitude", "gnss"),
    ("Pressure", "bmp581"),
    ("Temperature", "bmp581"),
    ("BME pressure", "bme688"),
    ("BME temp", "bme688"),
    ("Humidity", "bme688"),
    ("Gas resistance", "bme688"),
    ("SHT45 T/RH", "sht45"),
    ("Acceleration", "lsm6dsv"),
    ("Gyroscope", "lsm6dsv"),
    ("Magnetometer", "mlx90395"),
    ("GNSS position", "gnss"),
    ("Satellites", "gnss"),
    ("Heater", "bme688"),
)

_BRAILLE_BITS = ((0x01, 0x08), (0x02, 0x10), (0x04, 0x20), (0x40, 0x80))
_COLOR_PAIRS = {
    "accent": curses.COLOR_CYAN,
    "ok": curses.COLOR_GREEN,
    "warn": curses.COLOR_YELLOW,
    "bad": curses.COLOR_RED,
    "muted": curses.COLOR_BLUE,
    "purple": curses.COLOR_MAGENTA,
}


@dataclass
class Theme:
    """Logical terminal attributes; all zero is a valid no-colour theme."""

    accent: int = 0
    ok: int = 0
    warn: int = 0
    bad: int = 0
    muted: int = 0
    purple: int = 0
    bold: int = 0
    dim: int = 0
    header: int = 0
    header_ok: int = 0
    header_warn: int = 0
    header_bad: int = 0
    tab_active: int = 0
    tab_inactive: int = 0
    box: int = 0
    selected: int = 0
    edit: int = 0

    def style(self, name: str) -> int:
        return {
            "accent": self.accent,
            "ok": self.ok,
            "warn": self.warn,
            "bad": self.bad,
            "muted": self.muted,
            "purple": self.purple,
            "bold": self.bold,
            "dim": self.dim,
            "edit": self.edit,
        }.get(name, 0)


class Glyphs:
    """Unicode drawing characters with an ASCII fallback."""

    def __init__(self, unicode: bool = True) -> None:
        self.unicode = unicode
        if unicode:
            self.h = "─"
            self.v = "│"
            self.tl = "┌"
            self.tr = "┐"
            self.bl = "└"
            self.br = "┘"
            self.arrow = "→"
            self.left = "←"
            self.right = "→"
            self.dot = "·"
            self.dash = "—"
            self.bullet = "●"
            self.hollow = "○"
            self.up = "▲"
            self.down = "▼"
            self.cursor = "█"
            self.ohm = "Ω"
            self.unit_c = "°C"
            self.unit_ut = "µT"
            self.unit_mps2 = "m/s²"
            self.unit_dps = "°/s"
        else:
            self.h = "-"
            self.v = "|"
            self.tl = "+"
            self.tr = "+"
            self.bl = "+"
            self.br = "+"
            self.arrow = "->"
            self.left = "<-"
            self.right = "->"
            self.dot = "-"
            self.dash = "--"
            self.bullet = "*"
            self.hollow = "o"
            self.up = "^"
            self.down = "v"
            self.cursor = "_"
            self.ohm = "ohm"
            self.unit_c = "C"
            self.unit_ut = "uT"
            self.unit_mps2 = "m/s^2"
            self.unit_dps = "deg/s"


def make_theme(use_color: bool) -> Theme:
    """Build the curses attribute theme (call after ``initscr``)."""
    bold = curses.A_BOLD
    dim = curses.A_DIM
    reverse = curses.A_REVERSE
    if use_color:
        try:
            curses.start_color()
            try:
                curses.use_default_colors()
                background = -1
            except curses.error:
                background = curses.COLOR_BLACK
            for index, key in enumerate(_COLOR_PAIRS, start=1):
                curses.init_pair(index, _COLOR_PAIRS[key], background)
            pairs = {
                key: index for index, key in enumerate(_COLOR_PAIRS, start=1)
            }

            def color(name: str, extra: int = 0) -> int:
                return curses.color_pair(pairs[name]) | extra

            return Theme(
                accent=color("accent", bold),
                ok=color("ok", bold),
                warn=color("warn", bold),
                bad=color("bad", bold),
                muted=color("muted"),
                purple=color("purple", bold),
                bold=bold,
                dim=dim,
                header=reverse | bold,
                header_ok=color("ok", reverse | bold),
                header_warn=color("warn", reverse | bold),
                header_bad=color("bad", reverse | bold),
                tab_active=color("accent", reverse | bold),
                tab_inactive=color("muted", bold),
                box=0,
                selected=color("accent", reverse | bold),
                edit=color("warn", bold),
            )
        except curses.error:
            pass
    return Theme(
        accent=bold,
        ok=bold,
        warn=curses.A_UNDERLINE | bold,
        bad=reverse | bold,
        muted=dim,
        purple=bold,
        bold=bold,
        dim=dim,
        header=reverse | bold,
        header_ok=reverse | bold,
        header_warn=curses.A_UNDERLINE | reverse | bold,
        header_bad=reverse | bold,
        tab_active=reverse | bold,
        tab_inactive=bold,
        box=0,
        selected=reverse | bold,
        edit=curses.A_UNDERLINE | bold,
    )


def terminal_supports_unicode() -> bool:
    try:
        encoding = (getattr(sys.stdout, "encoding", "") or "").lower()
    except Exception:
        encoding = ""
    if "utf" not in encoding:
        return False
    if os.environ.get("TERM", "").lower() == "linux":
        return False
    return True


class CursesTerminal:
    """Thin clipped wrapper around a curses window."""

    def __init__(self, stdscr: Any) -> None:
        self.scr = stdscr

    def size(self) -> tuple[int, int]:
        return self.scr.getmaxyx()

    def addstr(self, y: int, x: int, text: str, attr: int = 0) -> None:
        if not text:
            return
        h, w = self.size()
        if y < 0 or y >= h or x >= w:
            return
        if x < 0:
            text = text[-x:]
            x = 0
        text = text[: max(0, w - x)]
        # Writing the bottom-right cell raises in curses.
        if y == h - 1 and x + len(text) >= w:
            text = text[: max(0, w - x - 1)]
        if not text:
            return
        try:
            self.scr.addstr(y, x, text, attr)
        except curses.error:
            pass

    def erase(self) -> None:
        self.scr.erase()

    def refresh(self) -> None:
        self.scr.refresh()


# --------------------------------------------------------------------- helpers


def _put(term: Any, y: int, x: int, text: str, attr: int = 0, limit: int | None = None) -> int:
    if limit is not None:
        if limit <= 0:
            return 0
        text = text[:limit]
    if text:
        term.addstr(y, x, text, attr)
    return len(text)


def _wrap(text: str, width: int) -> list[str]:
    if width < 2:
        return [text[: max(1, width)]]
    lines: list[str] = []
    line = ""
    for word in text.split():
        if not line:
            line = word[:width]
        elif len(line) + 1 + len(word) <= width:
            line += " " + word
        else:
            lines.append(line)
            line = word[:width]
    if line:
        lines.append(line)
    return lines or [""]


def _time_of_day(iso: str | None) -> str:
    if not iso:
        return "-"
    try:
        return datetime.fromisoformat(iso).strftime("%H:%M:%S")
    except (TypeError, ValueError):
        return str(iso)


def _nice_distance(meters: float) -> float:
    if not (meters > 0) or not math.isfinite(meters):
        return 1.0
    magnitude = 10 ** math.floor(math.log10(meters))
    for factor in (5, 2, 1):
        if factor * magnitude <= meters:
            return float(factor * magnitude)
    return float(magnitude)


def _fmt_distance(meters: float) -> str:
    if meters >= 1000.0:
        return f"{meters / 1000.0:g} km"
    if meters >= 10.0:
        return f"{meters:.0f} m"
    return f"{meters:.1f} m"


def _axis_decimals(span: float) -> int:
    if not (span > 0.0) or not math.isfinite(span):
        return 1
    magnitude = math.floor(math.log10(span))
    return max(0, min(6, 2 - int(magnitude)))


def _fmt_axis(value: float, decimals: int) -> str:
    if not math.isfinite(value):
        return "-"
    return f"{value:.{decimals}f}"


def _fill_rect(term: Any, y: int, x: int, h: int, w: int, attr: int = 0) -> None:
    if h <= 0 or w <= 0:
        return
    blank = " " * w
    for row in range(h):
        term.addstr(y + row, x, blank, attr)


def draw_panel(
    term: Any,
    theme: Theme,
    glyphs: Glyphs,
    y: int,
    x: int,
    h: int,
    w: int,
    title: str = "",
    right: str = "",
    right_attr: int | None = None,
) -> tuple[int, int, int, int]:
    """Draw a bordered panel and return its inner (y, x, h, w)."""
    if h < 2 or w < 2:
        return (y + 1, x + 1, max(0, h - 2), max(0, w - 2))
    border = theme.muted
    _fill_rect(term, y + 1, x + 1, h - 2, w - 2, 0)
    # Top border with room for title and right-side note.
    hline = glyphs.h * max(0, w - 2)
    _put(term, y, x, glyphs.tl + hline + glyphs.tr, border)
    used_right = 0
    if right:
        rtext = f" {right} "[: max(0, w - 4)]
        if rtext:
            rx = x + w - 1 - len(rtext)
            if rx > x + 2:
                _put(term, y, rx, rtext, right_attr if right_attr is not None else theme.muted)
                used_right = len(rtext)
    used_left = 0
    if title:
        ttext = f" {title} "[: max(0, w - 4)]
        if ttext:
            limit = w - 3 - used_right
            ttext = ttext[: max(0, limit)]
            _put(term, y, x + 2, ttext, theme.accent, limit=limit)
    for row in range(y + 1, y + h - 1):
        _put(term, row, x, glyphs.v, border)
        _put(term, row, x + w - 1, glyphs.v, border)
    _put(term, y + h - 1, x, glyphs.bl + glyphs.h * max(0, w - 2) + glyphs.br, border)
    return (y + 1, x + 1, h - 2, w - 2)


# --------------------------------------------------------------------- canvases


class BrailleCanvas:
    """2x4 dot-per-cell canvas rendered as Unicode braille characters."""

    def __init__(self, cols: int, rows: int) -> None:
        self.cols = max(1, cols)
        self.rows = max(1, rows)
        self.dw = self.cols * 2
        self.dh = self.rows * 4
        self.masks = [[0] * self.cols for _ in range(self.rows)]
        self.styles: list[list[str | None]] = [[None] * self.cols for _ in range(self.rows)]

    def set_dot(self, dx: int, dy: int, style: str) -> None:
        if dx < 0 or dy < 0 or dx >= self.dw or dy >= self.dh:
            return
        col = dx // 2
        row = dy // 4
        bit = _BRAILLE_BITS[dy % 4][dx % 2]
        self.masks[row][col] |= bit
        self.styles[row][col] = style

    def point(self, x: int, y: int, style: str, size: int = 1) -> None:
        if size <= 1:
            self.set_dot(x, y, style)
            return
        for ox in range(size):
            for oy in range(size):
                self.set_dot(x + ox, y + oy, style)

    def fill_cell(self, x: int, y: int, style: str) -> None:
        if x < 0 or y < 0 or x >= self.dw or y >= self.dh:
            return
        col, row = x // 2, y // 4
        self.masks[row][col] = 0xFF
        self.styles[row][col] = style

    def line(self, x0: int, y0: int, x1: int, y1: int, style: str) -> None:
        dx = abs(x1 - x0)
        dy = abs(y1 - y0)
        sx = 1 if x0 < x1 else -1
        sy = 1 if y0 < y1 else -1
        err = dx - dy
        x, y = x0, y0
        while True:
            self.set_dot(x, y, style)
            if x == x1 and y == y1:
                break
            e2 = 2 * err
            if e2 > -dy:
                err -= dy
                x += sx
            if e2 < dx:
                err += dx
                y += sy

    def render(self, term: Any, theme: Theme, y: int, x: int) -> None:
        for row in range(self.rows):
            mask_row = self.masks[row]
            style_row = self.styles[row]
            for col in range(self.cols):
                mask = mask_row[col]
                if mask:
                    style = style_row[col] or ""
                    term.addstr(y + row, x + col, chr(0x2800 + mask), theme.style(style))


class AsciiCanvas:
    """Coarse character-cell canvas used when Unicode is unavailable."""

    def __init__(self, cols: int, rows: int) -> None:
        self.cols = max(1, cols)
        self.rows = max(1, rows)
        self.chars = [[" "] * self.cols for _ in range(self.rows)]
        self.styles: list[list[str | None]] = [[None] * self.cols for _ in range(self.rows)]

    def set_cell(self, x: int, y: int, style: str, marker: str = "*") -> None:
        if x < 0 or y < 0 or x >= self.cols or y >= self.rows:
            return
        self.chars[y][x] = marker
        self.styles[y][x] = style

    def point(self, x: int, y: int, style: str, marker: str = "*") -> None:
        self.set_cell(x, y, style, marker)

    def line(self, x0: int, y0: int, x1: int, y1: int, style: str, marker: str = "*") -> None:
        dx = abs(x1 - x0)
        dy = abs(y1 - y0)
        sx = 1 if x0 < x1 else -1
        sy = 1 if y0 < y1 else -1
        err = dx - dy
        x, y = x0, y0
        while True:
            self.set_cell(x, y, style, marker)
            if x == x1 and y == y1:
                break
            e2 = 2 * err
            if e2 > -dy:
                err -= dy
                x += sx
            if e2 < dx:
                err += dx
                y += sy

    def render(self, term: Any, theme: Theme, y: int, x: int) -> None:
        for row in range(self.rows):
            for col in range(self.cols):
                ch = self.chars[row][col]
                if ch != " ":
                    style = self.styles[row][col] or ""
                    term.addstr(y + row, x + col, ch, theme.style(style))


# --------------------------------------------------------------------- charts


@dataclass
class ChartSeries:
    name: str
    points: Sequence[tuple[float, float] | None]
    style: str = "accent"
    scatter: bool = False


def _finite_points(series: ChartSeries) -> list[tuple[float, float]]:
    out: list[tuple[float, float]] = []
    for point in series.points:
        if point is None:
            continue
        try:
            x, y = float(point[0]), float(point[1])
        except (TypeError, ValueError, IndexError):
            continue
        if math.isfinite(x) and math.isfinite(y):
            out.append((x, y))
    return out


def draw_chart(
    term: Any,
    theme: Theme,
    glyphs: Glyphs,
    y: int,
    x: int,
    h: int,
    w: int,
    title: str,
    series: Sequence[ChartSeries],
    x_suffix: str = "",
    right: str = "",
) -> None:
    """Draw a line/scatter chart inside a bordered panel."""
    iy, ix, ih, iw = draw_panel(term, theme, glyphs, y, x, h, w, title, right)
    if ih < 3 or iw < 12:
        return
    finite: list[tuple[float, float]] = []
    for item in series:
        finite.extend(_finite_points(item))
    if not finite:
        text = "Waiting for telemetry..."
        if len(text) > iw:
            text = "Waiting..."
        term.addstr(
            iy + ih // 2,
            ix + max(0, (iw - len(text)) // 2),
            text,
            theme.muted,
        )
        return

    xmin = min(p[0] for p in finite)
    xmax = max(p[0] for p in finite)
    ymin = min(p[1] for p in finite)
    ymax = max(p[1] for p in finite)
    if xmin == xmax:
        center = (xmin + xmax) / 2.0
        pad = 1.0 if abs(center) < 1e-9 else max(abs(center) * 0.05, 1e-6)
        xmin, xmax = center - pad, center + pad
    else:
        pad = (xmax - xmin) * 0.02
        xmin -= pad
        xmax += pad
    if ymin == ymax:
        center = (ymin + ymax) / 2.0
        pad = 0.5 if abs(center) < 1e-9 else max(abs(center) * 0.05, 0.1)
        ymin, ymax = center - pad, center + pad
    else:
        pad = (ymax - ymin) * 0.07
        ymin -= pad
        ymax += pad

    x_span = xmax - xmin
    y_span = ymax - ymin
    x_dec = _axis_decimals(x_span)
    y_dec = _axis_decimals(y_span)
    ymax_s = _fmt_axis(ymax, y_dec)
    ymin_s = _fmt_axis(ymin, y_dec)
    ymid_s = _fmt_axis((ymin + ymax) / 2.0, y_dec)
    label_w = max(len(ymax_s), len(ymin_s), len(ymid_s)) + 1
    label_w = min(label_w, max(4, iw // 3))
    axis_x = ix + label_w
    plot_x = axis_x + 1
    plot_w = iw - label_w - 1
    if plot_w < 4:
        return
    plot_rows = ih - 1 if ih >= 4 else ih
    if plot_rows < 2:
        return

    # Y tick labels (top, middle, bottom) and the vertical axis.
    def y_label(row: int, text: str) -> None:
        text = text[: max(0, label_w - 1)]
        term.addstr(row, axis_x - len(text), text, theme.muted)

    y_label(iy, ymax_s)
    if plot_rows >= 4:
        y_label(iy + plot_rows // 2, ymid_s)
    y_label(iy + plot_rows - 1, ymin_s)
    for row in range(iy, iy + plot_rows):
        term.addstr(row, axis_x, glyphs.v, theme.muted)

    # X tick labels on the row below the plot.
    if ih >= 4:
        xrow = iy + plot_rows
        start = f"{_fmt_axis(xmin, x_dec)}{x_suffix}"
        end = f"{_fmt_axis(xmax, x_dec)}{x_suffix}"
        middle = f"{_fmt_axis((xmin + xmax) / 2.0, x_dec)}{x_suffix}"
        term.addstr(xrow, plot_x, start[:plot_w], theme.muted)
        if len(start) + len(end) + 1 < plot_w:
            term.addstr(xrow, plot_x + plot_w - len(end), end, theme.muted)
            if len(start) + len(middle) + len(end) + 2 < plot_w:
                mcol = plot_x + (plot_w - len(middle)) // 2
                term.addstr(xrow, mcol, middle, theme.muted)

    if glyphs.unicode:
        canvas: Any = BrailleCanvas(plot_w, plot_rows)
        dw = canvas.dw
        dh = canvas.dh

        def map_dot(px: float, py: float) -> tuple[int, int]:
            dx = round((px - xmin) / x_span * (dw - 1))
            dy = round((1.0 - (py - ymin) / y_span) * (dh - 1))
            return dx, dy

        for item in series:
            prev: tuple[int, int] | None = None
            for point in item.points:
                if point is None:
                    prev = None
                    continue
                try:
                    px, py = float(point[0]), float(point[1])
                except (TypeError, ValueError, IndexError):
                    prev = None
                    continue
                if not (math.isfinite(px) and math.isfinite(py)):
                    prev = None
                    continue
                dx, dy = map_dot(px, py)
                if item.scatter:
                    canvas.point(dx, dy, item.style, size=2)
                else:
                    if prev is not None:
                        canvas.line(prev[0], prev[1], dx, dy, item.style)
                    else:
                        canvas.point(dx, dy, item.style, size=2)
                    prev = (dx, dy)
        canvas.render(term, theme, iy, plot_x)
    else:
        acanvas = AsciiCanvas(plot_w, plot_rows)
        markers = ("*", "+", "x", "o", "#")

        def map_cell(px: float, py: float) -> tuple[int, int]:
            cx = round((px - xmin) / x_span * (plot_w - 1))
            cy = round((1.0 - (py - ymin) / y_span) * (plot_rows - 1))
            return cx, cy

        for index, item in enumerate(series):
            marker = markers[index % len(markers)]
            prev_c: tuple[int, int] | None = None
            for point in item.points:
                if point is None:
                    prev_c = None
                    continue
                try:
                    px, py = float(point[0]), float(point[1])
                except (TypeError, ValueError, IndexError):
                    prev_c = None
                    continue
                if not (math.isfinite(px) and math.isfinite(py)):
                    prev_c = None
                    continue
                cx, cy = map_cell(px, py)
                if item.scatter:
                    acanvas.point(cx, cy, item.style, marker)
                else:
                    if prev_c is not None:
                        acanvas.line(prev_c[0], prev_c[1], cx, cy, item.style, marker)
                    else:
                        acanvas.point(cx, cy, item.style, marker)
                    prev_c = (cx, cy)
        acanvas.render(term, theme, iy, plot_x)

    # Small legend for multi-series charts, inside the top-right of the pane.
    if len(series) > 1:
        legend_parts: list[str] = []
        lx = ix + iw - 1
        for item in reversed(series):
            text = f"{item.name}"
            width = len(text) + 1
            if lx - width < ix + 2:
                break
            lx -= width
            term.addstr(iy, lx, text, theme.style(item.style))
            term.addstr(iy, lx + len(text), " ", 0)
            lx -= 1


# --------------------------------------------------------------------- app


class TuiApp:
    """State, rendering and key handling for the full-screen TUI."""

    def __init__(
        self,
        station: GroundStation,
        *,
        csv_path: str | Path | None = None,
        unicode: bool = True,
        max_samples: int = 20_000,
        max_events: int = 2_000,
    ) -> None:
        self.station = station
        self.csv_path = Path(csv_path) if csv_path is not None else None
        self.glyphs = Glyphs(unicode)
        self.max_samples = max_samples
        self.max_events = max_events

        self.samples: list[dict[str, Any]] = []
        self.events: list[dict[str, Any]] = []
        self.commands: list[dict[str, Any]] = []
        self.status: dict[str, Any] | None = None
        self.radio_info: dict[str, Any] | None = None
        self.debug_info: dict[str, Any] | None = None

        self._last_index = 0
        self._last_event_index = 0

        self.tab = 0
        self.message: tuple[str, str] = ("Ready", "muted")
        self.last_command: tuple[str, str] = ("Ready", "muted")
        self.modal: tuple[Any, ...] | None = None
        self.busy = False
        self.pending_label: str | None = None
        self.log_scroll = 0
        self.last_size = (0, 0)
        self._debug_auto_requested = False

        self._results: queue.Queue[tuple[str, Any, Exception | None]] = queue.Queue()
        self._tab_hits: list[tuple[int, int, int]] = []
        self._action_hits: list[tuple[int, int, int, str]] = []
        self._radio_hits: list[tuple[int, int]] = []

        self.radio_values = DEFAULT_RADIO.to_dict()
        self.radio_sel = 0
        self.edit_field: str | None = None
        self.edit_buffer = ""
        self._load_radio_from_station()
        self.poll()

    # ------------------------------------------------------------- data access

    def _set_message(self, text: str, style: str = "muted") -> None:
        self.message = (text, style)

    def _load_radio_from_station(self) -> None:
        settings = self.station.radio_settings()
        self.radio_values = settings.to_dict()

    def poll(self) -> None:
        """Pull fresh data from the station into TUI buffers."""
        self._drain_results()
        self.status = self.station.status()

        telemetry = self.station.telemetry_since(self._last_index, 5000)
        new_samples = telemetry.get("samples") or []
        if new_samples:
            self.samples.extend(new_samples)
            if len(self.samples) > self.max_samples:
                del self.samples[: len(self.samples) - self.max_samples]
        self._last_index = int(telemetry.get("next_index", self._last_index))

        events = self.station.events_since(self._last_event_index, 500)
        new_events = events.get("events") or []
        if new_events:
            self.events.extend(new_events)
            if len(self.events) > self.max_events:
                del self.events[: len(self.events) - self.max_events]
        self._last_event_index = int(events.get("next_index", self._last_event_index))

        self.commands = self.station.command_history(100)
        self.radio_info = self.station.radio_status()
        self.debug_info = self.station.debug_status()

    # ------------------------------------------------------------- command I/O

    def _dispatch(self, label: str, fn: Callable[[], Any]) -> None:
        if self.busy:
            self._set_message(f"Waiting for {self.pending_label}...", "warn")
            return
        self.busy = True
        self.pending_label = label
        self.last_command = (f"Sending {label}...", "warn")
        self._set_message(f"Sending {label}...", "warn")

        def work() -> None:
            try:
                outcome = fn()
            except Exception as exc:  # pragma: no cover - defensive
                self._results.put((label, None, exc))
                return
            self._results.put((label, outcome, None))

        threading.Thread(target=work, name="cansat-tui-cmd", daemon=True).start()

    def _drain_results(self) -> None:
        while True:
            try:
                label, outcome, error = self._results.get_nowait()
            except queue.Empty:
                return
            self.busy = False
            self.pending_label = None
            if error is not None or outcome is None:
                text = f"{label}: {error or 'failed'}"
                self.last_command = (text, "bad")
                self._set_message(text, "bad")
                continue
            if outcome.ok:
                latency = (
                    f" {self.glyphs.dot} {outcome.latency_ms:.0f} ms"
                    if outcome.latency_ms is not None
                    else ""
                )
                text = f"{label} OK{latency}"
                self.last_command = (text, "ok")
                self._set_message(text, "ok")
            else:
                detail = outcome.result_name or outcome.error or "failed"
                if outcome.result_name and outcome.error:
                    detail = f"{outcome.result_name} {self.glyphs.dot} {outcome.error}"
                text = f"{label}: {detail}"
                self.last_command = (text, "bad")
                self._set_message(text, "bad")
            if outcome.command_id == CMD_SET_RADIO and outcome.ok:
                self._load_radio_from_station()

    def _status_flags(self) -> dict[str, bool]:
        status = self.status or {}
        state = status.get("state") or {}
        flags = state.get("flags_detail") or {}
        if not flags and self.samples:
            flags = self.samples[-1].get("flags_detail") or {}
        return flags

    def _connected(self) -> bool:
        link = (self.status or {}).get("link") or {}
        return link.get("state") == "connected"

    def _request_action(self, action: str) -> None:
        if self.busy:
            self._set_message(f"Waiting for {self.pending_label}...", "warn")
            return
        flags = self._status_flags()
        connected = self._connected()
        armed = bool(flags.get("armed"))
        if action == "arm":
            if not connected:
                self._set_message("Arm disabled: no telemetry link", "warn")
                return
            if armed:
                self._set_message("Already armed", "muted")
                return
            self.modal = (
                "confirm",
                "Arm the CanSat? Deploy commands will be accepted.",
                "arm",
            )
        elif action == "disarm":
            if not connected:
                self._set_message("Disarm disabled: no telemetry link", "warn")
                return
            if not armed:
                self._set_message("Not armed", "muted")
                return
            self._execute_action("disarm")
        elif action in ("deploy_parachute", "deploy_fins"):
            deployed_key = (
                "parachute_deployed" if action == "deploy_parachute" else "fins_deployed"
            )
            noun = "parachute" if action == "deploy_parachute" else "fins"
            if not connected:
                self._set_message(f"Deploy {noun} disabled: no telemetry link", "warn")
                return
            if not armed:
                self._set_message(f"Deploy {noun} disabled: arm first", "warn")
                return
            if flags.get(deployed_key):
                self._set_message(f"{noun.capitalize()} already deployed", "muted")
                return
            self.modal = (
                "confirm",
                f"Deploy the {noun} now?",
                action,
            )

    def _execute_action(self, action: str) -> None:
        if action == "ping":
            self._dispatch("PING", self.station.handshake)
        elif action == "arm":
            self._dispatch("Arm", self.station.arm)
        elif action == "disarm":
            self._dispatch("Disarm", self.station.disarm)
        elif action == "deploy_parachute":
            self._dispatch("Deploy parachute", self.station.deploy_parachute)
        elif action == "deploy_fins":
            self._dispatch("Deploy fins", self.station.deploy_fins)
        elif action == "debug":
            self._dispatch("DEBUG", self.station.debug)

    def _select_tab(self, index: int) -> None:
        self.tab = index % len(TABS)
        self.edit_field = None
        if self.tab == 5:
            self._maybe_auto_debug()

    def _maybe_auto_debug(self) -> None:
        """Run one DEBUG ping the first time the Debug tab is opened."""
        if self._debug_auto_requested or self.busy or not self._connected():
            return
        latest = (self.debug_info or {}).get("latest")
        if latest is not None:
            return
        self._debug_auto_requested = True
        self._execute_action("debug")

    # ------------------------------------------------------------- radio form

    def _candidate(self) -> RadioSettings:
        return RadioSettings.from_dict(self.radio_values)

    def _radio_errors(self) -> tuple[list[str], list[str]]:
        candidate = self._candidate()
        supported = candidate.supported_errors()
        uk = [] if supported else candidate.uk_errors()
        return supported, uk

    def _adjust_radio(self, delta: int) -> None:
        if self.radio_sel >= len(RADIO_ROWS):
            return
        row = RADIO_ROWS[self.radio_sel]
        values = self.radio_values
        if row == "frequency":
            values["frequency_hz"] = max(
                1_000_000,
                int(values["frequency_hz"]) + delta * 10_000,
            )
        elif row == "power":
            values["power_dbm"] = max(
                0,
                min(MAX_RADIO_POWER_DBM, int(values["power_dbm"]) + delta),
            )
        elif row == "bandwidth":
            values_list = list(SUPPORTED_BANDWIDTHS_KHZ)
            index = values_list.index(values["bandwidth_khz"]) if values["bandwidth_khz"] in values_list else 0
            values["bandwidth_khz"] = values_list[(index + delta) % len(values_list)]
        elif row == "spreading_factor":
            values["spreading_factor"] = 7 + (
                (int(values["spreading_factor"]) - 7 + delta) % 6
            )
        elif row == "coding_rate":
            rates = list(SUPPORTED_CODING_RATES)
            current = (values["coding_rate_num"], values["coding_rate_den"])
            index = rates.index(current) if current in rates else 0
            num, den = rates[(index + delta) % len(rates)]
            values["coding_rate_num"], values["coding_rate_den"] = num, den
        elif row == "sync_word":
            values["sync_word"] = (int(values["sync_word"]) + delta) % 256
        elif row == "crc":
            values["crc_on"] = 0 if values["crc_on"] else 1

    def _activate_radio_row(self) -> None:
        if self.radio_sel >= len(RADIO_ROWS):
            return
        row = RADIO_ROWS[self.radio_sel]
        if row == "apply":
            self._apply_radio()
        elif row == "defaults":
            self._reset_radio()
        elif row in ("bandwidth", "spreading_factor", "coding_rate", "crc"):
            self._adjust_radio(1)
        else:
            values = self.radio_values
            if row == "frequency":
                initial = f"{values['frequency_hz'] / 1_000_000:.3f}"
            elif row == "power":
                initial = str(values["power_dbm"])
            else:
                initial = f"0x{int(values['sync_word']):02x}"
            self.edit_field = row
            self.edit_buffer = initial

    def _reset_radio(self) -> None:
        self.radio_values = DEFAULT_RADIO.to_dict()
        self.edit_field = None
        self.edit_buffer = ""
        self._set_message("Radio form reset to defaults", "muted")

    def _apply_radio(self) -> None:
        if self.busy:
            self._set_message(f"Waiting for {self.pending_label}...", "warn")
            return
        supported, uk = self._radio_errors()
        if supported or uk:
            self._set_message("Fix radio errors before applying", "bad")
            return
        candidate = self._candidate()
        self._dispatch("SET_RADIO", lambda: self.station.set_radio(candidate))

    def _commit_edit(self) -> bool:
        field = self.edit_field
        if field is None:
            return True
        text = self.edit_buffer.strip()
        try:
            if field == "frequency":
                mhz = float(text)
                if not math.isfinite(mhz):
                    raise ValueError("not a number")
                value = int(round(mhz * 1_000_000))
                self.radio_values["frequency_hz"] = value
            elif field == "power":
                self.radio_values["power_dbm"] = int(text, 10)
            elif field == "sync_word":
                raw = text.lower()
                if raw.startswith("0x"):
                    raw = raw[2:]
                self.radio_values["sync_word"] = int(raw, 16)
            else:
                return True
        except ValueError:
            self._set_message(f"Invalid value for {RADIO_LABELS[field]}", "bad")
            return False
        self.edit_field = None
        self.edit_buffer = ""
        self._set_message(f"Updated {RADIO_LABELS[field]}", "muted")
        return True

    # ------------------------------------------------------------- export / mouse

    def _export_csv(self) -> None:
        path = self.csv_path
        if path is None:
            path = Path(f"flight_{datetime.now():%Y%m%d_%H%M%S}.csv")
        try:
            rows = self.station.export_csv(path)
        except Exception as exc:
            self._set_message(f"CSV export failed: {exc}", "bad")
            return
        self._set_message(f"Saved {rows} samples to {path}", "ok")

    def _handle_mouse(self) -> None:
        try:
            _, mx, my, _, bstate = curses.getmouse()
        except Exception:
            return
        clicked = (
            getattr(curses, "BUTTON1_CLICKED", 0)
            | getattr(curses, "BUTTON1_PRESSED", 0)
            | getattr(curses, "BUTTON1_RELEASED", 0)
        )
        if (bstate & clicked) == 0:
            return
        if my == 1:
            for x0, x1, index in self._tab_hits:
                if x0 <= mx <= x1:
                    self._select_tab(index)
                    return
        if self.tab == 0:
            for ay, ax0, ax1, action in self._action_hits:
                if ay == my and ax0 <= mx <= ax1:
                    if action in ("arm", "deploy_parachute", "deploy_fins"):
                        self._request_action(action)
                    else:
                        self._execute_action(action)
                    return
        if self.tab == 3:
            for ry, index in self._radio_hits:
                if ry == my:
                    if self.radio_sel == index:
                        self._activate_radio_row()
                    else:
                        self.radio_sel = index
                    return

    # ------------------------------------------------------------- key handling

    def handle_key(self, key: int) -> bool:
        """Handle one curses key. Returns False when the app should quit."""
        if key == -1:
            return True
        if self.last_size and self.last_size[0] > 0:
            rows, cols = self.last_size
            if cols < MIN_COLS or rows < MIN_ROWS:
                return key not in (ord("q"), ord("Q"))

        if self.modal is not None:
            kind = self.modal[0]
            if kind == "help":
                self.modal = None
                return True
            if kind == "confirm":
                if key in (ord("y"), ord("Y")):
                    action = self.modal[2]
                    self.modal = None
                    self._execute_action(action)
                elif key in (ord("n"), ord("N"), 27):
                    self.modal = None
                    self._set_message("Cancelled", "muted")
                return True

        if self.edit_field is not None:
            return self._handle_edit_key(key)

        if key in (ord("q"), ord("Q")):
            return False
        if key in (ord("?"), curses.KEY_F1):
            self.modal = ("help",)
            return True
        if key == curses.KEY_MOUSE:
            self._handle_mouse()
            return True
        if key == 9:  # Tab
            self._select_tab(self.tab + 1)
            return True
        if key == getattr(curses, "KEY_BTAB", -1):
            self._select_tab(self.tab - 1)
            return True
        if ord("1") <= key <= ord("6"):
            self._select_tab(key - ord("1"))
            return True
        if key == ord("e"):
            self._export_csv()
            return True
        if key == ord("x"):
            self._execute_action("ping")
            return True
        if key == ord("a"):
            self._request_action("arm")
            return True
        if key == ord("d"):
            self._request_action("disarm")
            return True
        if key == ord("p"):
            self._request_action("deploy_parachute")
            return True
        if key == ord("f"):
            self._request_action("deploy_fins")
            return True
        if self.tab == 3:
            self._handle_radio_key(key)
        elif self.tab == 4:
            if key in (curses.KEY_PPAGE, ord("[")):
                self.log_scroll += 1
            elif key in (curses.KEY_NPAGE, ord("]")):
                self.log_scroll = max(0, self.log_scroll - 1)
        elif self.tab == 5:
            if key in (ord("r"), ord("R"), 10, 13, curses.KEY_ENTER, 32):
                self._execute_action("debug")
        return True

    def _handle_edit_key(self, key: int) -> bool:
        if key in (10, 13, curses.KEY_ENTER):
            self._commit_edit()
        elif key == 27:  # Esc
            self.edit_field = None
            self.edit_buffer = ""
            self._set_message("Edit cancelled", "muted")
        elif key in (curses.KEY_BACKSPACE, 8, 127):
            self.edit_buffer = self.edit_buffer[:-1]
        elif key == 21:  # Ctrl-U
            self.edit_buffer = ""
        elif 32 <= key < 127 and len(self.edit_buffer) < 20:
            self.edit_buffer += chr(key)
        return True

    def _handle_radio_key(self, key: int) -> None:
        if key in (curses.KEY_UP, ord("k")):
            self.radio_sel = (self.radio_sel - 1) % len(RADIO_ROWS)
        elif key in (curses.KEY_DOWN, ord("j")):
            self.radio_sel = (self.radio_sel + 1) % len(RADIO_ROWS)
        elif key in (curses.KEY_LEFT, ord("h")):
            self._adjust_radio(-1)
        elif key in (curses.KEY_RIGHT, ord("l")):
            self._adjust_radio(1)
        elif key in (10, 13, curses.KEY_ENTER, 32):
            self._activate_radio_row()
        elif key == ord("s"):
            self._apply_radio()
        elif key == ord("r"):
            self._reset_radio()

    # ------------------------------------------------------------- rendering

    def render(self, term: Any, theme: Theme | None = None, glyphs: Glyphs | None = None) -> None:
        theme = theme or Theme()
        glyphs = glyphs or self.glyphs
        self.glyphs = glyphs
        term.erase()
        h, w = term.size()
        self.last_size = (h, w)
        self._tab_hits = []
        self._action_hits = []
        self._radio_hits = []

        if w < MIN_COLS or h < MIN_ROWS:
            self._render_too_small(term, theme, glyphs, w, h)
            return

        self._render_header(term, theme, glyphs, w)
        self._render_tabs(term, theme, w)
        top = 2
        content_h = h - 4
        if self.tab == 0:
            self._render_flight(term, theme, glyphs, top, 0, content_h, w)
        elif self.tab == 1:
            self._render_charts(term, theme, glyphs, top, 0, content_h, w)
        elif self.tab == 2:
            self._render_map(term, theme, glyphs, top, 0, content_h, w)
        elif self.tab == 3:
            self._render_radio(term, theme, glyphs, top, 0, content_h, w)
        elif self.tab == 4:
            self._render_logs(term, theme, glyphs, top, 0, content_h, w)
        else:
            self._render_debug(term, theme, glyphs, top, 0, content_h, w)
        self._render_message_bar(term, theme, glyphs, h - 2, w)
        self._render_footer(term, theme, glyphs, h - 1, w)
        if self.modal is not None:
            self._render_modal(term, theme, glyphs, h, w)

    def _render_too_small(self, term: Any, theme: Theme, glyphs: Glyphs, w: int, h: int) -> None:
        lines = [
            "ATRATUS AEROSPACE CANSAT - Ground Station",
            "",
            "Terminal too small",
            f"Need at least {MIN_COLS} x {MIN_ROWS}, current {w} x {h}",
            "Resize the window, or press q to quit.",
        ]
        top = max(0, (h - len(lines)) // 2)
        for offset, text in enumerate(lines):
            if offset >= h:
                break
            x = max(0, (w - len(text)) // 2)
            term.addstr(top + offset, x, text, theme.warn if offset == 2 else 0)

    def _render_header(self, term: Any, theme: Theme, glyphs: Glyphs, w: int) -> None:
        term.addstr(0, 0, " " * w, theme.header)
        brand = "ATRATUS AEROSPACE CANSAT"
        term.addstr(0, 1, brand, theme.header)
        x = 1 + len(brand) + 2
        status = self.status or {}
        link = status.get("link") or {}
        handshake = status.get("handshake") or {}
        link_state = link.get("state", "disconnected")
        if link_state == "connected":
            link_attr = theme.header_ok
            bullet = glyphs.bullet
        elif link_state == "handshaking":
            link_attr = theme.header_warn
            bullet = glyphs.hollow
        else:
            link_attr = theme.header_bad
            bullet = glyphs.hollow
        segments: list[tuple[str, int]] = [
            (f" {bullet} {link_state.upper()} ", link_attr),
            ("  ", theme.header),
        ]
        if handshake.get("state") == "ok":
            latency = handshake.get("latency_ms")
            text = "HS ok" + (f" {glyphs.dot} {latency:.0f} ms" if latency is not None else "")
            segments.append((text, theme.header))
        else:
            hs_state = handshake.get("state", "unknown")
            error = handshake.get("last_error")
            text = f"HS {hs_state}"
            if error:
                text += f" ({error})"
            segments.append((text, theme.header_warn))
        segments.append(("  ", theme.header))
        age = link.get("last_rx_age_s")
        segments.append(("RX " + (f"{age:.1f} s ago" if age is not None else glyphs.dash), theme.header))
        segments.append(("  ", theme.header))
        loss = link.get("loss_percent", 0.0)
        rx = link.get("telemetry_received", 0)
        lost = link.get("telemetry_lost", 0)
        segments.append((f"Loss {loss:.1f}% ({rx} rx / {lost} lost)", theme.header))
        segments.append(("  ", theme.header))
        rssi = link.get("rssi_dbm")
        snr = link.get("snr_db")
        if rssi is not None:
            signal = f"RSSI {rssi:.0f} dBm"
            if snr is not None:
                signal += f" {glyphs.dot} SNR {snr:.1f} dB"
        else:
            signal = f"RSSI {glyphs.dash}"
        segments.append((signal, theme.header))

        for text, attr in segments:
            if x + len(text) > w - 1:
                break
            term.addstr(0, x, text, attr)
            x += len(text)

        if self.csv_path is not None:
            csv_text = f"CSV: {self.csv_path.name}"
            rx = w - 1 - len(csv_text) - 1
            if rx > x + 1:
                term.addstr(0, rx, csv_text, theme.header)

    def _render_tabs(self, term: Any, theme: Theme, w: int) -> None:
        x = 1
        for index, name in enumerate(TABS):
            label = f" {index + 1} {name} "
            attr = theme.tab_active if index == self.tab else theme.tab_inactive
            if x + len(label) > w - 1:
                break
            term.addstr(1, x, label, attr)
            self._tab_hits.append((x, x + len(label) - 1, index))
            x += len(label) + 1
        right = "? Help"
        if x + 2 + len(right) < w:
            term.addstr(1, w - 1 - len(right), right, theme.muted)

    def _render_flight(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, height: int, width: int
    ) -> None:
        top_h = 6
        ctrl_w = min(56, max(42, width * 42 // 100))
        state_w = width - ctrl_w
        self._render_state_panel(term, theme, glyphs, top, left, top_h, state_w)
        self._render_control_panel(term, theme, glyphs, top, left + state_w, top_h, ctrl_w)

        inner_w = width - 2
        cols = 3 if inner_w >= 124 else 2
        rows = (len(READOUT_FIELDS) + cols - 1) // cols
        max_readout_h = max(3, height - top_h - 6)
        readout_h = min(rows + 2, max_readout_h)
        readout_top = top + top_h
        self._render_readouts(term, theme, glyphs, readout_top, left, readout_h, width)
        chart_top = readout_top + readout_h
        chart_h = top + height - chart_top
        if chart_h < 6:
            return
        recent = self.samples[-3600:]
        if width >= 132:
            left_w = width * 55 // 100
            self._render_chart_panel(
                term, theme, glyphs,
                chart_top, left, chart_h, left_w,
                "Altitude vs time", "GNSS MSL, m",
                [self._time_series(recent, "gps_alt_m", "gnss", "accent", "GNSS altitude")],
                x_suffix="s",
            )
            self._render_chart_panel(
                term, theme, glyphs,
                chart_top, left + left_w, chart_h, width - left_w,
                "Acceleration", "x / y / z, " + glyphs.unit_mps2,
                [
                    self._time_series(recent, "acc_x", "lsm6dsv", "accent", "x"),
                    self._time_series(recent, "acc_y", "lsm6dsv", "warn", "y"),
                    self._time_series(recent, "acc_z", "lsm6dsv", "ok", "z"),
                ],
                x_suffix="s",
            )
        else:
            self._render_chart_panel(
                term, theme, glyphs,
                chart_top, left, chart_h, width,
                "Altitude vs time", "GNSS MSL, m",
                [self._time_series(recent, "gps_alt_m", "gnss", "accent", "GNSS altitude")],
                x_suffix="s",
            )

    def _render_state_panel(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, h: int, w: int
    ) -> None:
        status = self.status or {}
        state = status.get("state") or {}
        latest = self.samples[-1] if self.samples else status.get("latest")
        phase: int | None = None
        if state.get("available"):
            phase = state.get("state")
        elif latest is not None:
            phase = latest.get("state")
        iy, ix, ih, iw = draw_panel(term, theme, glyphs, top, left, h, w, "Flight state")
        if ih < 1:
            return
        # Phase track.
        x = ix
        for index, name in enumerate(STATE_NAMES):
            label = f" {name} "
            active = phase is not None and int(phase) == index
            attr = theme.selected if active else theme.muted
            if x + len(label) > ix + iw:
                break
            term.addstr(iy, x, label, attr)
            x += len(label)
            if index < len(STATE_NAMES) - 1:
                sep = f" {glyphs.arrow} "
                if x + len(sep) >= ix + iw:
                    break
                term.addstr(iy, x, sep, theme.dim)
                x += len(sep)
        if ih < 2:
            return
        # Flags.
        flags = state.get("flags_detail") or {}
        if not flags and latest is not None:
            flags = latest.get("flags_detail") or {}
        flag_order = (
            ("armed", "ARMED", theme.warn),
            ("parachute_deployed", "PARACHUTE", theme.purple),
            ("fins_deployed", "FINS", theme.purple),
            ("gas_valid", "GAS VALID", theme.ok),
        )
        x = ix
        for key, name, on_attr in flag_order:
            on = bool(flags.get(key))
            marker = glyphs.bullet if on else glyphs.hollow
            text = f"{marker} {name} "
            if x + len(text) > ix + iw:
                break
            term.addstr(iy + 1, x, marker, on_attr if on else theme.dim)
            term.addstr(iy + 1, x + 1, f" {name} ", on_attr if on else theme.dim)
            x += len(text) + 1
        if ih < 3:
            return
        # Sensor validity dots.
        valid = (latest or {}).get("valid") or {}
        if not valid and state.get("valid"):
            valid = state.get("valid") or {}
        x = ix
        for key, short in SENSOR_SHORT.items():
            ok = bool(valid.get(key)) if valid else False
            marker = glyphs.bullet if ok else glyphs.hollow
            segment = marker + short
            if x + len(segment) + 1 > ix + iw:
                break
            term.addstr(iy + 2, x, marker, theme.ok if ok else theme.bad)
            term.addstr(iy + 2, x + 1, short, theme.muted)
            x += len(segment) + 1
        if ih < 4:
            return
        # Meta line.
        if latest is not None:
            meta = (
                f"t = {latest.get('t_ms', 0) / 1000.0:.1f} s {glyphs.dot} "
                f"sample #{latest.get('seq', glyphs.dash)} {glyphs.dot} "
                f"{latest.get('state_name', glyphs.dash)}"
            )
        else:
            meta = "waiting for telemetry..."
        _put(term, iy + 3, ix, meta, theme.muted, limit=iw)

    def _render_control_panel(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, h: int, w: int
    ) -> None:
        status = self.status or {}
        link = status.get("link") or {}
        flags = self._status_flags()
        connected = link.get("state") == "connected"
        armed = bool(flags.get("armed"))
        chute = bool(flags.get("parachute_deployed"))
        fins = bool(flags.get("fins_deployed"))
        busy = self.busy
        iy, ix, ih, iw = draw_panel(term, theme, glyphs, top, left, h, w, "Remote control")
        if ih < 1:
            return
        buttons = [
            ("A", "Arm", "arm", not busy and connected and not armed),
            ("D", "Disarm", "disarm", not busy and connected and armed),
            ("X", "Ping", "ping", not busy),
            ("P", "Parachute", "deploy_parachute", not busy and connected and armed and not chute),
            ("F", "Fins", "deploy_fins", not busy and connected and armed and not fins),
        ]
        row0 = buttons[:3]
        row1 = buttons[3:]
        x = ix
        for hotkey, label, action, enabled in row0:
            text = f"[{hotkey}] {label}"
            if x + len(text) > ix + iw:
                break
            attr = theme.accent if enabled else theme.dim
            term.addstr(iy, x, text, attr)
            self._action_hits.append((iy, x, x + len(text) - 1, action))
            x += len(text) + 2
        if ih >= 2:
            x = ix
            for hotkey, label, action, enabled in row1:
                text = f"[{hotkey}] {label}"
                if x + len(text) > ix + iw:
                    break
                attr = theme.accent if enabled else theme.dim
                term.addstr(iy + 1, x, text, attr)
                self._action_hits.append((iy + 1, x, x + len(text) - 1, action))
                x += len(text) + 2
        if ih >= 3:
            text, style = self.last_command
            if busy and self.pending_label:
                text, style = f"Sending {self.pending_label}...", "warn"
            _put(term, iy + 2, ix, text, theme.style(style), limit=iw)
        if ih >= 4:
            _put(
                term,
                iy + 3,
                ix,
                f"ACK-confirmed {glyphs.dot} deploy needs armed",
                theme.dim,
                limit=iw,
            )

    def _format_readouts(self, sample: dict[str, Any] | None, glyphs: Glyphs) -> list[str]:
        if sample is None:
            return ["-"] * len(READOUT_FIELDS)

        def num(key: str, default: float = 0.0) -> float:
            value = sample.get(key, default)
            try:
                return float(value)
            except (TypeError, ValueError):
                return default

        return [
            f"{num('gps_alt_m'):.1f} m",
            f"{num('pressure_hpa'):.2f} hPa",
            f"{num('temp_c'):.2f} {glyphs.unit_c}",
            f"{num('bme_pressure_hpa'):.2f} hPa",
            f"{num('bme_temp_c'):.2f} {glyphs.unit_c}",
            f"{num('rh_pct'):.1f} %RH",
            f"{num('gas_resistance_ohm'):,.0f} {glyphs.ohm}",
            f"{num('sht_temp_c'):.1f} {glyphs.unit_c} / {num('sht_rh_pct'):.0f} %",
            f"{num('acc_x'):.2f} {num('acc_y'):.2f} {num('acc_z'):.2f} {glyphs.unit_mps2}",
            f"{num('gyr_x'):.1f} {num('gyr_y'):.1f} {num('gyr_z'):.1f} {glyphs.unit_dps}",
            f"{num('mag_x_uT'):.1f} {num('mag_y_uT'):.1f} {num('mag_z_uT'):.1f} {glyphs.unit_ut}",
            f"{num('lat_deg'):.5f}, {num('lon_deg'):.5f}",
            f"{int(num('sats'))} sats",
            f"step {int(num('gas_heater_step'))} {glyphs.dot} {num('gas_heater_temp_c'):.0f} {glyphs.unit_c}",
        ]

    def _render_readouts(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, h: int, w: int
    ) -> None:
        status = self.status or {}
        link = status.get("link") or {}
        latest = self.samples[-1] if self.samples else status.get("latest")
        right = (
            f"{link.get('telemetry_received', 0)} pkt {glyphs.dot} "
            f"{link.get('events_received', 0)} evt {glyphs.dot} "
            f"{link.get('invalid_packets', 0)} bad"
        )
        iy, ix, ih, iw = draw_panel(
            term, theme, glyphs, top, left, h, w, "Latest telemetry", right=right
        )
        if ih < 1 or iw < 8:
            return
        cols = 3 if iw >= 124 else 2
        slot_w = max(8, iw // cols)
        values = self._format_readouts(latest, glyphs)
        valid = (latest or {}).get("valid") or {}
        for index, ((label, sensor), value) in enumerate(zip(READOUT_FIELDS, values)):
            row = index // cols
            col = index % cols
            if row >= ih:
                break
            x = ix + col * slot_w
            ok = bool(valid.get(sensor, True)) if latest is not None else False
            marker = glyphs.bullet if ok else glyphs.hollow
            attr_marker = theme.ok if ok else theme.bad
            attr_value = theme.bold if (latest is not None and ok) else theme.dim
            if x < ix + iw:
                term.addstr(iy + row, x, marker, attr_marker if latest is not None else theme.dim)
            label_text = f" {label:<14}"[: max(0, slot_w - 2)]
            term.addstr(iy + row, x + 1, label_text[: max(0, slot_w - 2)], theme.muted)
            value_x = x + 17
            remaining = min(x + slot_w, ix + iw) - value_x
            if remaining > 0:
                _put(term, iy + row, value_x, value, attr_value, limit=remaining)

    def _time_series(
        self,
        samples: Sequence[dict[str, Any]],
        key: str,
        valid_key: str,
        style: str,
        name: str,
    ) -> ChartSeries:
        points: list[tuple[float, float] | None] = []
        for sample in samples:
            valid = (sample.get("valid") or {}).get(valid_key, True)
            value = sample.get(key)
            try:
                x = float(sample.get("t_ms", 0)) / 1000.0
                y = float(value)
            except (TypeError, ValueError):
                points.append(None)
                continue
            if valid and math.isfinite(x) and math.isfinite(y):
                points.append((x, y))
            else:
                points.append(None)
        return ChartSeries(name, points, style, scatter=False)

    def _render_chart_panel(
        self,
        term: Any,
        theme: Theme,
        glyphs: Glyphs,
        top: int,
        left: int,
        h: int,
        w: int,
        title: str,
        right: str,
        series: Sequence[ChartSeries],
        x_suffix: str = "",
    ) -> None:
        draw_chart(term, theme, glyphs, top, left, h, w, title, series, x_suffix=x_suffix, right=right)

    def _render_charts(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, height: int, width: int
    ) -> None:
        recent = self.samples[-3600:]
        altitude = self._time_series(recent, "gps_alt_m", "gnss", "accent", "GNSS altitude")
        pressure = self._time_series(recent, "pressure_hpa", "bmp581", "ok", "Pressure")
        temp_alt_pts: list[tuple[float, float] | None] = []
        for sample in recent:
            valid = sample.get("valid") or {}
            if not (valid.get("bmp581", True) and valid.get("gnss", True)):
                continue
            try:
                temp_alt_pts.append(
                    (float(sample.get("temp_c")), float(sample.get("gps_alt_m")))
                )
            except (TypeError, ValueError):
                continue
        temp_alt = ChartSeries("T vs altitude", temp_alt_pts, "warn", scatter=True)
        accel = [
            self._time_series(recent, "acc_x", "lsm6dsv", "accent", "x"),
            self._time_series(recent, "acc_y", "lsm6dsv", "warn", "y"),
            self._time_series(recent, "acc_z", "lsm6dsv", "ok", "z"),
        ]
        panels = [
            ("Altitude vs time", "GNSS MSL, m", [altitude], "s"),
            ("Temperature vs altitude", "BMP581 T vs GNSS m", [temp_alt], ""),
            ("Pressure vs time", "hPa", [pressure], "s"),
            ("Acceleration", "x / y / z, " + glyphs.unit_mps2, accel, "s"),
        ]
        if height >= 18:
            half_h = height // 2
            half_w = width // 2
            boxes = [
                (top, left, half_h, half_w),
                (top, left + half_w, half_h, width - half_w),
                (top + half_h, left, height - half_h, half_w),
                (top + half_h, left + half_w, height - half_h, width - half_w),
            ]
        else:
            panel_h = max(6, height // 4)
            boxes = [
                (top + i * panel_h, left, panel_h, width)
                for i in range(4)
            ]
        for (title, right, series, suffix), (py, px, ph, pw) in zip(panels, boxes):
            if py + ph > top + height:
                ph = top + height - py
            if ph < 4:
                continue
            self._render_chart_panel(
                term, theme, glyphs, py, px, ph, pw, title, right, series, x_suffix=suffix
            )

    def _render_map(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, height: int, width: int
    ) -> None:
        iy, ix, ih, iw = draw_panel(term, theme, glyphs, top, left, height, width, "GNSS track")
        if ih < 3 or iw < 12:
            return
        points: list[tuple[float, float, float, int]] = []
        for sample in self.samples[-5000:]:
            valid = sample.get("valid") or {}
            if not valid.get("gnss", True):
                continue
            try:
                lat = float(sample.get("lat_deg"))
                lon = float(sample.get("lon_deg"))
                alt = float(sample.get("gps_alt_m", 0.0))
                sats = int(sample.get("sats", 0))
            except (TypeError, ValueError):
                continue
            if not (math.isfinite(lat) and math.isfinite(lon)):
                continue
            if lat == 0.0 and lon == 0.0:
                continue
            points.append((lat, lon, alt, sats))
        if not points:
            text = "Waiting for GNSS fix..."
            term.addstr(iy + ih // 2, ix + max(0, (iw - len(text)) // 2), text, theme.muted)
            return

        # Local east/north metres relative to the first fix.
        lat0, lon0 = points[0][0], points[0][1]
        east = [
            (lon - lon0) * 111_320.0 * math.cos(math.radians(lat0))
            for _, lon, _, _ in points
        ]
        north = [(lat - lat0) * 111_320.0 for lat, _, _, _ in points]
        last_lat, last_lon, last_alt, last_sats = points[-1]
        distance = math.hypot(east[-1], north[-1])
        stats = (
            f"{last_lat:.6f}, {last_lon:.6f} {glyphs.dot} {last_alt:.1f} m {glyphs.dot} "
            f"{last_sats} sats {glyphs.dot} {_fmt_distance(distance)} from start"
        )
        _put(term, iy, ix, stats, theme.accent, limit=iw)
        map_top = iy + 1
        map_h = ih - 2
        bottom_row = iy + ih - 1
        if map_h < 3:
            return

        min_e, max_e = min(east), max(east)
        min_n, max_n = min(north), max(north)
        span_e = max_e - min_e
        span_n = max_n - min_n
        if span_e < 100.0:
            center = (min_e + max_e) / 2.0
            min_e, max_e, span_e = center - 50.0, center + 50.0, 100.0
        if span_n < 100.0:
            center = (min_n + max_n) / 2.0
            min_n, max_n, span_n = center - 50.0, center + 50.0, 100.0
        pad_e = span_e * 0.15
        min_e -= pad_e
        max_e += pad_e
        span_e += 2.0 * pad_e
        pad_n = span_n * 0.15
        min_n -= pad_n
        max_n += pad_n
        span_n += 2.0 * pad_n

        if glyphs.unicode:
            canvas: Any = BrailleCanvas(iw, map_h)
            dw, dh = canvas.dw, canvas.dh
            scale = min((dw - 1) / span_e, (dh - 1) / span_n)
            ox = (dw - span_e * scale) / 2.0
            oy = (dh - span_n * scale) / 2.0

            def map_dot(east_m: float, north_m: float) -> tuple[int, int]:
                dx = round((east_m - min_e) * scale + ox)
                dy = round((dh - 1) - ((north_m - min_n) * scale + oy))
                return dx, dy

            prev: tuple[int, int] | None = None
            for east_m, north_m in zip(east, north):
                dx, dy = map_dot(east_m, north_m)
                if prev is not None:
                    canvas.line(prev[0], prev[1], dx, dy, "accent")
                else:
                    canvas.point(dx, dy, "accent", size=2)
                prev = (dx, dy)
            sx, sy = map_dot(east[0], north[0])
            canvas.fill_cell(sx, sy, "ok")
            nx, ny = map_dot(east[-1], north[-1])
            canvas.fill_cell(nx, ny, "warn")
            canvas.render(term, theme, map_top, ix)
        else:
            acanvas = AsciiCanvas(iw, map_h)
            scale = min((iw - 1) / span_e, ((map_h - 1) * 2.0) / span_n)
            ox = (iw - span_e * scale) / 2.0
            oy = ((map_h - 1) - span_n * scale / 2.0) / 2.0

            def map_cell(east_m: float, north_m: float) -> tuple[int, int]:
                cx = round((east_m - min_e) * scale + ox)
                cy = round((map_h - 1) - ((north_m - min_n) * scale / 2.0 + oy))
                return cx, cy

            prev_c: tuple[int, int] | None = None
            for east_m, north_m in zip(east, north):
                cx, cy = map_cell(east_m, north_m)
                if prev_c is not None:
                    acanvas.line(prev_c[0], prev_c[1], cx, cy, "accent", "*")
                else:
                    acanvas.point(cx, cy, "accent", "*")
                prev_c = (cx, cy)
            sx, sy = map_cell(east[0], north[0])
            acanvas.set_cell(sx, sy, "ok", "S")
            nx, ny = map_cell(east[-1], north[-1])
            acanvas.set_cell(nx, ny, "warn", "@")
            acanvas.render(term, theme, map_top, ix)

        target_m = span_e * 0.25
        bar_m = _nice_distance(target_m)
        if glyphs.unicode:
            bar_chars = max(1, min(iw // 2, int(round(bar_m * scale / 2.0))))
        else:
            bar_chars = max(1, min(iw // 2, int(round(bar_m * scale))))
        bar_text = f"|{'-' * bar_chars}| {_fmt_distance(bar_m)}"
        _put(term, bottom_row, ix, bar_text, theme.muted, limit=iw)
        arrow = f"{glyphs.up} N"
        if ix + iw - len(arrow) > ix + len(bar_text) + 1:
            term.addstr(bottom_row, ix + iw - len(arrow), arrow, theme.muted)
        span_text = f"span {_fmt_distance(span_e)} x {_fmt_distance(span_n)}"
        span_x = ix + (iw - len(span_text)) // 2
        if len(bar_text) + 2 < span_x and span_x + len(span_text) + 2 < ix + iw - len(arrow):
            term.addstr(bottom_row, span_x, span_text, theme.dim)

    def _radio_display(self, row: str) -> str:
        values = self.radio_values
        if row == "frequency":
            return f"{values['frequency_hz'] / 1_000_000:.3f} MHz"
        if row == "power":
            return f"{values['power_dbm']} dBm"
        if row == "bandwidth":
            return f"{values['bandwidth_khz']} kHz"
        if row == "spreading_factor":
            return f"SF{values['spreading_factor']}"
        if row == "coding_rate":
            return f"{values['coding_rate_num']}/{values['coding_rate_den']}"
        if row == "sync_word":
            return f"0x{int(values['sync_word']):02x}"
        if row == "crc":
            return "on" if values["crc_on"] else "off"
        return ""

    def _radio_summary_text(self, summary: dict[str, Any] | None, glyphs: Glyphs) -> str:
        if not summary or not summary.get("settings"):
            return "-"
        settings = summary["settings"]
        parts = [
            f"{settings['frequency_hz'] / 1_000_000:.3f} MHz",
            f"{settings['power_dbm']} dBm",
            f"{settings['bandwidth_khz']} kHz",
            f"SF{settings['spreading_factor']}",
            f"CR {settings['coding_rate_num']}/{settings['coding_rate_den']}",
            f"sync 0x{int(settings['sync_word']):02x}",
            "CRC " + ("on" if settings["crc_on"] else "off"),
        ]
        if summary.get("airtime_ms") is not None:
            parts.append(f"{summary['airtime_ms']:.1f} ms")
        if summary.get("duty_cycle_percent") is not None:
            parts.append(f"{summary['duty_cycle_percent']:.2f} % duty")
        parts.append("UK legal" if summary.get("uk_legal") else "NOT UK LEGAL")
        return f" {glyphs.dot} ".join(parts)

    def _render_radio(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, height: int, width: int
    ) -> None:
        left_w = max(52, width * 56 // 100)
        if width - left_w < 38:
            left_w = width - 38
        form_h = min(12, height)
        self._render_radio_form(term, theme, glyphs, top, left, form_h, left_w)
        notes_h = height - form_h
        if notes_h >= 4:
            self._render_radio_notes(term, theme, glyphs, top + form_h, left, notes_h, left_w)
        self._render_radio_preview(
            term, theme, glyphs, top, left + left_w, height, width - left_w
        )

    def _render_radio_form(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, h: int, w: int
    ) -> None:
        iy, ix, ih, iw = draw_panel(term, theme, glyphs, top, left, h, w, "Radio settings")
        row = iy
        for index, key in enumerate(RADIO_ROWS):
            if row >= iy + ih:
                break
            selected = index == self.radio_sel
            if key in ("apply", "defaults"):
                text = f" [ {RADIO_LABELS[key]} ]"
            else:
                label = RADIO_LABELS[key]
                if selected and self.edit_field == key:
                    value = f"{self.edit_buffer}{glyphs.cursor}"
                else:
                    value = self._radio_display(key)
                text = f" {label:<16} {value}"
            padded = text[:iw].ljust(iw)
            if selected and self.edit_field == key:
                term.addstr(row, ix, padded[:iw], theme.edit)
            elif selected:
                term.addstr(row, ix, padded[:iw], theme.selected)
            else:
                attr = theme.accent if key in ("apply", "defaults") else 0
                term.addstr(row, ix, text[:iw], attr)
            self._radio_hits.append((row, index))
            row += 1
            if key == "crc":
                row += 1

    def _render_radio_notes(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, h: int, w: int
    ) -> None:
        iy, ix, ih, iw = draw_panel(term, theme, glyphs, top, left, h, w, "Limits & keys")
        lines = [
            f"Frequency {UK_MIN_FREQUENCY_HZ / 1e6:.2f}-{UK_MAX_FREQUENCY_HZ / 1e6:.2f} MHz",
            f"Power <= {UK_MAX_POWER_DBM} dBm; <= {UK_LOW_POWER_DBM} dBm continuous",
            f"Duty <= {UK_MAX_DUTY_PERCENT:.0f}% at {TELEMETRY_PERIOD_MS / 1000:.0f} s period",
            f"BW {'/'.join(str(b) for b in SUPPORTED_BANDWIDTHS_KHZ)} kHz {glyphs.dot} SF 7-12 {glyphs.dot} CR 4/5-4/8",
            "",
            "Up/Down select field, Left/Right adjust",
            "Enter edits numbers or activates a button",
            "s apply, r defaults",
        ]
        for index, line in enumerate(lines):
            if index >= ih:
                break
            _put(term, iy + index, ix, line, theme.muted if line else 0, limit=iw)

    def _render_radio_preview(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, h: int, w: int
    ) -> None:
        iy, ix, ih, iw = draw_panel(term, theme, glyphs, top, left, h, w, "Preview & current")
        candidate = self._candidate()
        supported = candidate.supported_errors()
        uk = [] if supported else candidate.uk_errors()
        errors = supported + uk
        airtime = candidate.airtime_ms() if not supported else -1.0
        duty = candidate.duty_cycle_percent() if not supported else -1.0
        legal = not errors
        lines: list[tuple[str, str]] = [
            (
                f"{glyphs.bullet if legal else glyphs.hollow} {'UK LEGAL' if legal else 'NOT LEGAL'}",
                "ok" if legal else "bad",
            ),
            ("", "normal"),
            (
                f"Airtime (80 B)  {airtime:.1f} ms" if airtime >= 0 else f"Airtime (80 B)  {glyphs.dash}",
                "normal",
            ),
            (
                f"Duty @ 1 Hz     {duty:.2f} %" if duty >= 0 else f"Duty @ 1 Hz     {glyphs.dash}",
                "normal",
            ),
            ("", "normal"),
        ]
        if errors:
            for error in errors:
                for line in _wrap(f"! {error}", iw):
                    lines.append((line, "bad"))
        else:
            lines.append(("No radio errors.", "ok"))
        lines.append(("", "normal"))
        lines.append(("CanSat", "accent"))
        info = self.radio_info or {}
        for line in _wrap(self._radio_summary_text(info.get("cansat"), glyphs), iw):
            lines.append((line, "normal"))
        lines.append(("", "normal"))
        lines.append(("Receiver", "accent"))
        for line in _wrap(self._radio_summary_text(info.get("receiver"), glyphs), iw):
            lines.append((line, "normal"))
        lines.append(("", "normal"))
        lines.append(("Last result", "accent"))
        for line in _wrap(self.last_command[0], iw):
            lines.append((line, self.last_command[1]))
        for index, (line, style) in enumerate(lines):
            if index >= ih:
                break
            _put(term, iy + index, ix, line, theme.style(style), limit=iw)

    def _render_debug(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, height: int, width: int
    ) -> None:
        info = self.debug_info or {}
        latest = info.get("latest")
        right = f"{info.get('runs', 0)} runs"
        iy, ix, ih, iw = draw_panel(
            term, theme, glyphs, top, left, height, width, "Debug results", right=right
        )
        if ih < 1 or iw < 8:
            return
        if latest is None:
            _put(term, iy, ix, "No debug results yet.", theme.muted, limit=iw)
            if ih >= 2:
                _put(
                    term,
                    iy + 1,
                    ix,
                    "Press r to ping every chip and sensor.",
                    theme.muted,
                    limit=iw,
                )
            return

        all_ok = bool(latest.get("all_ok"))
        summary = (
            f"{glyphs.bullet if all_ok else glyphs.hollow} "
            f"{latest.get('ok_count', 0)}/{latest.get('total', 0)} devices OK"
        )
        _put(term, iy, ix, summary, theme.ok if all_ok else theme.bad, limit=iw)
        stamp = _time_of_day(latest.get("rx_time"))
        if len(summary) + len(stamp) + 2 < iw:
            term.addstr(iy, ix + iw - len(stamp), stamp, theme.muted)
        if ih < 2:
            return

        devices = latest.get("devices") or []
        cols = 2 if iw >= 36 else 1
        slot_w = max(12, iw // cols)
        for index, device in enumerate(devices):
            row = iy + 1 + index // cols
            col = index % cols
            if row >= iy + ih:
                break
            ok = bool(device.get("ok"))
            x = ix + col * slot_w
            tag = "[OK]" if ok else "[FAIL]"
            term.addstr(row, x, tag, theme.ok if ok else theme.bad)
            name = str(device.get("name", "?"))
            _put(term, row, x + len(tag) + 1, name, theme.bold if ok else theme.dim,
                 limit=slot_w - len(tag) - 1)
        if ih >= len(devices) // cols + 3:
            _put(
                term,
                iy + len(devices) // cols + 2,
                ix,
                f"t = {latest.get('t_ms', 0)} ms {glyphs.dot} press r to run again",
                theme.muted,
                limit=iw,
            )

    def _render_logs(
        self, term: Any, theme: Theme, glyphs: Glyphs, top: int, left: int, height: int, width: int
    ) -> None:
        events = list(reversed(self.events))
        commands = list(reversed(self.commands))
        max_offset = max(0, max(len(events), len(commands)) - 1)
        self.log_scroll = max(0, min(self.log_scroll, max_offset))
        events = events[self.log_scroll :]
        commands = commands[self.log_scroll :]
        if width >= 120:
            half = width // 2
            self._render_events_panel(term, theme, glyphs, top, left, height, half, events)
            self._render_commands_panel(
                term, theme, glyphs, top, left + half, height, width - half, commands
            )
        else:
            top_h = height // 2
            self._render_events_panel(term, theme, glyphs, top, left, top_h, width, events)
            self._render_commands_panel(
                term, theme, glyphs, top + top_h, left, height - top_h, width, commands
            )

    def _render_events_panel(
        self,
        term: Any,
        theme: Theme,
        glyphs: Glyphs,
        top: int,
        left: int,
        h: int,
        w: int,
        events: list[dict[str, Any]],
    ) -> None:
        right = f"{len(self.events)} events"
        if self.log_scroll:
            right += f" {glyphs.dot} -{self.log_scroll}"
        iy, ix, ih, iw = draw_panel(
            term, theme, glyphs, top, left, h, w, "Telemetry events", right=right
        )
        if not self.events:
            _put(term, iy, ix, "No telemetry events received.", theme.muted, limit=iw)
            return
        row = iy
        for event in events:
            if row + 1 >= iy + ih:
                break
            type_name = event.get("type_name", "?")
            device = event.get("device_name", "?")
            tag = f"{type_name} {glyphs.dot} {device}"
            attr = theme.bad if "FAILURE" in str(type_name) else theme.warn
            _put(term, row, ix, tag, attr, limit=iw)
            stamp = _time_of_day(event.get("rx_time"))
            if len(tag) + len(stamp) + 2 < iw:
                term.addstr(row, ix + iw - len(stamp), stamp, theme.muted)
            detail = (
                f"status={event.get('status')} detail={event.get('detail')} "
                f"t={event.get('t_ms')} ms"
            )
            _put(term, row + 1, ix, detail, theme.muted, limit=iw)
            row += 2

    def _render_commands_panel(
        self,
        term: Any,
        theme: Theme,
        glyphs: Glyphs,
        top: int,
        left: int,
        h: int,
        w: int,
        commands: list[dict[str, Any]],
    ) -> None:
        right = f"{len(self.commands)} commands"
        if self.log_scroll:
            right += f" {glyphs.dot} -{self.log_scroll}"
        iy, ix, ih, iw = draw_panel(
            term, theme, glyphs, top, left, h, w, "Command log", right=right
        )
        if not self.commands:
            _put(term, iy, ix, "No commands sent yet.", theme.muted, limit=iw)
            return
        row = iy
        for command in commands:
            if row + 1 >= iy + ih:
                break
            name = command.get("command", "?")
            seq = command.get("seq")
            tag = f"{name} #{seq}" if seq is not None else f"{name} (local)"
            ok = bool(command.get("ok"))
            completed = bool(command.get("completed"))
            if ok:
                status = "OK"
                attr = theme.ok
            elif not completed:
                status = "pending"
                attr = theme.warn
            else:
                status = command.get("result_name") or command.get("error") or "failed"
                attr = theme.bad
            _put(term, row, ix, tag, 0, limit=iw)
            if len(tag) + len(str(status)) + 2 < iw:
                term.addstr(row, ix + iw - len(str(status)), str(status), attr)
            bits: list[str] = []
            stamp = _time_of_day(command.get("sent_time"))
            if stamp != "-":
                bits.append(stamp)
            latency = command.get("latency_ms")
            if latency is not None:
                bits.append(f"{latency:.0f} ms")
            if command.get("error"):
                bits.append(str(command["error"]))
            detail = f" {glyphs.dot} ".join(bits)
            _put(term, row + 1, ix, detail, theme.muted, limit=iw)
            row += 2

    def _render_message_bar(
        self, term: Any, theme: Theme, glyphs: Glyphs, row: int, w: int
    ) -> None:
        term.addstr(row, 0, " " * w, 0)
        if self.edit_field is not None:
            label = RADIO_LABELS[self.edit_field]
            text = f" Editing {label}: {self.edit_buffer}{glyphs.cursor}   (Enter confirm, Esc cancel)"
            if self.message[1] == "bad":
                text += f"   ! {self.message[0]}"
            _put(term, row, 0, text, theme.edit, limit=w)
            return
        if self.busy and self.pending_label:
            text = f" Sending {self.pending_label}..."
            _put(term, row, 0, text, theme.warn, limit=w)
            return
        text, style = self.message
        _put(term, row, 0, f" {text}", theme.style(style), limit=w)

    def _render_footer(self, term: Any, theme: Theme, glyphs: Glyphs, row: int, w: int) -> None:
        if self.tab == 3:
            if self.edit_field is not None:
                hint = "Type value  Enter confirm  Esc cancel  Backspace delete"
            else:
                hint = (
                    f"{glyphs.up}/{glyphs.down} select  {glyphs.left}/{glyphs.right} adjust  "
                    "Enter edit/activate  s apply  r defaults  q quit  ? help"
                )
        elif self.tab == 4:
            hint = (
                "1-6 tabs  PgUp/PgDn scroll  e export  x ping  a arm  d disarm  "
                "p parachute  f fins  q quit  ? help"
            )
        elif self.tab == 5:
            hint = "1-6 tabs  r run debug ping  q quit  ? help"
        else:
            hint = (
                "1-6 tabs  a arm  d disarm  p parachute  f fins  x ping  "
                "e export  q quit  ? help"
            )
        term.addstr(row, 0, hint[: max(0, w - 1)], theme.muted)

    def _render_modal(self, term: Any, theme: Theme, glyphs: Glyphs, h: int, w: int) -> None:
        if not self.modal:
            return
        if self.modal[0] == "help":
            lines = [
                ("ATRATUS AEROSPACE GROUND STATION - HELP", "accent"),
                ("", "normal"),
                ("Tabs: 1 Flight  2 Charts  3 Map  4 Radio  5 Logs  6 Debug", "bold"),
                ("      Tab / Shift-Tab cycle; click tabs with the mouse", "muted"),
                ("", "normal"),
                ("Global: q quit   ? help   e export CSV   x ping handshake", "normal"),
                ("Flight: a arm   d disarm   p parachute   f fins", "normal"),
                ("Radio:  Up/Down select   Left/Right adjust", "normal"),
                ("        Enter edit a number or activate a button", "normal"),
                ("        s apply   r defaults", "normal"),
                ("Debug:  r (or Enter) ping every chip and sensor, show [OK]/[FAIL]", "normal"),
                ("Editing: type value, Enter confirm, Esc cancel, Backspace delete", "muted"),
                ("Logs:   PgUp / PgDn (or [ / ]) scroll", "normal"),
                ("", "normal"),
                ("Every command needs an ACK from the CanSat; deploy needs armed.", "muted"),
                ("", "normal"),
                ("Press any key to close", "muted"),
            ]
            title = "Help"
        else:
            message = str(self.modal[1])
            inner_w = max(30, min(62, w - 8))
            lines = [("", "normal")]
            for line in _wrap(message, inner_w - 2):
                lines.append((line, "normal"))
            lines.extend(
                [
                    ("", "normal"),
                    ("  [Y] Yes        [N] No  ", "accent"),
                ]
            )
            title = "Confirm"
        box_w = min(w - 4, max(len(text) for text, _ in lines) + 4)
        box_w = max(box_w, 34)
        box_h = len(lines) + 2
        box_y = max(0, (h - box_h) // 2)
        box_x = max(0, (w - box_w) // 2)
        iy, ix, ih, iw = draw_panel(term, theme, glyphs, box_y, box_x, box_h, box_w, title)
        for index, (line, style) in enumerate(lines):
            if index >= ih:
                break
            _put(term, iy + index, ix + 1, line, theme.style(style), limit=max(0, iw - 1))


# --------------------------------------------------------------------- runner


def run_tui(
    station: GroundStation,
    *,
    csv_path: str | Path | None = None,
) -> None:
    """Run the full-screen TUI until the user quits (or Ctrl-C)."""
    try:
        locale.setlocale(locale.LC_ALL, "")
    except locale.Error:
        pass
    stdscr = curses.initscr()
    curses.noecho()
    curses.cbreak()
    stdscr.keypad(True)
    try:
        curses.curs_set(0)
    except curses.error:
        pass
    unicode = terminal_supports_unicode()
    app = TuiApp(station, csv_path=csv_path, unicode=unicode)
    try:
        theme = make_theme(curses.has_colors())
        glyphs = Glyphs(unicode)
        term = CursesTerminal(stdscr)
        try:
            curses.mousemask(curses.ALL_MOUSE_EVENTS | curses.REPORT_MOUSE_POSITION)
        except curses.error:
            pass
        stdscr.timeout(100)
        running = True
        while running:
            app.poll()
            app.render(term, theme, glyphs)
            term.refresh()
            key = stdscr.getch()
            if key != -1:
                running = app.handle_key(key)
    except KeyboardInterrupt:
        pass
    finally:
        try:
            stdscr.keypad(False)
            curses.echo()
            curses.nocbreak()
            try:
                curses.curs_set(1)
            except curses.error:
                pass
            curses.endwin()
        except curses.error:
            pass
