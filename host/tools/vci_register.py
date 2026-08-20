#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_register.py -- регистрация J2534 PassThruSupport.04.04 в реестре Windows.

Генерирует .reg-файл и (опционально) импортирует его через reg.exe.
Используется для установки host/j2534dll или host/j2534shim.
См. docs/host/build_and_usage.md.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path
from typing import Optional

REG_TEMPLATE = r"""Windows Registry Editor Version 5.00

; J2534 PassThruSupport.04.04 -- {vendor}
; Сгенерировано host/tools/vci_register.py

[HKEY_LOCAL_MACHINE\SOFTWARE\PassThruSupport.04.04\{vendor_key}]

[HKEY_LOCAL_MACHINE\SOFTWARE\PassThruSupport.04.04\{vendor_key}\{device_key}]
"Name"="{device_name}"
"FunctionLibrary"="{dll_path}"
"Vendor"="{vendor}"
"Version"="{version}"
"ProtocolsSupported"=dword:{protocols_hex}
"ConnectMediaSupported"=dword:00000003
"ConnectSpeedSupported"=dword:0000000F
"DeviceStatus"=dword:00000001
"""


def _vendor_key(vendor: str) -> str:
    return "".join(c if c.isalnum() else "_" for c in vendor)


def render_reg(vendor: str, device_name: str, dll_path: str, version: str = "1.0.0",
               protocols_hex: str = "0000007F") -> str:
    vendor_key = _vendor_key(vendor)
    device_key = _vendor_key(device_name)
    dll_esc = dll_path.replace("\\", "\\\\")
    return REG_TEMPLATE.format(
        vendor=vendor,
        vendor_key=vendor_key,
        device_key=device_key,
        device_name=device_name,
        dll_path=dll_esc,
        version=version,
        protocols_hex=protocols_hex,
    )


def write_template(path: Path) -> None:
    example = render_reg(
        vendor="VCI Project",
        device_name="VCI STM32F105",
        dll_path=r"C:\\VCI\\j2534dll.dll",
    )
    path.write_text(example, encoding="utf-16-le") if str(path).endswith(".reg") else path.write_text(example, encoding="utf-8")


def main(argv: Optional[list] = None) -> int:
    ap = argparse.ArgumentParser(description="Регистрация J2534 DLL в реестре Windows")
    ap.add_argument("--vendor", default="VCI Project")
    ap.add_argument("--device-name", default="VCI STM32F105")
    ap.add_argument("--dll", required=False, help="полный путь к j2534dll.dll / j2534shim.dll")
    ap.add_argument("--version", default="1.0.0")
    ap.add_argument("-o", "--output", help="записать .reg файл")
    ap.add_argument("--import", dest="do_import", action="store_true",
                    help="импортировать через reg import (только Windows)")
    ap.add_argument("--write-template", metavar="PATH",
                    help="записать пример vci_register.reg.template")
    args = ap.parse_args(argv)

    if args.write_template:
        write_template(Path(args.write_template))
        print("Шаблон записан: %s" % args.write_template)
        return 0

    if not args.dll:
        ap.error("нужен --dll или --write-template")

    reg_text = render_reg(args.vendor, args.device_name, os.path.abspath(args.dll), args.version)
    out_path = args.output or "vci_j2534.reg"
    Path(out_path).write_text(reg_text, encoding="utf-8")
    print("Записан %s" % out_path)

    if args.do_import:
        if sys.platform != "win32":
            print("reg import доступен только на Windows", file=sys.stderr)
            return 1
        subprocess.check_call(["reg", "import", out_path])
        print("Импортировано в HKLM\\SOFTWARE\\PassThruSupport.04.04")
    return 0


if __name__ == "__main__":
    sys.exit(main())
