#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_log.py -- парсер бинарного лога VCI (`.vlog`) и сведение host/device
логов на единую микросекундную временную шкалу.

Формат авторитетно описан в docs/protocol/log_format.md; этот модуль
обязан соответствовать ему побайтно (заголовок файла, заголовок записи,
формат аргументов ENTER/EXIT, TIME_SYNC-корреляция §6).

Может использоваться как библиотека (`load_log`, `merge_timeline`) или
как CLI-утилита для быстрого просмотра/экспорта лога в JSON.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import dataclass, field, asdict
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vci_decode as dec  # noqa: E402
from vci_wire import Reader, WireMsg  # noqa: E402

# --------------------------------------------------------------------- #
# Константы формата (см. host/common/include/vci_trace.h)
# --------------------------------------------------------------------- #

LOG_MAGIC = b"VCILOG1\x00"
LOG_VERSION = 1
LOG_HEADER_SIZE = 64
LOG_ENDIAN_MARK = 0x04030201

SOURCE_DEVICE = 1
SOURCE_DLL = 2
SOURCE_SHIM = 3
SOURCE_TOOL = 4
SOURCE_NAMES = {SOURCE_DEVICE: "device", SOURCE_DLL: "dll", SOURCE_SHIM: "shim", SOURCE_TOOL: "tool"}

REC_API_ENTER = 0x0001
REC_API_EXIT = 0x0002
REC_LINK_TX = 0x0010
REC_LINK_RX = 0x0011
REC_MSG_TX = 0x0020
REC_MSG_RX = 0x0021
REC_TIME_SYNC = 0x0030
REC_TEXT = 0x0040
REC_CONFIG = 0x0050
REC_VBATT = 0x0060
REC_ERROR = 0x0070
REC_ANALYZER = 0x0080
REC_DEVICE_META = 0x0090

REC_TYPE_NAMES = {
    REC_API_ENTER: "API_ENTER", REC_API_EXIT: "API_EXIT", REC_LINK_TX: "LINK_TX",
    REC_LINK_RX: "LINK_RX", REC_MSG_TX: "MSG_TX", REC_MSG_RX: "MSG_RX",
    REC_TIME_SYNC: "TIME_SYNC", REC_TEXT: "TEXT", REC_CONFIG: "CONFIG",
    REC_VBATT: "VBATT", REC_ERROR: "ERROR", REC_ANALYZER: "ANALYZER",
    REC_DEVICE_META: "DEVICE_META",
}

ARG_U32 = 0x0001
ARG_HEX32 = 0x0002
ARG_PTR = 0x0003
ARG_STR = 0x0004
ARG_BYTES = 0x0005
ARG_PROTOCOL = 0x0010
ARG_ERROR = 0x0011
ARG_IOCTL = 0x0012
ARG_FILTER_TYPE = 0x0013
ARG_CONNECT_FLAGS = 0x0014
ARG_RX_STATUS = 0x0015
ARG_TX_FLAGS = 0x0016
ARG_VOLTAGE = 0x0017
ARG_MSG = 0x0020
ARG_SCONFIG_LIST = 0x0021
ARG_SBYTE_ARRAY = 0x0022
ARG_TIMEOUT = 0x0023
ARG_NUM_MSGS = 0x0024
ARG_MSG_ARRAY = 0x0025

_SYMBOLIC_TAGS = {
    ARG_PROTOCOL: dec.sym_protocol, ARG_ERROR: dec.sym_error, ARG_IOCTL: dec.sym_ioctl,
    ARG_FILTER_TYPE: dec.sym_filter_type, ARG_CONNECT_FLAGS: dec.sym_connect_flags,
    ARG_RX_STATUS: dec.sym_rx_status, ARG_TX_FLAGS: dec.sym_tx_flags,
}

