#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""ESP8266 firmware image analyser: headers, segments, strings, string mining.

Supported container formats
---------------------------
``0xE9`` (ESP8266 v1 / "ROM loader" image)
    ``magic:u8=0xE9, seg_count:u8, flash_mode:u8, flash_size_freq:u8,
    entry:u32`` followed by ``seg_count`` segments
    (``load_addr:u32, length:u32, data[length]``), then a padding-and-checksum
    byte.

``0xEA`` (ESP8266 v2 image, produced by esptool ``--version 2``)
    ``magic:u8=0xEA, seg_count:u8, flash_mode:u8, flash_size_freq:u8,
    entry:u32`` followed by exactly one flash-mapped segment (``irom0.text``)
    and then a complete embedded ``0xE9`` image holding the IRAM/DRAM
    segments.

Commands::

    python3 esp_image.py header  IMAGE.bin [--base 0x11000]
    python3 esp_image.py strings IMAGE.bin [--min 4] [--base 0x11000]
    python3 esp_image.py mine    IMAGE.bin [--base 0x11000]

``--base`` is the flash address at which the image is stored; it is only used
to annotate output with flash addresses (file offset + base) and with the
memory-mapped address ``0x40200000 + flash_offset`` for flash-resident data.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Tuple

ESP_MAGIC_V1 = 0xE9
ESP_MAGIC_V2 = 0xEA
FLASH_MMAP_BASE = 0x40200000

FLASH_MODE = {0: "QIO", 1: "QOUT", 2: "DIO", 3: "DOUT"}
FLASH_FREQ = {0: "40 MHz", 1: "26 MHz", 2: "20 MHz", 0xF: "80 MHz"}
FLASH_SIZE = {
    0: "512 KiB",
    1: "256 KiB",
    2: "1 MiB",
    3: "2 MiB",
    4: "4 MiB",
    5: "2 MiB-c1",
    6: "4 MiB-c1",
    8: "8 MiB",
    9: "16 MiB",
}


@dataclass
class Segment:
    index: int
    load_addr: int
    length: int
    file_offset: int
    kind: str = "ram"


@dataclass
class ImageHeader:
    file_offset: int
    magic: int
    seg_count: int
    flash_mode: int
    flash_size_freq: int
    entry: int
    segments: List[Segment] = field(default_factory=list)
    checksum_offset: Optional[int] = None
    checksum_value: Optional[int] = None
    checksum_calc: Optional[int] = None

    @property
    def flash_mode_name(self) -> str:
        return FLASH_MODE.get(self.flash_mode, f"0x{self.flash_mode:02X}")

    @property
    def flash_size_name(self) -> str:
        return FLASH_SIZE.get(self.flash_size_freq >> 4, f"0x{self.flash_size_freq >> 4:X}")

    @property
    def flash_freq_name(self) -> str:
        return FLASH_FREQ.get(self.flash_size_freq & 0xF, f"0x{self.flash_size_freq & 0xF:X}")


def _u8(d: bytes, o: int) -> int:
    return d[o]


def _u32(d: bytes, o: int) -> int:
    return int.from_bytes(d[o : o + 4], "little")


def classify(load_addr: int) -> str:
    if load_addr == 0 or 0x40200000 <= load_addr < 0x40400000:
        return "flash (irom0.text)"
    if 0x40100000 <= load_addr < 0x40140000:
        return "iram1.text"
    if 0x3FFE8000 <= load_addr < 0x40000000:
        return "dram0.data"
    return "unknown"


def parse_image(data: bytes, offset: int = 0) -> List[ImageHeader]:
    """Parse one image (and any embedded image) starting at *offset*."""
    headers: List[ImageHeader] = []
    magic = _u8(data, offset)
    if magic not in (ESP_MAGIC_V1, ESP_MAGIC_V2):
        raise ValueError(
            f"offset 0x{offset:X}: magic 0x{magic:02X} is not 0xE9/0xEA"
        )
    hdr = ImageHeader(
        file_offset=offset,
        magic=magic,
        seg_count=_u8(data, offset + 1),
        flash_mode=_u8(data, offset + 2),
        flash_size_freq=_u8(data, offset + 3),
        entry=_u32(data, offset + 4),
    )
    pos = offset + 8
    seg_count = 1 if magic == ESP_MAGIC_V2 else hdr.seg_count
    checksum = 0xEF
    for i in range(seg_count):
        if pos + 8 > len(data):
            break
        load_addr = _u32(data, pos)
        length = _u32(data, pos + 4)
        pos += 8
        if pos + length > len(data):
            hdr.segments.append(
                Segment(i, load_addr, length, pos, "TRUNCATED " + classify(load_addr))
            )
            pos = len(data)
            break
        seg = Segment(i, load_addr, length, pos, classify(load_addr))
        hdr.segments.append(seg)
        if magic == ESP_MAGIC_V1:
            for b in data[pos : pos + length]:
                checksum ^= b
        pos += length
    if magic == ESP_MAGIC_V1:
        pad = 16 - (pos % 16)
        cs_off = pos + pad - 1
        if cs_off < len(data):
            hdr.checksum_offset = cs_off
            hdr.checksum_value = data[cs_off]
            hdr.checksum_calc = checksum & 0xFF
        pos = cs_off + 1
    headers.append(hdr)

    if magic == ESP_MAGIC_V2 and pos < len(data) and _u8(data, pos) == ESP_MAGIC_V1:
        headers.extend(parse_image(data, pos))
    return headers


