#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Integrity checker for a Mongoose OS / esptool flash dump set.

Checks performed:

1. every ``parts`` entry of ``manifest.json`` that has a ``src`` file is
   hashed and compared with its ``cs_sha1`` field;
2. sizes and flash addresses are reported as a layout table;
3. every ``Offset(h)`` hex-dump listing found next to the binaries is decoded
   and compared byte by byte with the corresponding binary;
4. identical listings (root copy vs. copy in a sub-directory) are grouped so
   duplicates are visible.

Usage::

    python3 verify_manifest.py [--root REPO_ROOT] [--json]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path
from typing import Dict, List

try:
    from hexdump_convert import HexDumpError, decode
except ImportError:  # executed as a module from elsewhere
    from .hexdump_convert import HexDumpError, decode  # type: ignore


def sha1_file(path: Path) -> str:
    h = hashlib.sha1()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def check_parts(root: Path, manifest: dict) -> List[dict]:
    rows: List[dict] = []
    for name, part in sorted(
        manifest.get("parts", {}).items(), key=lambda kv: kv[1].get("addr", 0)
    ):
        row = {
            "part": name,
            "addr": part.get("addr"),
            "src": part.get("src"),
            "expected_sha1": part.get("cs_sha1"),
            "fill": part.get("fill"),
            "size": part.get("size"),
            "status": "n/a",
        }
        src = part.get("src")
        if src:
            path = root / src
            if not path.is_file():
                row["status"] = "missing file"
            else:
                row["size"] = path.stat().st_size
                row["actual_sha1"] = sha1_file(path)
                if row["expected_sha1"] is None:
                    row["status"] = "no checksum in manifest"
                elif row["actual_sha1"] == row["expected_sha1"]:
                    row["status"] = "OK"
                else:
                    row["status"] = "SHA1 MISMATCH"
        elif part.get("fill") is not None:
            row["status"] = f"synthetic fill 0x{part['fill']:02X}"
        rows.append(row)
    return rows


def find_listings(root: Path) -> Dict[str, List[Path]]:
    """Map ``binary name -> [hex dump listings]`` using file stems."""
    mapping: Dict[str, List[Path]] = {}
    for path in sorted(root.rglob("*")):
        if not path.is_file() or ".git" in path.parts:
            continue
        if path.suffix == ".bin":
            continue
        stem = path.name[:-4] if path.suffix == ".txt" else path.name
        candidate = root / f"{stem}.bin"
        if candidate.is_file():
            mapping.setdefault(stem, []).append(path)
        elif stem == "manifest" and (root / "manifest.json").is_file():
            mapping.setdefault("manifest", []).append(path)
    # Drop the binaries' own names from the listing lists.
    for stem, paths in mapping.items():
        mapping[stem] = [p for p in paths if p.suffix != ".json"]
    return mapping


def check_listings(root: Path, mapping: Dict[str, List[Path]]) -> List[dict]:
    rows: List[dict] = []
    for stem, paths in sorted(mapping.items()):
        reference_path = root / f"{stem}.bin"
        if not reference_path.is_file():
            reference_path = root / "manifest.json"
        reference = reference_path.read_bytes()
        digests: Dict[str, List[str]] = {}
        for path in paths:
            row = {
                "listing": str(path.relative_to(root)),
                "reference": str(reference_path.relative_to(root)),
            }
            try:
                data = decode(path)
            except HexDumpError as exc:
                row["status"] = f"DECODE ERROR: {exc}"
                rows.append(row)
                continue
            row["decoded_size"] = len(data)
            row["decoded_sha1"] = hashlib.sha1(data).hexdigest()
            row["listing_sha1"] = sha1_file(path)
            row["status"] = "OK" if data == reference else "CONTENT MISMATCH"
            digests.setdefault(row["listing_sha1"], []).append(row["listing"])
            rows.append(row)
        for digest, members in digests.items():
            if len(members) > 1:
                rows.append(
                    {
                        "listing": " == ".join(members),
                        "reference": "-",
                        "status": f"byte-identical listings (sha1={digest})",
                    }
                )
    return rows


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--root",
        default=".",
        help="directory holding manifest.json and the dump files",
    )
    parser.add_argument("--json", action="store_true", help="machine readable output")
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    manifest = json.loads((root / "manifest.json").read_text(encoding="utf-8"))

    parts = check_parts(root, manifest)
    listings = check_listings(root, find_listings(root))

    failures = [r for r in parts + listings if "MISMATCH" in str(r.get("status"))]
    failures += [r for r in listings if "ERROR" in str(r.get("status"))]

    if args.json:
        json.dump(
            {"manifest": manifest, "parts": parts, "listings": listings},
            sys.stdout,
            indent=2,
            ensure_ascii=False,
        )
        print()
        return 1 if failures else 0

    print(f"manifest: name={manifest.get('name')} platform={manifest.get('platform')}")
    print(f"          build_id={manifest.get('build_id')}")
    print(f"          build_timestamp={manifest.get('build_timestamp')}")
    print(f"          version={manifest.get('version')}")
    print()
    print("flash parts")
    print(f"{'part':<12}{'addr':>10}{'size':>10}  {'src':<14}{'status'}")
    for row in parts:
        addr = "-" if row["addr"] is None else f"0x{row['addr']:06X}"
        size = "-" if row["size"] is None else str(row["size"])
        print(
            f"{row['part']:<12}{addr:>10}{size:>10}  "
            f"{str(row['src'] or '-'):<14}{row['status']}"
        )
    print()
    print("hex dump listings")
    for row in listings:
        size = row.get("decoded_size")
        size_s = f"{size} B" if size is not None else ""
        print(f"  {row['listing']:<28} {size_s:>10}  {row['status']}")
    print()
    print("RESULT:", "FAIL" if failures else "all checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    sys.exit(main())
