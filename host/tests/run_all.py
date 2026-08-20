#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
run_all.py -- сквозной тест host-side стека VCI.

1. Запускает vci_sim.py (TCP).
2. Загружает собранный j2534dll.so через ctypes.
3. Выполняет Open/Connect/Filter/Write/Read/Ioctl/Disconnect/Close.
4. Разбирает .vlog, проверяет vci_params.analyze().
"""
from __future__ import annotations

import ctypes
import glob
import os
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "host" / "tools"
sys.path.insert(0, str(TOOLS))

import vci_params  # noqa: E402
from vci_log import load_log  # noqa: E402

STATUS_NOERROR = 0
ERR_BUFFER_EMPTY = 0x10
ISO15765 = 0x00000006
FLOW_CONTROL_FILTER = 3
GET_CONFIG = 0x01
SET_CONFIG = 0x02
READ_VBATT = 0x03
DATA_RATE = 0x01
ISO15765_FRAME_PAD = 0x00000040
J2534_MAX_MSG_DATA = 4128

DEFAULT_REQ_CAN = 0x7E0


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


def find_free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def find_dll() -> Path:
    candidates = [
        ROOT / "build" / "j2534dll" / "j2534dll.so",
        ROOT / "host" / "build" / "j2534dll" / "j2534dll.so",
    ]
    for p in candidates:
        if p.is_file():
            return p
    raise FileNotFoundError("j2534dll.so не найден — выполните cmake --build build")


def make_can_msg(protocol: int, can_id: int, payload: bytes, tx_flags: int = 0) -> PASSTHRU_MSG:
    m = PASSTHRU_MSG()
    m.ProtocolID = protocol
    m.TxFlags = tx_flags
    data = can_id.to_bytes(4, "big") + payload
    m.DataSize = len(data)
    for i, b in enumerate(data):
        m.Data[i] = b
    return m


def load_j2534(dll_path: Path):
    lib = ctypes.CDLL(str(dll_path))
    prototypes = {
        "PassThruOpen": ([ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)], ctypes.c_uint32),
        "PassThruClose": ([ctypes.c_uint32], ctypes.c_uint32),
        "PassThruConnect": ([ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                             ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)], ctypes.c_uint32),
        "PassThruDisconnect": ([ctypes.c_uint32], ctypes.c_uint32),
        "PassThruWriteMsgs": ([ctypes.c_uint32, ctypes.POINTER(PASSTHRU_MSG),
                               ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32], ctypes.c_uint32),
        "PassThruReadMsgs": ([ctypes.c_uint32, ctypes.POINTER(PASSTHRU_MSG),
                              ctypes.POINTER(ctypes.c_uint32), ctypes.c_uint32], ctypes.c_uint32),
        "PassThruStartMsgFilter": ([ctypes.c_uint32, ctypes.c_uint32,
                                    ctypes.POINTER(PASSTHRU_MSG), ctypes.POINTER(PASSTHRU_MSG),
                                    ctypes.POINTER(PASSTHRU_MSG), ctypes.POINTER(ctypes.c_uint32)],
                                   ctypes.c_uint32),
        "PassThruStopMsgFilter": ([ctypes.c_uint32, ctypes.c_uint32], ctypes.c_uint32),
        "PassThruIoctl": ([ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p],
                          ctypes.c_uint32),
        "PassThruReadVersion": ([ctypes.c_uint32, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p],
                                ctypes.c_uint32),
    }
    for name, (argtypes, restype) in prototypes.items():
        fn = getattr(lib, name)
        fn.argtypes = argtypes
        fn.restype = restype
    return lib


def write_ini(path: Path, tcp_port: int, log_dir: Path) -> None:
    path.write_text(
        "[transport]\n"
        "type = tcp\n"
        "host = 127.0.0.1\n"
        f"tcp_port = {tcp_port}\n"
        "timeout_ms = 5000\n"
        "open_retries = 2\n"
        "\n"
        "[log]\n"
        "enable = 1\n"
        "binary = 1\n"
        "text = 0\n"
        "device = 0\n"
        f"dir = {log_dir}\n"
        "prefix = runall\n"
        "level = trace\n",
        encoding="utf-8",
    )


def run_j2534_session(lib) -> int:
    device_id = ctypes.c_uint32()
    rc = lib.PassThruOpen(None, ctypes.byref(device_id))
    assert rc == STATUS_NOERROR, "PassThruOpen rc=%d" % rc

    fw = ctypes.create_string_buffer(80)
    dllv = ctypes.create_string_buffer(80)
    apiv = ctypes.create_string_buffer(80)
    rc = lib.PassThruReadVersion(device_id.value, fw, dllv, apiv)
    assert rc == STATUS_NOERROR, "PassThruReadVersion rc=%d" % rc

    channel_id = ctypes.c_uint32()
    rc = lib.PassThruConnect(device_id.value, ISO15765, 0, 500000, ctypes.byref(channel_id))
    assert rc == STATUS_NOERROR, "PassThruConnect rc=%d" % rc
    ch = channel_id.value

    cfg = (SCONFIG * 1)(SCONFIG(DATA_RATE, 500000))
    cfg_list = SCONFIG_LIST(1, cfg)
    rc = lib.PassThruIoctl(ch, SET_CONFIG, ctypes.byref(cfg_list), None)
    assert rc == STATUS_NOERROR, "SET_CONFIG rc=%d" % rc

    cfg_out = (SCONFIG * 1)(SCONFIG(DATA_RATE, 0))
    cfg_list_out = SCONFIG_LIST(1, cfg_out)
    rc = lib.PassThruIoctl(ch, GET_CONFIG, ctypes.byref(cfg_list_out), None)
    assert rc == STATUS_NOERROR, "GET_CONFIG rc=%d" % rc
    assert cfg_out[0].Value == 500000, "DATA_RATE=%d" % cfg_out[0].Value

    vbatt = ctypes.c_uint32()
    rc = lib.PassThruIoctl(ch, READ_VBATT, None, ctypes.byref(vbatt))
    assert rc == STATUS_NOERROR, "READ_VBATT rc=%d" % rc
    assert vbatt.value == 12500, "vbatt=%d mV" % vbatt.value

    mask = make_can_msg(ISO15765, 0xFFFFFFFF, b"\xFF" * 4)
    pattern = make_can_msg(ISO15765, DEFAULT_REQ_CAN, struct_pack_can(DEFAULT_REQ_CAN))
    flow = make_can_msg(ISO15765, DEFAULT_REQ_CAN + 8, struct_pack_can(DEFAULT_REQ_CAN + 8))
    filter_id = ctypes.c_uint32()
    rc = lib.PassThruStartMsgFilter(
        ch, FLOW_CONTROL_FILTER,
        ctypes.byref(mask), ctypes.byref(pattern), ctypes.byref(flow),
        ctypes.byref(filter_id),
    )
    assert rc == STATUS_NOERROR, "StartMsgFilter rc=%d" % rc

    tx = make_can_msg(ISO15765, DEFAULT_REQ_CAN, bytes([0x22, 0xF1, 0x90]), ISO15765_FRAME_PAD)
    tx_arr = (PASSTHRU_MSG * 1)(tx)
    num = ctypes.c_uint32(1)
    rc = lib.PassThruWriteMsgs(ch, tx_arr, ctypes.byref(num), 2000)
    assert rc == STATUS_NOERROR and num.value == 1, "WriteMsgs rc=%d sent=%d" % (rc, num.value)

    rx = (PASSTHRU_MSG * 1)()
    num_rx = ctypes.c_uint32(1)
    rc = lib.PassThruReadMsgs(ch, rx, ctypes.byref(num_rx), 3000)
    assert rc == STATUS_NOERROR and num_rx.value >= 1, "ReadMsgs rc=%d n=%d" % (rc, num_rx.value)
    resp_data = bytes(rx[0].Data[:rx[0].DataSize])
    assert len(resp_data) >= 7, "короткий ответ: %s" % resp_data.hex()
    assert resp_data[4] == 0x62, "ожидали UDS 0x62, got 0x%02X" % resp_data[4]

    rc = lib.PassThruStopMsgFilter(ch, filter_id.value)
    assert rc == STATUS_NOERROR

    rc = lib.PassThruDisconnect(ch)
    assert rc == STATUS_NOERROR
    rc = lib.PassThruClose(device_id.value)
    assert rc == STATUS_NOERROR
    return ch


def struct_pack_can(can_id: int) -> bytes:
    return can_id.to_bytes(4, "big")


def assert_log_analysis(vlog_path: Path) -> None:
    host_log = load_log(str(vlog_path))
    report = vci_params.analyze(host_log)
    assert report["baud_rate"]["configured_bps"] == 500000, report["baud_rate"]
    assert report["diag_message_count"] >= 1, "нет MSG_TX/RX в логе"
    assert report.get("sessions") is not None
    pairs = report.get("ecu_pairs", [])
    if pairs:
        assert 0x22 in pairs[0].get("supported_sids", []), pairs


def main() -> int:
    port = find_free_port()
    log_dir = Path(tempfile.mkdtemp(prefix="vci_runall_"))
    ini_path = log_dir / "vci.ini"
    write_ini(ini_path, port, log_dir)

    sim = subprocess.Popen(
        [sys.executable, str(TOOLS / "vci_sim.py"), "--host", "127.0.0.1", "--port", str(port)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(0.3)
    try:
        os.environ["VCI_INI"] = str(ini_path)
        dll = find_dll()
        lib = load_j2534(dll)
        run_j2534_session(lib)
        time.sleep(0.2)

        vlogs = sorted(glob.glob(str(log_dir / "runall-j2534dll-*.vlog")))
        assert vlogs, "не найден .vlog в %s" % log_dir
        assert_log_analysis(Path(vlogs[-1]))
    finally:
        sim.terminate()
        sim.wait(timeout=3)

    print("run_all: PASS")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except AssertionError as e:
        print("run_all: FAIL — %s" % e, file=sys.stderr)
        sys.exit(1)
    except Exception as e:
        print("run_all: ERROR — %s" % e, file=sys.stderr)
        sys.exit(2)