# ----------------------------------------------------------------- strings
PRINTABLE = bytes(range(0x20, 0x7F)) + b"\t"


def iter_strings(data: bytes, min_len: int = 4) -> Iterable[Tuple[int, str]]:
    run_start = -1
    run: List[int] = []
    table = set(PRINTABLE)
    for i, b in enumerate(data):
        if b in table:
            if run_start < 0:
                run_start = i
            run.append(b)
        else:
            if len(run) >= min_len:
                yield run_start, bytes(run).decode("ascii")
            run_start = -1
            run = []
    if len(run) >= min_len:
        yield run_start, bytes(run).decode("ascii")


# -------------------------------------------------------------- mining rules
CATEGORIES: List[Tuple[str, List[str]]] = [
    (
        "version_build",
        [
            r"\bmongoose[- ]?(os|iot)\b",
            r"\bsmart\.?js\b",
            r"\bSDK\b",
            r"\bESP8266_NONOS_SDK\b",
            r"\bv?\d+\.\d+\.\d+(\.\d+)?\b",
            r"\b20\d{6}-\d{6}\b",
            r"master@[0-9a-f]{6,}",
            r"\bfw_(id|version|timestamp)\b",
            r"\barch\b",
            r"cesanta",
            r"\bv7\b|V7BCODE",
            r"__DATE__|__TIME__",
        ],
    ),
    (
        "tcpuart_config",
        [
            r"\btcp\.[a-z_.]+",
            r"\buart\.[a-z_.]+",
            r"\bbaud_rate\b",
            r"\brx_fc_ena\b|\btx_fc_ena\b|swap_rxcts_txrts",
            r"\bkeepalive\b",
            r"\blistener\b",
            r"rx_buf_size|tx_buf_size|rx_fifo|tx_fifo|rx_linger",
            r"status_interval_ms|rexmit",
            r"\bmisc\.beeper[a-z_.]*",
        ],
    ),
    (
        "wifi",
        [
            r"\bwifi\.[a-z_.]+",
            r"SMARTJS_",
            r"\bssid\b|\bpass\b|\bpsk\b",
            r"\bdhcp\b|\bnetmask\b|\bgw\b",
            r"192\.168\.\d+\.\d+",
            r"\bstation\b|\bsoftap\b|\bSTA\b",
        ],
    ),
    (
        "http_rpc_cloud",
        [
            r"https?://[^\s\"']+",
            r"//api\.[a-z0-9.-]+",
            r"\bclubby\b|\bmqtt\b|\bMQTT\b",
            r"\bwebdav\b|\bWebDAV\b",
            r"\b(GET|POST|PUT|DELETE|PROPFIND|MKCOL|MOVE|OPTIONS)\b",
            r"\bContent-Type\b|\bContent-Length\b|Transfer-Encoding",
            r"\b/rpc\b|\bRPC\b|\.rpc\b",
            r"\bSys\.[A-Za-z_.]+",
            r"\bDebug\.[A-Za-z_.]+",
            r"\bConfig\.[A-Za-z_.]+",
            r"websocket|Sec-WebSocket",
        ],
    ),
    (
        "ota_update",
        [
            r"\bupdate\.[a-z_.]+",
            r"manifest\.json",
            r"\bOTA\b|\bota\b",
            r"\brboot\b|\bboot_cfg\b|\bfw_slot\b|\bslot\b",
            r"\bzip\b|\.zip\b",
            r"Booting rom",
        ],
    ),
    (
        "mdns_hostname",
        [
            r"\bmdns\b|\bMDNS\b|_tcp\b|_udp\b|\.local\b",
            r"\bhostname\b|\bdhcp_hostname\b",
            r"\bdns\b",
        ],
    ),
    (
        "filesystem",
        [
            r"\bspiffs\b|SPIFFS",
            r"conf\d?\.json|conf_[a-z_]+\.json|sys_config",
            r"\.js\b|\.html\b|\.json\b",
        ],
    ),
    (
        "automotive_obd",
        [
            r"\bAT[A-Z]{1,3}\d*\b",
            r"\bATZ\b|\bATSP\b|\bATE\d\b|\bATL\d\b|\bATH\d\b|\bATS\d\b",
            r"\bSTP[A-Z]*\b|\bELM32\d\b",
            r"\bOBD\b|\bOBD-?II\b",
            r"\bCAN\b|\bCAN-?BUS\b|\bJ1850\b|\bJ1939\b|\bJ2534\b",
            r"\bISO9141\b|\bISO14230\b|\bISO15765\b|\bKWP\b|\bKWP2000\b",
            r"\b7E[0-9A-F]\b|\b7DF\b|\b7E8\b",
            r"\bVIN\b|\bDTC\b|\bPID\b",
            r"\bK-?line\b|\bL-?line\b",
        ],
    ),
]


