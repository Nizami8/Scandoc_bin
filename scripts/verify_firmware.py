#!/usr/bin/env python3
"""Verify the ESP8266 firmware artifacts in this repository.

For every part listed in ``manifest.json`` this script checks that the
referenced binary exists and that its SHA-1 matches the ``cs_sha1`` recorded
in the manifest. When esptool is available it also prints the parsed image
header for the bootloader and application segments, giving a quick end-to-end
sanity check of the flashable firmware package.

Usage:
    python3 scripts/verify_firmware.py [--manifest PATH] [--no-image-info]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

# Parts that carry an ESP8266 image header worth inspecting with esptool.
IMAGE_PARTS = {"boot", "fw"}


def sha1_of(path: Path) -> str:
    digest = hashlib.sha1()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 16), b""):
            digest.update(chunk)
    return digest.hexdigest()


def esptool_available() -> bool:
    try:
        subprocess.run(
            [sys.executable, "-m", "esptool", "version"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=True,
        )
        return True
    except (subprocess.CalledProcessError, FileNotFoundError):
        return False


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--manifest",
        default="manifest.json",
        help="Path to the firmware manifest (default: manifest.json).",
    )
    parser.add_argument(
        "--no-image-info",
        action="store_true",
        help="Skip esptool image inspection even when esptool is installed.",
    )
    args = parser.parse_args()

    # Keep our prints ordered relative to esptool subprocess output when stdout
    # is redirected to a pipe or log file (otherwise Python fully buffers it).
    try:
        sys.stdout.reconfigure(line_buffering=True)
    except AttributeError:
        pass

    manifest_path = Path(args.manifest)
    if not manifest_path.is_file():
        print(f"ERROR: manifest not found: {manifest_path}", file=sys.stderr)
        return 2

    manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    base_dir = manifest_path.resolve().parent
    chip = manifest.get("platform", "esp8266")

    print(f"Firmware   : {manifest.get('name')} v{manifest.get('version')}")
    print(f"Platform   : {chip}")
    print(f"Build ID   : {manifest.get('build_id')}")
    print("-" * 60)

    failures = 0
    checked = 0
    for name, part in sorted(manifest.get("parts", {}).items()):
        src = part.get("src")
        expected = part.get("cs_sha1")
        # Parts such as rf_cal_data are generated (fill) and have no source file.
        if not src or not expected:
            print(f"[skip] {name}: no source file / checksum in manifest")
            continue

        part_path = base_dir / src
        if not part_path.is_file():
            print(f"[FAIL] {name}: missing file {src}")
            failures += 1
            continue

        actual = sha1_of(part_path)
        checked += 1
        if actual == expected:
            print(f"[ok]   {name:8s} {src:12s} sha1={actual}")
        else:
            failures += 1
            print(f"[FAIL] {name:8s} {src:12s}")
            print(f"        expected {expected}")
            print(f"        actual   {actual}")

    print("-" * 60)
    if failures:
        print(f"Checksum verification FAILED: {failures} mismatch(es).")
        return 1
    print(f"Checksum verification OK: {checked} part(s) match the manifest.")

    if not args.no_image_info:
        if esptool_available():
            for name in sorted(IMAGE_PARTS):
                part = manifest.get("parts", {}).get(name)
                if not part or not part.get("src"):
                    continue
                src = base_dir / part["src"]
                print("-" * 60)
                print(f"esptool image-info: {name} ({part['src']})")
                subprocess.run(
                    [sys.executable, "-m", "esptool", "--chip", chip,
                     "image-info", str(src)],
                    check=False,
                )
        else:
            print("-" * 60)
            print("esptool not installed; skipping image inspection.")
            print("Install it with: python3 -m pip install --user esptool")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