API_NAMES = {
    0x0001: "PassThruOpen", 0x0002: "PassThruClose", 0x0003: "PassThruConnect",
    0x0004: "PassThruDisconnect", 0x0005: "PassThruReadMsgs", 0x0006: "PassThruWriteMsgs",
    0x0007: "PassThruStartPeriodicMsg", 0x0008: "PassThruStopPeriodicMsg",
    0x0009: "PassThruStartMsgFilter", 0x000A: "PassThruStopMsgFilter",
    0x000B: "PassThruSetProgrammingVoltage", 0x000C: "PassThruReadVersion",
    0x000D: "PassThruGetLastError", 0x000E: "PassThruIoctl",
    0x0010: "PassThruScanForDevices", 0x0011: "PassThruGetNextDevice",
    0x0012: "PassThruLogicalConnect", 0x0013: "PassThruLogicalDisconnect",
    0x0014: "PassThruSelect", 0x0015: "PassThruQueueMsgs",
}


def api_name(api_id: int) -> str:
    return API_NAMES.get(api_id, "API_0x%04X" % api_id)


# --------------------------------------------------------------------- #
# Структуры данных
# --------------------------------------------------------------------- #

@dataclass
class LogArg:
    tag: int
    name: str
    raw: bytes
    value: Any = None
    display: str = ""


@dataclass
class LogHeader:
    source: int
    t0_mono_us: int
    t0_wall_ns: int
    pid: int
    producer: str

    def wall_ns_for(self, t_us: int) -> int:
        return self.t0_wall_ns + (t_us - self.t0_mono_us) * 1000


@dataclass
class LogRecord:
    rec_type: int
    t_us: int
    body: bytes
    # поля, специфичные для типа записи, заполняются decode_record()
    fields: Dict[str, Any] = field(default_factory=dict)

    @property
    def type_name(self) -> str:
        return REC_TYPE_NAMES.get(self.rec_type, "0x%04X" % self.rec_type)


@dataclass
class LogFile:
    path: str
    header: LogHeader
    records: List[LogRecord]


# --------------------------------------------------------------------- #
# Разбор заголовка и записей
# --------------------------------------------------------------------- #

def _decode_arg(tag: int, name: str, raw: bytes) -> LogArg:
    value: Any = raw
    display = raw.hex()
    try:
        if tag in (ARG_U32, ARG_TIMEOUT, ARG_NUM_MSGS) or tag in _SYMBOLIC_TAGS:
            value = struct.unpack("<I", raw[:4])[0] if len(raw) >= 4 else 0
            if tag in _SYMBOLIC_TAGS:
                display = _SYMBOLIC_TAGS[tag](value)
            else:
                display = str(value)
        elif tag == ARG_HEX32:
            value = struct.unpack("<I", raw[:4])[0] if len(raw) >= 4 else 0
            display = "0x%08X" % value
        elif tag == ARG_PTR:
            value = struct.unpack("<Q", raw[:8])[0] if len(raw) >= 8 else 0
            display = "NULL" if value == 0 else "0x%X" % value
        elif tag == ARG_STR:
            value = raw.decode("utf-8", errors="replace")
            display = value
        elif tag == ARG_BYTES or tag == ARG_SBYTE_ARRAY:
            value = raw
            display = raw[:32].hex() + (" ...(+%d)" % (len(raw) - 32) if len(raw) > 32 else "")
        elif tag == ARG_MSG:
            m, _ = WireMsg.parse(raw)
            value = m
            display = "proto=%s data=%s" % (dec.sym_protocol(m.protocol_id), m.data[:16].hex())
        elif tag == ARG_MSG_ARRAY:
            r = Reader(raw)
            count = r.u32()
            msgs = []
            for _ in range(count):
                m, n = WireMsg.parse(raw, r.pos)
                r.pos += n
                msgs.append(m)
            value = msgs
            display = "count=%d" % count
        elif tag == ARG_SCONFIG_LIST:
            r = Reader(raw)
            count = r.u32()
            pairs = []
            for _ in range(count):
                pid = r.u32()
                val = r.u32()
                pairs.append((pid, val))
            value = pairs
            display = ", ".join("%s=%d" % (dec.sym_config_param(p), v) for p, v in pairs)
        elif tag == ARG_VOLTAGE:
            value = struct.unpack("<I", raw[:4])[0] if len(raw) >= 4 else 0
            if value == 0xFFFFFFFF:
                display = "VOLTAGE_OFF"
            elif value == 0xFFFFFFFE:
                display = "SHORT_TO_GROUND"
            else:
                display = "%d mV" % value
    except Exception as exc:  # noqa: BLE001 -- лог может быть повреждён, не рушим разбор
        display = "<decode error: %s>" % exc
    return LogArg(tag=tag, name=name, raw=raw, value=value, display=display)