def mine(data: bytes, min_len: int = 4) -> Dict[str, List[dict]]:
    compiled = [
        (name, [re.compile(p) for p in pats]) for name, pats in CATEGORIES
    ]
    found: Dict[str, Dict[str, List[int]]] = {name: {} for name, _ in compiled}
    for offset, text in iter_strings(data, min_len):
        for name, patterns in compiled:
            for pattern in patterns:
                for match in pattern.finditer(text):
                    token = match.group(0)
                    if len(token) < 3:
                        continue
                    entry = found[name].setdefault(token, [])
                    if len(entry) < 8:
                        entry.append(offset + match.start())
                    break
    result: Dict[str, List[dict]] = {}
    for name, tokens in found.items():
        result[name] = [
            {"token": token, "offsets": offsets, "count": len(offsets)}
            for token, offsets in sorted(tokens.items())
        ]
    return result


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="cmd", required=True)

    for name in ("header", "strings", "mine"):
        p = sub.add_parser(name)
        p.add_argument("image")
        p.add_argument(
            "--base",
            default="0",
            help="flash address of the image (e.g. 0x11000)",
        )
        p.add_argument("--json", action="store_true")
        if name != "header":
            p.add_argument("--min", type=int, default=4, dest="min_len")
        if name == "strings":
            p.add_argument("--grep", default=None, help="regex filter")

    args = parser.parse_args(argv)
    data = Path(args.image).read_bytes()
    base = int(args.base, 0)

    if args.cmd == "header":
        headers = parse_image(data)
        if args.json:
            json.dump(
                [
                    {
                        "file_offset": h.file_offset,
                        "magic": h.magic,
                        "seg_count": h.seg_count,
                        "entry": h.entry,
                        "flash_mode": h.flash_mode_name,
                        "flash_size": h.flash_size_name,
                        "flash_freq": h.flash_freq_name,
                        "checksum_offset": h.checksum_offset,
                        "checksum_value": h.checksum_value,
                        "checksum_calc": h.checksum_calc,
                        "segments": [vars(s) for s in h.segments],
                    }
                    for h in headers
                ],
                sys.stdout,
                indent=2,
            )
            print()
            return 0
        print(f"file        : {args.image} ({len(data)} bytes)")
        print(f"flash base  : 0x{base:05X}")
        for h in headers:
            print()
            print(
                f"image @ file 0x{h.file_offset:06X} "
                f"(flash 0x{base + h.file_offset:06X}) magic=0x{h.magic:02X} "
                f"{'v2' if h.magic == ESP_MAGIC_V2 else 'v1'}"
            )
            print(
                f"  seg_count field : {h.seg_count}   "
                f"flash_mode=0x{h.flash_mode:02X} ({h.flash_mode_name})  "
                f"size/freq=0x{h.flash_size_freq:02X} "
                f"({h.flash_size_name} @ {h.flash_freq_name})"
            )
            print(f"  entry point     : 0x{h.entry:08X}")
            for seg in h.segments:
                mm = ""
                if seg.kind.startswith("flash"):
                    mm = f" mmap~0x{FLASH_MMAP_BASE + base + seg.file_offset:08X}"
                print(
                    f"  seg{seg.index}: load=0x{seg.load_addr:08X} "
                    f"len={seg.length:<8} file@0x{seg.file_offset:06X} "
                    f"flash@0x{base + seg.file_offset:06X} [{seg.kind}]{mm}"
                )
            if h.checksum_offset is not None:
                ok = h.checksum_value == h.checksum_calc
                print(
                    f"  checksum        : file@0x{h.checksum_offset:06X} "
                    f"stored=0x{h.checksum_value:02X} "
                    f"computed=0x{h.checksum_calc:02X} "
                    f"{'OK' if ok else 'MISMATCH'}"
                )
        return 0

    if args.cmd == "strings":
        pattern = re.compile(args.grep) if args.grep else None
        count = 0
        for offset, text in iter_strings(data, args.min_len):
            if pattern and not pattern.search(text):
                continue
            count += 1
            print(f"0x{offset:06X}  flash:0x{base + offset:06X}  {text}")
        print(f"# {count} string(s)", file=sys.stderr)
        return 0

    result = mine(data, args.min_len)
    if args.json:
        json.dump(result, sys.stdout, indent=2, ensure_ascii=False)
        print()
        return 0
    for name, rows in result.items():
        print(f"=== {name} ({len(rows)} distinct) ===")
        for row in rows:
            offsets = ", ".join(f"0x{o:06X}" for o in row["offsets"])
            print(f"  {row['token']:<48} {offsets}")
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
