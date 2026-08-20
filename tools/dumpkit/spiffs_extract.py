#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Minimal read-only SPIFFS reader for Mongoose OS filesystem images.

The reader implements just enough of the on-flash format to enumerate and
reassemble files.  Layout assumed (and verified against the image, see
``analyse``):

* logical page size 256 B, logical block size 4096 B -> 16 pages per block;
* one object-lookup page at the start of every block; it holds
  ``pages_per_block - 1`` little-endian ``u16`` object ids, one per data page
  of that block, and the SPIFFS magic word near the end of the page;
* every data page begins with a 5 byte header ``obj_id:u16, span_ix:u16,
  flags:u8`` followed by 251 payload bytes;
* an object *index* page has bit 15 of ``obj_id`` set (``0x8000``).  Its
  ``span_ix == 0`` variant is the object index *header*:
  ``page_header(5) + pad(3) + size:u32 + type:u8 + name[32] + pad + page_ix[]``
  where ``page_ix[]`` is a little-endian ``u16`` table of absolute page indices
  making up the file, ``0xFFFF`` terminating/unused.

Two independent reconstruction strategies are provided so results can be
cross-checked:

``index``  follow the object index pages (authoritative order/size);
``scan``   ignore index pages, sort every data page of the object by its
           ``span_ix`` (works even when index pages are damaged).

Usage::

    python3 spiffs_extract.py list    IMAGE.bin
    python3 spiffs_extract.py analyse IMAGE.bin
    python3 spiffs_extract.py extract IMAGE.bin OUTDIR [--strategy index|scan|both]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
import redact as redact_mod  # noqa: E402

PAGE_SIZE = 256
BLOCK_SIZE = 4096
OBJ_ID_SIZE = 2
PAGE_HDR_SIZE = 5
OBJ_NAME_LEN = 32
IX_FLAG = 0x8000
FREE_OBJ_ID = 0xFFFF
DELETED_OBJ_ID = 0x0000
UNDEFINED_LEN = 0xFFFFFFFF
SPIFFS_MAGIC_BASE = 0x20140529

SPIFFS_TYPE_NAMES = {1: "FILE", 2: "DIR", 3: "HARD_LINK", 4: "SOFT_LINK"}


@dataclass
class PageRef:
    page_ix: int
    offset: int
    obj_id: int
    span_ix: int
    flags: int


@dataclass
class SpiffsObject:
    obj_id: int
    name: str = ""
    raw_name: bytes = b""
    size: Optional[int] = None
    type_id: Optional[int] = None
    header_offset: Optional[int] = None
    index_pages: Dict[int, PageRef] = field(default_factory=dict)
    data_pages: Dict[int, PageRef] = field(default_factory=dict)
    page_table: List[int] = field(default_factory=list)
    notes: List[str] = field(default_factory=list)