def _parse_args(r: Reader, count: int) -> List[LogArg]:
    out = []
    for _ in range(count):
        tag = r.u16()
        name_len = r.u8()
        name = r.bytes_raw(name_len).decode("ascii", errors="replace")
        value_len = r.u32()
        raw = r.bytes_raw(value_len)
        out.append(_decode_arg(tag, name, raw))
    return out


def decode_record(rec: LogRecord) -> None:
    """Заполняет rec.fields в зависимости от rec.rec_type. Неизвестные типы
    оставляют fields пустым (совместимость вперёд, см. §3)."""
    r = Reader(rec.body)
    try:
        if rec.rec_type in (REC_API_ENTER, REC_API_EXIT):
            api_id = r.u32()
            thread_id = r.u32()
            call_seq = r.u32()
            status = None
            duration_ns = None
            if rec.rec_type == REC_API_EXIT:
                status = r.u32()
                duration_ns = r.u64()
            arg_count = r.u16()
            r.u16()  # reserved
            args = _parse_args(r, arg_count)
            rec.fields = {
                "api_id": api_id, "api_name": api_name(api_id), "thread_id": thread_id,
                "call_seq": call_seq, "status": status,
                "status_name": dec.sym_error(status) if status is not None else None,
                "duration_ns": duration_ns, "args": args,
            }
        elif rec.rec_type in (REC_LINK_TX, REC_LINK_RX):
            rec.fields = {"frame": rec.body}
        elif rec.rec_type in (REC_MSG_TX, REC_MSG_RX):
            channel_id = r.u32()
            msg, _ = WireMsg.parse(rec.body, r.pos)
            rec.fields = {"channel_id": channel_id, "msg": msg}
        elif rec.rec_type == REC_TIME_SYNC:
            host_t0 = r.u64()
            dev_rx = r.u64()
            dev_tx = r.u64()
            host_t3 = r.u64()
            offset_us = r.i64()
            rtt_us = r.u64()
            rec.fields = {"host_t0_us": host_t0, "dev_rx_us": dev_rx, "dev_tx_us": dev_tx,
                          "host_t3_us": host_t3, "offset_us": offset_us, "rtt_us": rtt_us}
        elif rec.rec_type == REC_TEXT:
            level = r.u32()
            text_len = r.u32()
            text = r.bytes_raw(text_len).decode("utf-8", errors="replace")
            rec.fields = {"level": level, "text": text}
        elif rec.rec_type == REC_CONFIG:
            channel_id = r.u32()
            ioctl_id = r.u32()
            count = r.u32()
            pairs = [(r.u32(), r.u32()) for _ in range(count)]
            rec.fields = {"channel_id": channel_id, "ioctl_id": ioctl_id,
                          "ioctl_name": dec.sym_ioctl(ioctl_id), "params": pairs}
        elif rec.rec_type == REC_VBATT:
            device_id = r.u32()
            millivolts = r.u32()
            rec.fields = {"device_id": device_id, "millivolts": millivolts}
        elif rec.rec_type == REC_ERROR:
            code = r.u32()
            text_len = r.u32()
            text = r.bytes_raw(text_len).decode("utf-8", errors="replace")
            rec.fields = {"code": code, "code_name": dec.sym_error(code), "text": text}
        elif rec.rec_type == REC_ANALYZER:
            channel_id = r.u32()
            tlv_len = r.u32()
            tlv = r.bytes_raw(tlv_len)
            rec.fields = {"channel_id": channel_id, "tlv": parse_analyzer_tlv(tlv)}
        elif rec.rec_type == REC_DEVICE_META:
            text_len = r.u32()
            text = r.bytes_raw(text_len).decode("utf-8", errors="replace")
            rec.fields = {"text": text}
    except Exception as exc:  # noqa: BLE001
        rec.fields = {"decode_error": str(exc)}


ANALYZER_METRIC_NAMES = {
    1: "bus_load_percent_x100", 2: "bitrate_detected_bps", 3: "crc_errors",
    4: "stuff_errors", 5: "frames_total", 6: "frames_error",
    7: "iso_tp_bs_observed", 8: "iso_tp_stmin_us_observed",
    9: "p1_max_us_observed", 10: "p3_min_us_observed",
}


