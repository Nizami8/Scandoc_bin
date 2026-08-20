#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Converter / verifier for ``Offset(h)``-style hex dump listings.

The dumps in this repository were produced by a Windows hex viewer (HxD-like)
and look like this::

    Offset(h) 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F

    00000000  E9 02 FF F0 40 07 10 40 00 00 10 40 58 07 00 00  й.яр@..@...@X...
    ...
    00000340  31 30 30 33 35 32 22 0A 7D                       100352".}

Notable properties handled here:

* UTF-8 BOM at the start of the file;
* CRLF line endings;
* an ASCII/CP1251 preview column that may contain multi-byte UTF-8 characters
  (so the hex area must be sliced by column, never by a greedy regex);
* a possibly truncated final line (fewer than 16 bytes, space padded);
* the file name itself may contain non-ASCII characters (e.g. ``Новая папка``).

Usage::

    python3 hexdump_convert.py decode  DUMP.txt  OUT.bin
    python3 hexdump_convert.py verify  DUMP.txt  REFERENCE.bin
    python3 hexdump_convert.py info    DUMP.txt
"""

from __future__ import annotations

import argparse
import hashlib
import sys
from pathlib import Path
from typing import Iterator, List, Tuple

BYTES_PER_LINE = 16
# "00000000" + two spaces -> hex area starts at column 10 and is
# 16 * 3 - 1 = 47 characters wide (bytes separated by a single space).
HEX_COL_START = 10
HEX_COL_WIDTH = BYTES_PER_LINE * 3 - 1
HEADER_PREFIX = "Offset(h)"


class HexDumpError(Exception):
    """Raised when a listing does not follow the expected layout."""


def _read_text(path: Path) -> str:
    raw = path.read_bytes()
    # utf-8-sig transparently strips the BOM when present.
    return raw.decode("utf-8-sig", errors="replace")


def iter_records(path: Path) -> Iterator[Tuple[int, bytes, int]]:
    """Yield ``(offset, data, line_number)`` for every data line of *path*."""
    text = _read_text(path)
    for lineno, raw_line in enumerate(text.split("\n"), start=1):
        line = raw_line.rstrip("\r\n")
        stripped = line.strip()
        if not stripped or stripped.startswith(HEADER_PREFIX):
            continue

        head = line[:8]
        try:
            offset = int(head, 16)
        except ValueError as exc:  # pragma: no cover - defensive
            raise HexDumpError(
                f"{path}: line {lineno}: cannot parse offset {head!r}"
            ) from exc

        hex_area = line[HEX_COL_START : HEX_COL_START + HEX_COL_WIDTH]
        chunks = hex_area.split()
        data = bytearray()
        for chunk in chunks:
            if len(chunk) != 2:
                raise HexDumpError(
                    f"{path}: line {lineno}: unexpected hex token {chunk!r}"
                )
            try:
                data.append(int(chunk, 16))
            except ValueError as exc:
                raise HexDumpError(
                    f"{path}: line {lineno}: invalid hex token {chunk!r}"
                ) from exc
        yield offset, bytes(data), lineno


def decode(path: Path) -> bytes:
    """Decode a hex dump listing into the exact byte sequence it describes.

    Offsets are honoured: gaps (should they ever appear) are reported as errors
    rather than silently zero-filled, so a successful decode means the listing
    is contiguous and complete.
    """
    out = bytearray()
    seen_any = False
    for offset, data, lineno in iter_records(path):
        seen_any = True
        if offset != len(out):
            raise HexDumpError(
                f"{path}: line {lineno}: offset 0x{offset:08X} does not follow "
                f"the previous data (expected 0x{len(out):08X})"
            )
        out.extend(data)
    if not seen_any:
        raise HexDumpError(f"{path}: no data lines found")
    return bytes(out)


def describe(path: Path) -> dict:
    lines = 0
    short_lines: List[Tuple[int, int]] = []
    total = 0
    for _offset, data, lineno in iter_records(path):
        lines += 1
        total += len(data)
        if len(data) != BYTES_PER_LINE:
            short_lines.append((lineno, len(data)))
    return {
        "path": str(path),
        "data_lines": lines,
        "decoded_size": total,
        "short_lines": short_lines,
    }


def compare(decoded: bytes, reference: bytes) -> List[str]:
    """Return a list of human readable differences (empty when identical)."""
    problems: List[str] = []
    if len(decoded) != len(reference):
        problems.append(
            f"size mismatch: dump decodes to {len(decoded)} bytes, "
            f"reference is {len(reference)} bytes"
        )
    limit = min(len(decoded), len(reference))
    diffs = [i for i in range(limit) if decoded[i] != reference[i]]
    if diffs:
        head = ", ".join(
            f"0x{i:08X}: dump=0x{decoded[i]:02X} ref=0x{reference[i]:02X}"
            for i in diffs[:8]
        )
        problems.append(f"{len(diffs)} differing byte(s); first: {head}")
    return problems


def sha1(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_decode = sub.add_parser("decode", help="dump listing -> binary file")
    p_decode.add_argument("dump")
    p_decode.add_argument("out")

    p_verify = sub.add_parser("verify", help="compare listing with a binary")
    p_verify.add_argument("dump")
    p_verify.add_argument("reference")

    p_info = sub.add_parser("info", help="print layout statistics of a listing")
    p_info.add_argument("dump")

    args = parser.parse_args(argv)

    if args.cmd == "decode":
        data = decode(Path(args.dump))
        Path(args.out).write_bytes(data)
        print(f"{args.dump} -> {args.out}: {len(data)} bytes, sha1={sha1(data)}")
        return 0

    if args.cmd == "verify":
        data = decode(Path(args.dump))
        ref = Path(args.reference).read_bytes()
        problems = compare(data, ref)
        if problems:
            print(f"MISMATCH {args.dump} vs {args.reference}:")
            for problem in problems:
                print(f"  - {problem}")
            return 1
        print(
            f"OK {args.dump} == {args.reference} "
            f"({len(data)} bytes, sha1={sha1(data)})"
        )
        return 0

    info = describe(Path(args.dump))
    print(f"path          : {info['path']}")
    print(f"data lines    : {info['data_lines']}")
    print(f"decoded size  : {info['decoded_size']} bytes")
    if info["short_lines"]:
        for lineno, size in info["short_lines"]:
            print(f"short line    : line {lineno} carries {size} byte(s)")
    else:
        print("short lines   : none")
    return 0


if __name__ == "__main__":
    sys.exit(main())