class SpiffsImage:
    def __init__(
        self,
        data: bytes,
        page_size: int = PAGE_SIZE,
        block_size: int = BLOCK_SIZE,
        name_len: int = OBJ_NAME_LEN,
    ) -> None:
        self.data = data
        self.page_size = page_size
        self.block_size = block_size
        self.name_len = name_len
        self.pages_per_block = block_size // page_size
        self.block_count = len(data) // block_size
        self.lookup_pages = max(
            1,
            (self.pages_per_block * OBJ_ID_SIZE + page_size - 1) // page_size,
        )
        self.entries_per_block = self.pages_per_block - self.lookup_pages
        self.data_per_page = page_size - PAGE_HDR_SIZE
        self.objects: Dict[int, SpiffsObject] = {}
        self.lookup: List[List[int]] = []
        self.magics: List[Tuple[int, int, int]] = []
        self._parse()

    # ---------------------------------------------------------------- helpers
    def _u16(self, off: int) -> int:
        return int.from_bytes(self.data[off : off + 2], "little")

    def _u32(self, off: int) -> int:
        return int.from_bytes(self.data[off : off + 4], "little")

    def page_offset(self, page_ix: int) -> int:
        return page_ix * self.page_size

    # ----------------------------------------------------------------- parser
    def _parse(self) -> None:
        for bix in range(self.block_count):
            base = bix * self.block_size
            ids = [
                self._u16(base + i * OBJ_ID_SIZE)
                for i in range(self.entries_per_block)
            ]
            self.lookup.append(ids)
            lookup_end = base + self.lookup_pages * self.page_size
            self.magics.append(
                (
                    bix,
                    self._u16(lookup_end - 2 * OBJ_ID_SIZE),
                    self._u16(lookup_end - OBJ_ID_SIZE),
                )
            )
            for entry_ix, obj_id in enumerate(ids):
                if obj_id in (FREE_OBJ_ID, DELETED_OBJ_ID):
                    continue
                page_ix = (
                    bix * self.pages_per_block + self.lookup_pages + entry_ix
                )
                self._parse_page(page_ix, obj_id)

    def _parse_page(self, page_ix: int, lookup_obj_id: int) -> None:
        off = self.page_offset(page_ix)
        obj_id = self._u16(off)
        span_ix = self._u16(off + 2)
        flags = self.data[off + 4]
        ref = PageRef(page_ix, off, obj_id, span_ix, flags)

        base_id = obj_id & ~IX_FLAG
        obj = self.objects.setdefault(base_id, SpiffsObject(obj_id=base_id))
        if lookup_obj_id != obj_id:
            obj.notes.append(
                f"lookup entry 0x{lookup_obj_id:04X} != page header "
                f"0x{obj_id:04X} at page {page_ix} (0x{off:05X})"
            )

        if obj_id & IX_FLAG:
            obj.index_pages[span_ix] = ref
            if span_ix == 0:
                self._parse_ix_header(obj, off)
            self._parse_ix_table(obj, off, span_ix)
        else:
            obj.data_pages[span_ix] = ref

    def _parse_ix_header(self, obj: SpiffsObject, off: int) -> None:
        obj.header_offset = off
        # page header (5) + 3 bytes alignment padding -> size at +8
        raw_size = self._u32(off + 8)
        if raw_size == UNDEFINED_LEN:
            # SPIFFS_UNDEFINED_LEN: length not committed to the index header,
            # the real length is whatever the data pages carry.
            obj.size = None
            obj.notes.append(
                f"size field is 0x{UNDEFINED_LEN:08X} (SPIFFS_UNDEFINED_LEN) "
                f"at 0x{off + 8:05X}; length taken from the data pages"
            )
        else:
            obj.size = raw_size
        obj.type_id = self.data[off + 12]
        raw = self.data[off + 13 : off + 13 + self.name_len]
        obj.raw_name = raw
        obj.name = raw.split(b"\x00", 1)[0].decode("utf-8", errors="replace")

    def _ix_table_offset(self, span_ix: int) -> int:
        if span_ix == 0:
            # 5 hdr + 3 pad + 4 size + 1 type + name + pad to u16 boundary
            raw = PAGE_HDR_SIZE + 3 + 4 + 1 + self.name_len
            return raw + (raw % 2)
        return PAGE_HDR_SIZE + 3

    def _parse_ix_table(self, obj: SpiffsObject, off: int, span_ix: int) -> None:
        start = off + self._ix_table_offset(span_ix)
        end = off + self.page_size
        entries: List[int] = []
        pos = start
        while pos + 2 <= end:
            value = self._u16(pos)
            if value == FREE_OBJ_ID:
                break
            entries.append(value)
            pos += 2
        obj.page_table.append((span_ix, entries))  # type: ignore[arg-type]

    # ------------------------------------------------------------ public API
    def entries_per_ix_page(self, span_ix: int) -> int:
        return (self.page_size - self._ix_table_offset(span_ix)) // 2

    def ordered_page_table(self, obj: SpiffsObject) -> List[int]:
        table: List[int] = []
        for _span, entries in sorted(obj.page_table):  # type: ignore[misc]
            table.extend(entries)
        return table

    def read_by_index(self, obj: SpiffsObject) -> Tuple[bytes, List[str]]:
        problems: List[str] = []
        out = bytearray()
        for span, page_ix in enumerate(self.ordered_page_table(obj)):
            off = self.page_offset(page_ix)
            if off + self.page_size > len(self.data):
                problems.append(f"page {page_ix} outside image")
                break
            pid = self._u16(off)
            pspan = self._u16(off + 2)
            if pid != obj.obj_id or pspan != span:
                problems.append(
                    f"page {page_ix} (0x{off:05X}) header obj_id=0x{pid:04X} "
                    f"span={pspan}, expected obj_id=0x{obj.obj_id:04X} span={span}"
                )
            out.extend(self.data[off + PAGE_HDR_SIZE : off + self.page_size])
        if obj.size is not None:
            if len(out) < obj.size:
                problems.append(
                    f"only {len(out)} bytes recovered of {obj.size} declared"
                )
            out = out[: obj.size]
        return bytes(out), problems

    def read_by_scan(self, obj: SpiffsObject) -> Tuple[bytes, List[str]]:
        problems: List[str] = []
        out = bytearray()
        spans = sorted(obj.data_pages)
        for expected, span in enumerate(spans):
            if span != expected:
                problems.append(f"missing data page span_ix={expected}")
                break
            ref = obj.data_pages[span]
            out.extend(
                self.data[ref.offset + PAGE_HDR_SIZE : ref.offset + self.page_size]
            )
        if obj.size is not None:
            if len(out) < obj.size:
                problems.append(
                    f"only {len(out)} bytes recovered of {obj.size} declared"
                )
            out = out[: obj.size]
        return bytes(out), problems

    def files(self) -> List[SpiffsObject]:
        return [
            obj
            for _oid, obj in sorted(self.objects.items())
            if obj.header_offset is not None
        ]

    def summary(self) -> dict:
        expected_magic = (SPIFFS_MAGIC_BASE ^ self.page_size) & 0xFFFF
        magic_values = {m[1] for m in self.magics}
        return {
            "image_size": len(self.data),
            "page_size": self.page_size,
            "block_size": self.block_size,
            "pages_per_block": self.pages_per_block,
            "blocks": self.block_count,
            "lookup_pages_per_block": self.lookup_pages,
            "lut_entries_per_block": self.entries_per_block,
            "payload_bytes_per_page": self.data_per_page,
            "ix_header_table_entries": self.entries_per_ix_page(0),
            "ix_page_table_entries": self.entries_per_ix_page(1),
            "magic_word_at_block+0x%02X" % (self.page_size - 4): sorted(
                f"0x{v:04X}" for v in magic_values
            ),
            "magic_expected_page256": f"0x{expected_magic:04X}",
            "magic_uniform_across_blocks": len(magic_values) == 1,
            "word_at_block+0x%02X" % (self.page_size - 2): sorted(
                {f"0x{m[2]:04X}" for m in self.magics}
            ),
            "used_blocks": sum(
                1
                for ids in self.lookup
                if any(i not in (FREE_OBJ_ID,) for i in ids)
            ),
            "objects": len(self.objects),
        }


