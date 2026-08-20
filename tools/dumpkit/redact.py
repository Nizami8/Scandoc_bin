#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Redaction helper: strips credential values out of recovered config files.

Values are never printed or stored; only the key name, the value length and
the byte offset inside the source file are reported, which is enough for a
write-up while keeping the secret itself out of the repository.

Usage::

    python3 redact.py FILE [FILE ...]            # in-place redaction
    python3 redact.py --report FILE [FILE ...]   # report only, no changes
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path
from typing import Dict, List, Tuple

PLACEHOLDER = "***REDACTED***"

SECRET_KEY_RE = re.compile(
    r"(pass|passwd|password|psk|secret|token|api[_-]?key|priv(ate)?[_-]?key)",
    re.IGNORECASE,
)

# "key": "value"  -- captures the JSON string value of a secret-looking key.
JSON_PAIR_RE = re.compile(
    r'("(?P<key>[A-Za-z0-9_.\-]+)"\s*:\s*")(?P<value>(?:[^"\\]|\\.)*)(")'
)


def scan(text: str) -> List[Dict[str, object]]:
    """Return metadata for every secret-looking, non-empty JSON string value."""
    findings: List[Dict[str, object]] = []
    for match in JSON_PAIR_RE.finditer(text):
        key = match.group("key")
        value = match.group("value")
        if not SECRET_KEY_RE.search(key):
            continue
        findings.append(
            {
                "key": key,
                "value_length": len(value),
                "empty": value == "",
                "byte_offset": len(text[: match.start("value")].encode("utf-8")),
            }
        )
    return findings


def redact(text: str) -> Tuple[str, List[Dict[str, object]]]:
    findings = scan(text)

    def repl(match: re.Match) -> str:
        key = match.group("key")
        value = match.group("value")
        if not SECRET_KEY_RE.search(key) or value == "":
            return match.group(0)
        return f"{match.group(1)}{PLACEHOLDER}{match.group(4)}"

    return JSON_PAIR_RE.sub(repl, text), findings


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("files", nargs="+")
    parser.add_argument(
        "--report", action="store_true", help="do not modify the files"
    )
    args = parser.parse_args(argv)

    changed = 0
    for name in args.files:
        path = Path(name)
        try:
            text = path.read_text(encoding="utf-8")
        except (UnicodeDecodeError, OSError):
            print(f"{path}: skipped (not UTF-8 text)")
            continue
        new_text, findings = redact(text)
        for finding in findings:
            state = "empty (nothing to redact)" if finding["empty"] else "REDACTED"
            print(
                f"{path}: key={finding['key']!r} "
                f"length={finding['value_length']} "
                f"offset=0x{finding['byte_offset']:X} -> {state}"
            )
        if not args.report and new_text != text:
            path.write_text(new_text, encoding="utf-8")
            changed += 1
    print(f"{changed} file(s) rewritten")
    return 0


if __name__ == "__main__":
    sys.exit(main())
