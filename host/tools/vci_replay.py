#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_replay.py -- повтор записанной последовательности WriteMsgs/ReadMsgs через J2534 DLL.

Читает JSON timeline (vci_log.py --json), извлекает пары API_ENTER/EXIT
PassThruWriteMsgs и PassThruReadMsgs и воспроизводит их через ctypes.
См. docs/protocol/capture_workflow.md §4.
"""
from __future__ import annotations

import argparse
import ctypes
import json
import os
import sys
import time
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent))

STATUS_NOERROR = 0
ISO15765 = 0x00000006
J2534_MAX_MSG_DATA = 4128


class PASSTHRU_MSG(ctypes.Structure):
    _fields_ = [
        ("ProtocolID", ctypes.c_uint32),
        ("RxStatus", ctypes.c_uint32),
        ("TxFlags", ctypes.c_uint32),
        ("Timestamp", ctypes.c_uint32),
        ("DataSize", ctypes.c_uint32),
        ("ExtraDataIndex", ctypes.c_uint32),
        ("Data", ctypes.c_uint8 * J2534_MAX_MSG_DATA),
    ]


class SCONFIG(ctypes.Structure):
    _fields_ = [("Parameter", ctypes.c_uint32), ("Value", ctypes.c_uint32)]


class SCONFIG_LIST(ctypes.Structure):
    _fields_ = [("NumOfParams", ctypes.c_uint32), ("ConfigPtr", ctypes.POINTER(SCONFIG))]


def _load_dll(path: str):
    lib = ctypes.CDLL(path)
    for name in ("PassThruOpen", "PassThruClose", "PassThruConnect", "PassThruDisconnect",
                 "PassThruWriteMsgs", "PassThruReadMsgs", "PassThruIoctl"):
        fn = getattr(lib, name)
        fn.restype = ctypes.c_uint32
    return lib


def _hex_to_msg(d: Dict[str, Any], protocol_id: int = ISO15765) -> PASSTHRU_MSG:
    m = PASSTHRU_MSG()
    m.ProtocolID = d.get("protocol_id", protocol_id)
    m.RxStatus = d.get("rx_status", 0)
    m.TxFlags = d.get("tx_flags", 0)
    m.Timestamp = d.get("timestamp_us", 0)
    raw = bytes.fromhex(d.get("data", ""))
    m.DataSize = len(raw)
    for i, b in enumerate(raw[:J2534_MAX_MSG_DATA]):
        m.Data[i] = b
    return m


def _extract_replay_steps(timeline: List[Dict[str, Any]]) -> List[Tuple[str, Dict[str, Any]]]:
    steps: List[Tuple[str, Dict[str, Any]]] = []
    pending: Dict[str, Dict[str, Any]] = {}
    for ev in timeline:
        if ev.get("source") != "host":
            continue
        tname = ev.get("type_name")
        fields = ev.get("fields", {})
        api = fields.get("api_name")
        if tname == "API_ENTER" and api in ("PassThruWriteMsgs", "PassThruReadMsgs"):
            pending[api] = fields
        elif tname == "API_EXIT" and api in pending:
            steps.append((api, {"enter": pending.pop(api), "exit": fields}))
    return steps


def replay(lib, steps: List[Tuple[str, Dict[str, Any]]], channel_id: int,
           diff: bool) -> int:
    mismatches = 0
    for api, bundle in steps:
        enter = bundle["enter"]
        if api == "PassThruWriteMsgs":
            msgs_raw = []
            for a in enter.get("args", []):
                if a.get("name") == "pMsg" and isinstance(a.get("value"), list):
                    msgs_raw = a["value"]
            if not msgs_raw:
                continue
            arr = (PASSTHRU_MSG * len(msgs_raw))()
            for i, mr in enumerate(msgs_raw):
                arr[i] = _hex_to_msg(mr)
            num = ctypes.c_uint32(len(msgs_raw))
            rc = lib.PassThruWriteMsgs(channel_id, arr, ctypes.byref(num), 1000)
            if rc != STATUS_NOERROR:
                print("WriteMsgs -> %s (sent=%d)" % (rc, num.value))
        elif api == "PassThruReadMsgs":
            expected = []
            for a in bundle["exit"].get("args", []):
                if a.get("name") == "*pMsg" and isinstance(a.get("value"), list):
                    expected = a["value"]
            out = (PASSTHRU_MSG * max(1, len(expected) or 1))()
            num = ctypes.c_uint32(len(expected) or 1)
            rc = lib.PassThruReadMsgs(channel_id, out, ctypes.byref(num), 2000)
            if rc != STATUS_NOERROR and rc != 0x10:
                print("ReadMsgs -> %s" % rc)
                continue
            if diff and expected:
                for i in range(min(num.value, len(expected))):
                    got = bytes(out[i].Data[:out[i].DataSize]).hex()
                    exp = expected[i].get("data", "")
                    if got != exp:
                        mismatches += 1
                        print("DIFF msg[%d]: got=%s expected=%s" % (i, got, exp))
    return mismatches


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Повтор Write/Read из timeline через J2534 DLL")
    ap.add_argument("timeline_json")
    ap.add_argument("--dll", required=True, help="путь к j2534dll.so/.dll")
    ap.add_argument("--ini", default=None, help="путь к vci.ini (VCI_INI)")
    ap.add_argument("--diff", action="store_true", help="сравнить ReadMsgs с записанным")
    args = ap.parse_args(argv)

    if args.ini:
        os.environ["VCI_INI"] = args.ini

    with open(args.timeline_json, "r", encoding="utf-8") as f:
        timeline = json.load(f)

    steps = _extract_replay_steps(timeline)
    if not steps:
        print("В timeline нет Write/Read шагов для воспроизведения", file=sys.stderr)
        return 1

    lib = _load_dll(args.dll)
    device_id = ctypes.c_uint32()
    rc = lib.PassThruOpen(None, ctypes.byref(device_id))
    if rc != STATUS_NOERROR:
        print("PassThruOpen failed: %d" % rc, file=sys.stderr)
        return 1

    channel_id = ctypes.c_uint32()
    rc = lib.PassThruConnect(device_id.value, ISO15765, 0, 500000, ctypes.byref(channel_id))
    if rc != STATUS_NOERROR:
        print("PassThruConnect failed: %d" % rc, file=sys.stderr)
        lib.PassThruClose(device_id.value)
        return 1

    mismatches = replay(lib, steps, channel_id.value, args.diff)
    lib.PassThruDisconnect(channel_id.value)
    lib.PassThruClose(device_id.value)

    if args.diff and mismatches:
        print("Итого расхождений: %d" % mismatches)
        return 2
    print("Replay OK (%d шагов)" % len(steps))
    return 0


if __name__ == "__main__":
    sys.exit(main())