def is_probably_text(data: bytes) -> bool:
    if not data:
        return True
    if b"\x00" in data:
        return False
    printable = sum(
        1 for b in data if 0x20 <= b < 0x7F or b in (0x09, 0x0A, 0x0D)
    )
    return printable / len(data) > 0.95


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="cmd", required=True)

    for name in ("list", "analyse"):
        p = sub.add_parser(name)
        p.add_argument("image")
        p.add_argument("--json", action="store_true")

    p_extract = sub.add_parser("extract")
    p_extract.add_argument("image")
    p_extract.add_argument("outdir")
    p_extract.add_argument(
        "--strategy", choices=("index", "scan", "both"), default="both"
    )
    p_extract.add_argument(
        "--max-binary",
        type=int,
        default=0,
        help="bytes of a non-text file to keep (0 = skip binary files)",
    )
    p_extract.add_argument(
        "--redact",
        action="store_true",
        help="replace credential-looking JSON values with a placeholder",
    )
    p_extract.add_argument(
        "--max-text",
        type=int,
        default=0,
        help="truncate text files longer than this (0 = no limit)",
    )

    args = parser.parse_args(argv)
    image = SpiffsImage(Path(args.image).read_bytes())

    if args.cmd == "analyse":
        if args.json:
            json.dump(image.summary(), sys.stdout, indent=2)
            print()
        else:
            for key, value in image.summary().items():
                print(f"{key:<40} {value}")
        return 0

    rows = []
    for obj in image.files():
        by_index, prob_ix = image.read_by_index(obj)
        by_scan, prob_scan = image.read_by_scan(obj)
        rows.append(
            {
                "obj_id": obj.obj_id,
                "name": obj.name,
                "type": SPIFFS_TYPE_NAMES.get(obj.type_id, str(obj.type_id)),
                "declared_size": obj.size,
                "header_offset": obj.header_offset,
                "index_pages": sorted(obj.index_pages),
                "data_pages": len(obj.data_pages),
                "table_pages": len(image.ordered_page_table(obj)),
                "index_bytes": len(by_index),
                "scan_bytes": len(by_scan),
                "strategies_agree": by_index == by_scan,
                "sha1": hashlib.sha1(by_index).hexdigest(),
                "is_text": is_probably_text(by_index),
                "problems": prob_ix + prob_scan + obj.notes,
            }
        )

    if args.cmd == "list":
        if args.json:
            json.dump(rows, sys.stdout, indent=2, ensure_ascii=False)
            print()
            return 0
        print(
            f"{'obj_id':>7} {'name':<24}{'type':<6}{'size':>8}{'hdr@':>9}"
            f"{'pages':>7}  agree  sha1"
        )
        for row in rows:
            size = row["declared_size"]
            size_s = "undef" if size is None else str(size)
            print(
                f" 0x{row['obj_id']:04X} {row['name']:<24}{row['type']:<6}"
                f"{size_s:>8}"
                f" 0x{row['header_offset']:05X}{row['table_pages']:>7}"
                f"  {'yes' if row['strategies_agree'] else 'NO ':<5}"
                f"  {row['sha1'][:16]}"
            )
            for problem in row["problems"]:
                print(f"        ! {problem}")
        total = sum(r["index_bytes"] for r in rows)
        print(f"\n{len(rows)} file(s), {total} bytes recovered in total")
        return 0

    outdir = Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    written = []
    for obj in image.files():
        data, _problems = (
            image.read_by_index(obj)
            if args.strategy in ("index", "both")
            else image.read_by_scan(obj)
        )
        if args.strategy == "both":
            scan_data, _ = image.read_by_scan(obj)
            if scan_data != data:
                print(f"WARNING: strategies disagree for {obj.name}")
        safe = obj.name.lstrip("/").replace("..", "__") or f"obj_{obj.obj_id:04X}"
        target = outdir / safe
        target.parent.mkdir(parents=True, exist_ok=True)
        if not is_probably_text(data):
            if args.max_binary == 0:
                print(f"skipped (binary): {obj.name} ({len(data)} bytes)")
                continue
            data = data[: args.max_binary]
        elif args.max_text and len(data) > args.max_text:
            data = data[: args.max_text]
            print(f"truncated to {args.max_text} bytes: {obj.name}")
        if args.redact and is_probably_text(data):
            try:
                text = data.decode("utf-8")
            except UnicodeDecodeError:
                text = None
            if text is not None:
                new_text, findings = redact_mod.redact(text)
                for finding in findings:
                    state = "empty" if finding["empty"] else "REDACTED"
                    print(
                        f"  secret in {obj.name}: key={finding['key']!r} "
                        f"length={finding['value_length']} "
                        f"file_offset=0x{finding['byte_offset']:X} -> {state}"
                    )
                data = new_text.encode("utf-8")
        target.write_bytes(data)
        written.append((obj.name, len(data)))
        print(f"wrote {target} ({len(data)} bytes)")
    print(f"\n{len(written)} file(s) written to {outdir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