def parse_analyzer_tlv(tlv: bytes) -> Dict[str, int]:
    r = Reader(tlv)
    out: Dict[str, int] = {}
    while r.remaining() >= 4:
        metric_id = r.u16()
        value_len = r.u16()
        raw = r.bytes_raw(min(value_len, r.remaining()))
        name = ANALYZER_METRIC_NAMES.get(metric_id, "metric_0x%04X" % metric_id)
        if len(raw) == 4:
            out[name] = struct.unpack("<I", raw)[0]
        else:
            out[name] = raw
    return out


def load_log(path: str) -> LogFile:
    data = Path(path).read_bytes()
    if len(data) < LOG_HEADER_SIZE:
        raise ValueError("%s: файл короче заголовка лога (%d < %d)" % (path, len(data), LOG_HEADER_SIZE))
    magic = data[0:8]
    if magic != LOG_MAGIC:
        raise ValueError("%s: неверная магия %r (ожидалось %r)" % (path, magic, LOG_MAGIC))
    version, endian_mark, source, header_len = struct.unpack_from("<IIII", data, 8)
    if version != LOG_VERSION:
        raise ValueError("%s: неизвестная версия лога %d" % (path, version))
    if endian_mark != LOG_ENDIAN_MARK:
        raise ValueError("%s: неожиданный endian_mark 0x%08X" % (path, endian_mark))
    t0_mono_us, t0_wall_ns = struct.unpack_from("<QQ", data, 24)
    pid = struct.unpack_from("<I", data, 40)[0]
    producer = data[48:64].split(b"\x00", 1)[0].decode("ascii", errors="replace")
    header = LogHeader(source=source, t0_mono_us=t0_mono_us, t0_wall_ns=t0_wall_ns,
                       pid=pid, producer=producer)

    records: List[LogRecord] = []
    pos = header_len if header_len >= LOG_HEADER_SIZE else LOG_HEADER_SIZE
    n = len(data)
    while pos + 16 <= n:
        rec_type, rec_flags, rec_len = struct.unpack_from("<HHI", data, pos)
        t_us = struct.unpack_from("<Q", data, pos + 8)[0]
        body_start = pos + 16
        body_end = body_start + rec_len
        if body_end > n:
            break  # обрезанный файл (например, процесс убит во время записи)
        body = data[body_start:body_end]
        rec = LogRecord(rec_type=rec_type, t_us=t_us, body=body)
        decode_record(rec)
        records.append(rec)
        pos = body_end
    return LogFile(path=str(path), header=header, records=records)


# --------------------------------------------------------------------- #
# Сведение host/device на единую шкалу (docs/protocol/log_format.md §6)
# --------------------------------------------------------------------- #

@dataclass
class TimelineEvent:
    wall_ns: int
    source: str
    seq_in_source: int
    rec: LogRecord


def _time_sync_points(host_log: LogFile) -> List[Tuple[int, int]]:
    """Возвращает [(host_time_us, offset_us), ...] отсортированный по времени."""
    pts = []
    for rec in host_log.records:
        if rec.rec_type == REC_TIME_SYNC:
            f = rec.fields
            host_time_us = (f["host_t0_us"] + f["host_t3_us"]) // 2
            pts.append((host_time_us, f["offset_us"]))
    pts.sort(key=lambda p: p[0])
    return pts


def _interpolate_offset(pts: List[Tuple[int, int]], t_us: int) -> int:
    if not pts:
        return 0
    if t_us <= pts[0][0]:
        return pts[0][1]
    if t_us >= pts[-1][0]:
        return pts[-1][1]
    lo, hi = 0, len(pts) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if pts[mid][0] <= t_us:
            lo = mid
        else:
            hi = mid
    (t0, o0), (t1, o1) = pts[lo], pts[hi]
    if t1 == t0:
        return o0
    frac = (t_us - t0) / (t1 - t0)
    return int(o0 + frac * (o1 - o0))


