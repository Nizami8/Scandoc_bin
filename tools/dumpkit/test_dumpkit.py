#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Self-tests for dumpkit, run against the dump files stored in this repo.

Everything asserted here is a fact about the bytes of the dumps, so a failure
means either a tool regression or a change of the input files.

Run::

    python3 tools/dumpkit/test_dumpkit.py            # verbose
    python3 -m unittest discover -s tools/dumpkit    # via unittest
"""

from __future__ import annotations

import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE))

import esp_image  # noqa: E402
import hexdump_convert  # noqa: E402
import redact  # noqa: E402
import spiffs_extract  # noqa: E402
import verify_manifest  # noqa: E402

MANIFEST = REPO / "manifest.json"
DUMP_PAIRS = [
    ("0x00000", "0x00000.bin", 2736),
    ("0x01000", "0x01000.bin", 4096),
    ("0x11000", "0x11000.bin", 600832),
    ("0xe0000", "0xe0000.bin", 131072),
]
SUBDIR = REPO / "Новая папка"


def sha1(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


class TestHexDumpConverter(unittest.TestCase):
    def test_synthetic_listing_roundtrip(self):
        """Covers the header line, the ASCII column and a truncated last line."""
        listing = (
            "\ufeffOffset(h) 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F\r\n"
            "\r\n"
            "00000000  41 42 43 44 45 46 47 48 49 4A 4B 4C 4D 4E 4F 50  "
            "ABCDEFGHIJKLMNOP\r\n"
            # An ASCII column full of hex-looking characters must not be parsed.
            "00000010  41 41 20 42 42 20 43 43 20 44 44 20 45 45 20 46  "
            "AA BB CC DD EE F\r\n"
            "00000020  FF 00 7F                                         "
            "\u044f..\r\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "d.txt"
            path.write_text(listing, encoding="utf-8")
            data = hexdump_convert.decode(path)
        self.assertEqual(len(data), 35)
        self.assertEqual(data[:16], b"ABCDEFGHIJKLMNOP")
        self.assertEqual(data[16:32], b"AA BB CC DD EE F")
        self.assertEqual(data[32:], b"\xff\x00\x7f")

    def test_non_contiguous_listing_is_rejected(self):
        listing = (
            "Offset(h) 00 01\r\n"
            "00000000  41 42                                            AB\r\n"
            "00000100  43 44                                            CD\r\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "d.txt"
            path.write_text(listing, encoding="utf-8")
            with self.assertRaises(hexdump_convert.HexDumpError):
                hexdump_convert.decode(path)

    def test_repo_listings_match_binaries(self):
        for listing, binary, size in DUMP_PAIRS:
            with self.subTest(listing=listing):
                decoded = hexdump_convert.decode(REPO / listing)
                self.assertEqual(len(decoded), size)
                self.assertEqual(
                    hexdump_convert.compare(
                        decoded, (REPO / binary).read_bytes()
                    ),
                    [],
                )

    def test_manifest_listing_matches_manifest_json(self):
        decoded = hexdump_convert.decode(REPO / "manifest")
        self.assertEqual(decoded, MANIFEST.read_bytes())

    def test_subdirectory_copies_are_byte_identical(self):
        for listing, _binary, _size in DUMP_PAIRS:
            with self.subTest(listing=listing):
                self.assertEqual(
                    (REPO / listing).read_bytes(),
                    (SUBDIR / f"{listing}.txt").read_bytes(),
                )
        self.assertEqual(
            (REPO / "manifest").read_bytes(),
            (SUBDIR / "manifest.txt").read_bytes(),
        )


class TestManifestIntegrity(unittest.TestCase):
    def test_all_parts_match_their_checksums(self):
        manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
        rows = verify_manifest.check_parts(REPO, manifest)
        self.assertEqual(len(rows), 5)
        for row in rows:
            with self.subTest(part=row["part"]):
                if row["src"]:
                    self.assertEqual(row["status"], "OK")
                else:
                    self.assertIn("fill", row["status"])

    def test_rf_cal_data_part_is_synthetic(self):
        manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
        part = manifest["parts"]["rf_cal_data"]
        self.assertEqual(part["fill"], 255)
        self.assertEqual(part["size"], 4096)
        self.assertNotIn("src", part)

    def test_boot_cfg_is_fully_erased(self):
        self.assertEqual(
            (REPO / "0x01000.bin").read_bytes(), b"\xff" * 4096
        )


class TestEspImage(unittest.TestCase):
    def test_firmware_is_v2_image_with_embedded_v1(self):
        data = (REPO / "0x11000.bin").read_bytes()
        headers = esp_image.parse_image(data)
        self.assertEqual(len(headers), 2)
        outer, inner = headers
        self.assertEqual(outer.magic, esp_image.ESP_MAGIC_V2)
        self.assertEqual(outer.entry, 0x40100004)
        self.assertEqual(len(outer.segments), 1)
        self.assertEqual(outer.segments[0].load_addr, 0)
        self.assertEqual(outer.segments[0].length, 0x8A000)
        self.assertEqual(outer.segments[0].file_offset, 0x10)

        self.assertEqual(inner.magic, esp_image.ESP_MAGIC_V1)
        self.assertEqual(inner.file_offset, 0x8A010)
        self.assertEqual(
            [(s.load_addr, s.length) for s in inner.segments],
            [(0x40100000, 29436), (0x3FFE8000, 2568), (0x3FFE8A10, 3520)],
        )
        self.assertEqual(inner.checksum_value, inner.checksum_calc)

    def test_bootloader_image_and_checksum(self):
        data = (REPO / "0x00000.bin").read_bytes()
        headers = esp_image.parse_image(data)
        self.assertEqual(len(headers), 1)
        hdr = headers[0]
        self.assertEqual(hdr.magic, esp_image.ESP_MAGIC_V1)
        self.assertEqual(hdr.seg_count, 2)
        self.assertEqual(hdr.entry, 0x40100740)
        self.assertEqual(hdr.checksum_value, hdr.checksum_calc)

    def test_known_strings_at_known_offsets(self):
        fw = (REPO / "0x11000.bin").read_bytes()
        boot = (REPO / "0x00000.bin").read_bytes()
        cases = [
            (fw, 0x0878B3, b"20180109-100352/master@cc06a123"),
            (fw, 0x087889, b"20180109100352"),
            (fw, 0x091D34, b"2.2.0-dev(e6d3ebb)"),
            (fw, 0x088B69, b"tcp.listener.port"),
            (fw, 0x088CC9, b"uart.baud_rate"),
            (fw, 0x0879EE, b"UART -> %d -> TCP %d %d"),
            (fw, 0x087A06, b"UART <- %d <- TCP %d %d"),
            (fw, 0x087A57, b"UART%d configured: %d fc %d/%d"),
            (fw, 0x0875E4, b"conf.json"),
            (boot, 0x00085E, b"rBoot v1.2.1 - richardaburton@gmail.com"),
        ]
        for data, offset, expected in cases:
            with self.subTest(offset=hex(offset)):
                self.assertEqual(data[offset : offset + len(expected)], expected)

    def test_no_automotive_protocol_strings_in_firmware(self):
        """The single 7E6 hit is Xtensa code, not an OBD CAN id."""
        data = (REPO / "0x11000.bin").read_bytes()
        result = esp_image.mine(data, 5)
        tokens = [row["token"] for row in result["automotive_obd"]]
        self.assertEqual(tokens, ["7E6"])
        offsets = result["automotive_obd"][0]["offsets"]
        self.assertEqual(offsets, [0x03BB7A])
        # Inside the irom0.text segment (file offset 0x10 .. 0x8A010).
        self.assertLess(0x10, offsets[0])
        self.assertLess(offsets[0], 0x8A010)
        # A genuine C string would be NUL terminated; this run is followed by
        # 0xFB and preceded by 0xC1, i.e. it is Xtensa instruction encoding.
        self.assertEqual(data[0x03BB7D], 0xFB)
        self.assertEqual(data[0x03BB77], 0xC1)

    def test_rboot_literal_pool_addresses(self):
        data = (REPO / "0x00000.bin").read_bytes()
        words = {
            off: int.from_bytes(data[off : off + 4], "little")
            for off in (0x98, 0xA0, 0xA4, 0xA8, 0xAC, 0xB0)
        }
        self.assertEqual(
            words,
            {
                0x98: 0x001000,
                0xA0: 0x011000,
                0xA4: 0x111000,
                0xA8: 0x0E0000,
                0xAC: 0x1E0000,
                0xB0: 0x020000,
            },
        )


class TestSpiffs(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image = spiffs_extract.SpiffsImage(
            (REPO / "0xe0000.bin").read_bytes()
        )

    def test_geometry_and_magic(self):
        summary = self.image.summary()
        self.assertEqual(summary["page_size"], 256)
        self.assertEqual(summary["block_size"], 4096)
        self.assertEqual(summary["blocks"], 32)
        self.assertEqual(summary["lookup_pages_per_block"], 1)
        self.assertEqual(summary["lut_entries_per_block"], 15)
        self.assertEqual(summary["payload_bytes_per_page"], 251)
        self.assertTrue(summary["magic_uniform_across_blocks"])
        self.assertEqual(
            summary["magic_word_at_block+0xFC"],
            [summary["magic_expected_page256"]],
        )

    def test_file_table(self):
        expected = {
            "index.html": 19220,
            "app.js": 45,
            "sys_init.js": None,
            "demo.js": 800,
            "conf_app_defaults.json": 1004,
            "conf_app_schema.json": 2475,
            "I2C.js": 2306,
            "index_ru.html": 19731,
            "conf_sys_schema.json": 3850,
            "conf_sys_defaults.json": 1423,
            "conflib.js": 5778,
            "index_de.html": 19302,
        }
        got = {obj.name: obj.size for obj in self.image.files()}
        self.assertEqual(got, expected)

    def test_both_strategies_agree_for_every_file(self):
        for obj in self.image.files():
            with self.subTest(name=obj.name):
                by_index, _ = self.image.read_by_index(obj)
                by_scan, _ = self.image.read_by_scan(obj)
                self.assertEqual(by_index, by_scan)
                if obj.size is not None:
                    self.assertEqual(len(by_index), obj.size)

    def test_no_saved_user_config_present(self):
        names = {obj.name for obj in self.image.files()}
        for name in ("conf.json", "conf0.json", "conf9.json"):
            self.assertNotIn(name, names)

    def test_recovered_config_values(self):
        by_name = {obj.name: obj for obj in self.image.files()}
        app, _ = self.image.read_by_index(by_name["conf_app_defaults.json"])
        app_cfg = json.loads(app)
        self.assertEqual(app_cfg["tcp"]["listener"]["port"], 8910)
        self.assertEqual(app_cfg["uart"]["uart_no"], 0)
        self.assertEqual(app_cfg["uart"]["baud_rate"], 115200)
        self.assertFalse(app_cfg["uart"]["rx_fc_ena"])
        self.assertFalse(app_cfg["uart"]["tx_fc_ena"])
        self.assertEqual(app_cfg["tcp"]["keepalive"], {"idle": 60, "interval": 10, "count": 6})

        sys_raw, _ = self.image.read_by_index(by_name["conf_sys_defaults.json"])
        sys_cfg = json.loads(sys_raw)
        self.assertTrue(sys_cfg["wifi"]["ap"]["enable"])
        self.assertFalse(sys_cfg["wifi"]["sta"]["enable"])
        self.assertEqual(sys_cfg["wifi"]["ap"]["ssid"], "SMARTJS_??????")
        self.assertEqual(sys_cfg["wifi"]["ap"]["ip"], "192.168.4.1")
        self.assertEqual(sys_cfg["http"]["listen_addr"], "80")

    def test_js_bytecode_files_are_binary(self):
        by_name = {obj.name: obj for obj in self.image.files()}
        for name in ("demo.js", "I2C.js"):
            data, _ = self.image.read_by_index(by_name[name])
            self.assertTrue(data.startswith(b"V\x07BCODE:"))
            self.assertFalse(spiffs_extract.is_probably_text(data))

    def test_scandoc_branding_in_web_ui(self):
        by_name = {obj.name: obj for obj in self.image.files()}
        data, _ = self.image.read_by_index(by_name["index.html"])
        self.assertIn(b"ScanDoc Compact", data)
        self.assertIn(b"Quantex GmbH 2016-2018", data)
        self.assertIn(b"scandoc_server", data)


class TestRedact(unittest.TestCase):
    def test_secret_values_are_replaced_but_metadata_kept(self):
        text = '{"ssid": "MyNet", "pass": "hunter22", "device_psk": ""}'
        new_text, findings = redact.redact(text)
        self.assertNotIn("hunter22", new_text)
        self.assertIn(redact.PLACEHOLDER, new_text)
        self.assertIn('"ssid": "MyNet"', new_text)
        keys = {f["key"]: f for f in findings}
        self.assertEqual(keys["pass"]["value_length"], 8)
        self.assertFalse(keys["pass"]["empty"])
        self.assertTrue(keys["device_psk"]["empty"])

    def test_extracted_tree_contains_no_secret_values(self):
        outdir = REPO / "docs" / "analysis" / "fs_extracted"
        if not outdir.is_dir():
            self.skipTest("extracted tree not generated yet")
        image = spiffs_extract.SpiffsImage(
            (REPO / "0xe0000.bin").read_bytes()
        )
        by_name = {obj.name: obj for obj in image.files()}
        raw, _ = image.read_by_index(by_name["conf_sys_defaults.json"])
        secret = json.loads(raw)["wifi"]["ap"]["pass"]
        self.assertTrue(secret)
        for path in outdir.rglob("*"):
            if path.is_file():
                blob = path.read_bytes()
                with self.subTest(path=path.name):
                    self.assertNotIn(secret.encode(), blob)


if __name__ == "__main__":
    unittest.main(verbosity=2)
