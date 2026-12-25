#!/usr/bin/env python3
"""Recover a canonical CSV flight log from a raw-sector SD card image."""
from __future__ import annotations

import argparse
from pathlib import Path

SECTOR_SIZE = 512
CSV_START_LBA = 4096


def _is_erased(sector: bytes) -> bool:
    return all(byte == 0xFF for byte in sector) or all(byte == 0x00 for byte in sector)


def read_raw_csv(image: str | Path,
                 start_lba: int = CSV_START_LBA,
                 sector_size: int = SECTOR_SIZE,
                 max_blocks: int | None = None) -> str:
    """Read the CSV stream from raw sectors, stopping at the first erased sector."""
    if sector_size <= 0 or start_lba < 0 or (max_blocks is not None and max_blocks < 1):
        raise ValueError("invalid sector geometry or block limit")

    chunks: list[bytes] = []
    with Path(image).open("rb") as handle:
        handle.seek(start_lba * sector_size)
        blocks = 0
        while max_blocks is None or blocks < max_blocks:
            sector = handle.read(sector_size)
            if not sector:
                break
            if _is_erased(sector):
                break
            chunks.append(sector)
            blocks += 1
            if len(sector) < sector_size:
                break

    if not chunks:
        raise ValueError(f"no CSV log found at LBA {start_lba}")

    text = b"".join(chunks).decode("utf-8", errors="replace").replace("\x00", "")
    lines = [line for line in text.splitlines() if line.strip()]
    if not lines:
        raise ValueError(f"CSV log at LBA {start_lba} is empty")

    header = lines[0].strip()
    if "t_ms" not in header or "," not in header:
        raise ValueError(f"unexpected CSV header: {header[:60]!r}")
    return "\n".join(lines) + "\n"


def extract_csv(image: str | Path,
                out: str | Path,
                start_lba: int = CSV_START_LBA,
                sector_size: int = SECTOR_SIZE,
                max_blocks: int | None = None) -> Path:
    """Recover the CSV log from image and write it to out."""
    text = read_raw_csv(image, start_lba, sector_size, max_blocks)
    destination = Path(out)
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(text, encoding="utf-8")
    return destination


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("image", help="raw SD card image or block device")
    parser.add_argument("--out", required=True, help="output canonical CSV path")
    parser.add_argument("--start-lba", type=int, default=CSV_START_LBA)
    parser.add_argument("--sector-size", type=int, default=SECTOR_SIZE)
    parser.add_argument("--blocks", type=int, default=None,
                        help="maximum sectors to read (default: until erased sector)")
    args = parser.parse_args(argv)
    path = extract_csv(args.image, args.out, args.start_lba,
                       args.sector_size, args.blocks)
    print(f"wrote {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