def merge_timeline(host_log: LogFile, dev_log: Optional[LogFile] = None) -> List[TimelineEvent]:
    """Строит единую временную шкалу из host-лога и, опционально,
    device-лога, используя точки TIME_SYNC для перевода device-времени
    в host-эквивалент (см. §6 алгоритма в log_format.md)."""
    events: List[TimelineEvent] = []
    for i, rec in enumerate(host_log.records):
        events.append(TimelineEvent(wall_ns=host_log.header.wall_ns_for(rec.t_us),
                                    source="host", seq_in_source=i, rec=rec))
    if dev_log is not None:
        sync_pts = _time_sync_points(host_log)
        if not sync_pts:
            sys.stderr.write("vci_log: предупреждение -- в host-логе нет TIME_SYNC, "
                             "device-лог сводится без коррекции смещения\n")
        for i, rec in enumerate(dev_log.records):
            offset_us = _interpolate_offset(sync_pts, rec.t_us) if sync_pts else 0
            host_equiv_us = rec.t_us - offset_us
            wall_ns = host_log.header.wall_ns_for(host_equiv_us)
            events.append(TimelineEvent(wall_ns=wall_ns, source="device",
                                        seq_in_source=i, rec=rec))
    events.sort(key=lambda e: (e.wall_ns, 0 if e.source == "host" else 1, e.seq_in_source))
    return events


# --------------------------------------------------------------------- #
# Сериализация в JSON-совместимые структуры (для vci_report.py и тестов)
# --------------------------------------------------------------------- #

def _jsonable(value: Any) -> Any:
    if isinstance(value, bytes):
        return value.hex()
    if isinstance(value, WireMsg):
        return {"protocol_id": value.protocol_id, "protocol": dec.sym_protocol(value.protocol_id),
                "rx_status": value.rx_status, "tx_flags": value.tx_flags,
                "timestamp_us": value.timestamp_us, "data": value.data.hex()}
    if isinstance(value, LogArg):
        return {"tag": value.tag, "name": value.name, "display": value.display,
               "value": _jsonable(value.value)}
    if isinstance(value, (list, tuple)):
        return [_jsonable(v) for v in value]
    if isinstance(value, dict):
        return {k: _jsonable(v) for k, v in value.items()}
    return value


def record_to_dict(rec: LogRecord) -> Dict[str, Any]:
    return {"rec_type": rec.rec_type, "type_name": rec.type_name, "t_us": rec.t_us,
            "fields": _jsonable(rec.fields)}


def log_to_dict(log: LogFile) -> Dict[str, Any]:
    return {"path": log.path, "source": SOURCE_NAMES.get(log.header.source, "?"),
            "pid": log.header.pid, "producer": log.header.producer,
            "t0_mono_us": log.header.t0_mono_us, "t0_wall_ns": log.header.t0_wall_ns,
            "records": [record_to_dict(r) for r in log.records]}


# --------------------------------------------------------------------- #
# CLI
# --------------------------------------------------------------------- #

def _cli_main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Разбор бинарного лога VCI (.vlog)")
    ap.add_argument("logfile", help="путь к .vlog (хостовому)")
    ap.add_argument("--device-log", help="путь к сопутствующему .dev.vlog", default=None)
    ap.add_argument("--json", action="store_true", help="вывести все записи как JSON")
    ap.add_argument("--summary", action="store_true", help="краткая статистика по типам записей")
    args = ap.parse_args(argv)

    host_log = load_log(args.logfile)
    dev_log = load_log(args.device_log) if args.device_log else None

    if args.summary:
        counts: Dict[str, int] = {}
        for rec in host_log.records:
            counts[rec.type_name] = counts.get(rec.type_name, 0) + 1
        print("Файл: %s (producer=%s, pid=%d, %d записей)" %
              (host_log.path, host_log.header.producer, host_log.header.pid, len(host_log.records)))
        for name, cnt in sorted(counts.items()):
            print("  %-12s %d" % (name, cnt))
        return 0

    if args.json:
        timeline = merge_timeline(host_log, dev_log)
        out = [{"wall_ns": e.wall_ns, "source": e.source, **record_to_dict(e.rec)} for e in timeline]
        print(json.dumps(out, indent=2, ensure_ascii=False))
        return 0

    for rec in host_log.records:
        print("t=%-12d %-10s %s" % (rec.t_us, rec.type_name, rec.fields))
    return 0


if __name__ == "__main__":
    sys.exit(_cli_main())
