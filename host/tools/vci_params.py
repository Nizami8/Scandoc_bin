#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_params.py -- математическое извлечение параметров из разобранного
лога VCI (см. host/tools/vci_log.py).

Вычисляет:
  * определённую скорость шины (из CONFIG.DATA_RATE и/или ANALYZER metric_id=2);
  * настроенные vs фактически наблюдаемые ISO-TP BS/STmin;
  * K-line тайминги P1..P4 / W1..W5 (из SET_CONFIG/GET_CONFIG);
  * распределение задержки запрос-ответ;
  * периодичность TesterPresent (0x3E);
  * последовательности session control / security access (сид/ключ,
    БЕЗ попытки их взломать -- только фиксация факта обмена);
  * карту возможностей ЭБУ (поддерживаемые SID/DID, наблюдаемые NRC),
    по парам CAN ID запрос/ответ.

Результат -- обычный dict (JSON-совместимый после `vci_report.to_jsonable`),
пригодный для потребления `vci_report.py` и для юнит-тестов.
"""
from __future__ import annotations

import statistics
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vci_decode as dec  # noqa: E402
from vci_log import (LogFile, LogRecord, REC_API_ENTER, REC_API_EXIT, REC_CONFIG,  # noqa: E402
                     REC_MSG_TX, REC_MSG_RX, REC_ANALYZER, TimelineEvent, merge_timeline)

KLINE_PARAM_NAMES = ("P1_MIN", "P1_MAX", "P2_MIN", "P2_MAX", "P3_MIN", "P3_MAX",
                     "P4_MIN", "P4_MAX", "W0", "W1", "W2", "W3", "W4", "W5",
                     "TIDLE", "TINIL", "TWUP")
ISOTP_PARAM_NAMES = ("ISO15765_BS", "ISO15765_STMIN", "BS_TX", "STMIN_TX", "ISO15765_WFT_MAX")


def _percentile(sorted_vals: List[float], pct: float) -> float:
    if not sorted_vals:
        return 0.0
    if len(sorted_vals) == 1:
        return sorted_vals[0]
    k = (len(sorted_vals) - 1) * (pct / 100.0)
    f = int(k)
    c = min(f + 1, len(sorted_vals) - 1)
    if f == c:
        return sorted_vals[f]
    return sorted_vals[f] + (sorted_vals[c] - sorted_vals[f]) * (k - f)


def _dist_stats(values_us: List[float]) -> Dict[str, float]:
    if not values_us:
        return {"count": 0}
    vals = sorted(values_us)
    return {
        "count": len(vals), "min_ms": vals[0] / 1000.0, "max_ms": vals[-1] / 1000.0,
        "mean_ms": statistics.fmean(vals) / 1000.0,
        "median_ms": statistics.median(vals) / 1000.0,
        "p95_ms": _percentile(vals, 95) / 1000.0,
        "stdev_ms": (statistics.pstdev(vals) / 1000.0) if len(vals) > 1 else 0.0,
    }


# --------------------------------------------------------------------- #
# 1. Каналы: связываем channel_id с protocol_id по ENTER/EXIT PassThruConnect
# --------------------------------------------------------------------- #

def build_channel_protocol_map(host_log: LogFile) -> Dict[int, int]:
    result: Dict[int, int] = {}
    pending_protocol: Optional[int] = None
    for rec in host_log.records:
        if rec.rec_type == REC_API_ENTER and rec.fields.get("api_name") == "PassThruConnect":
            for a in rec.fields["args"]:
                if a.name == "ProtocolID":
                    pending_protocol = a.value
        elif rec.rec_type == REC_API_EXIT and rec.fields.get("api_name") == "PassThruConnect":
            if rec.fields.get("status") == 0:
                for a in rec.fields["args"]:
                    if a.name == "*pChannelID" and pending_protocol is not None:
                        result[a.value] = pending_protocol
            pending_protocol = None
    return result


# --------------------------------------------------------------------- #
# 2. Скорость шины
# --------------------------------------------------------------------- #

def detect_baud_rate(host_log: LogFile) -> Dict[str, Any]:
    configured = None
    for rec in host_log.records:
        if rec.rec_type == REC_CONFIG:
            for pid, val in rec.fields.get("params", []):
                if dec.sym_config_param(pid) == "DATA_RATE":
                    configured = val
    observed = None
    for rec in host_log.records:
        if rec.rec_type == REC_ANALYZER:
            tlv = rec.fields.get("tlv", {})
            if "bitrate_detected_bps" in tlv:
                observed = tlv["bitrate_detected_bps"]
    return {"configured_bps": configured, "observed_bps": observed}


# --------------------------------------------------------------------- #
# 3. ISO-TP BS/STmin: настроенные vs наблюдаемые
# --------------------------------------------------------------------- #

def isotp_params(host_log: LogFile) -> Dict[str, Any]:
    configured: Dict[str, int] = {}
    for rec in host_log.records:
        if rec.rec_type == REC_CONFIG:
            for pid, val in rec.fields.get("params", []):
                name = dec.sym_config_param(pid)
                if name in ISOTP_PARAM_NAMES:
                    configured[name] = val
    observed: Dict[str, int] = {}
    for rec in host_log.records:
        if rec.rec_type == REC_ANALYZER:
            tlv = rec.fields.get("tlv", {})
            if "iso_tp_bs_observed" in tlv:
                observed["bs_observed"] = tlv["iso_tp_bs_observed"]
            if "iso_tp_stmin_us_observed" in tlv:
                observed["stmin_us_observed"] = tlv["iso_tp_stmin_us_observed"]
    return {"configured": configured, "observed": observed}


# --------------------------------------------------------------------- #
# 4. K-line тайминги
# --------------------------------------------------------------------- #

def kline_timing(host_log: LogFile) -> Dict[str, int]:
    out: Dict[str, int] = {}
    for rec in host_log.records:
        if rec.rec_type == REC_CONFIG:
            for pid, val in rec.fields.get("params", []):
                name = dec.sym_config_param(pid)
                if name in KLINE_PARAM_NAMES:
                    out[name] = val
    for rec in host_log.records:
        if rec.rec_type == REC_ANALYZER:
            tlv = rec.fields.get("tlv", {})
            if "p1_max_us_observed" in tlv:
                out["P1_MAX_observed_us"] = tlv["p1_max_us_observed"]
            if "p3_min_us_observed" in tlv:
                out["P3_MIN_observed_us"] = tlv["p3_min_us_observed"]
    return out


# --------------------------------------------------------------------- #
# 5. Извлечение диагностических сообщений (UDS/KWP/OBD) из MSG_TX/MSG_RX
# --------------------------------------------------------------------- #

@dataclass
class DiagEvent:
    t_us: int
    channel_id: int
    is_tx: bool
    can_id: Optional[int]
    payload: bytes
    protocol_name: str
    uds: Optional[dec.UdsMessage] = None
    kwp: Optional[dec.UdsMessage] = None
    obd: Optional[dec.ObdMessage] = None


def extract_diag_events(host_log: LogFile, channel_protocols: Dict[int, int]) -> List[DiagEvent]:
    events: List[DiagEvent] = []
    for rec in host_log.records:
        if rec.rec_type not in (REC_MSG_TX, REC_MSG_RX):
            continue
        channel_id = rec.fields["channel_id"]
        msg = rec.fields["msg"]
        proto_id = channel_protocols.get(channel_id, msg.protocol_id)
        proto_name = dec.sym_protocol(proto_id)
        can_id: Optional[int] = None
        payload = msg.data
        if proto_name in ("CAN", "ISO15765"):
            can_id, payload = dec.split_can_data(msg.data)
        ev = DiagEvent(t_us=rec.t_us, channel_id=channel_id, is_tx=(rec.rec_type == REC_MSG_TX),
                       can_id=can_id, payload=payload, protocol_name=proto_name)
        if proto_name == "ISO15765":
            ev.uds = dec.decode_uds(payload)
        elif proto_name == "ISO14230":
            ev.kwp = dec.decode_kwp(payload)
        events.append(ev)
    events.sort(key=lambda e: e.t_us)
    return events


# --------------------------------------------------------------------- #
# 6. Задержка запрос->ответ
# --------------------------------------------------------------------- #

def request_response_latency(diag_events: List[DiagEvent]) -> Dict[str, Any]:
    """Ищет пары (TX на CAN ID X, следующий RX на паре Y=X+/-8) и считает
    задержку между ними в микросекундах."""
    latencies_us: List[float] = []
    pending: Dict[int, int] = {}  # ожидаемый response can_id -> t_us запроса
    for ev in diag_events:
        if ev.can_id is None:
            continue
        info = dec.classify_can_id(ev.can_id, is_29bit=False)
        if ev.is_tx and info.is_uds_physical_request:
            pending[info.likely_pair_id] = ev.t_us
        elif (not ev.is_tx) and ev.can_id in pending:
            latencies_us.append(ev.t_us - pending.pop(ev.can_id))
    return _dist_stats(latencies_us)


# --------------------------------------------------------------------- #
# 7. Периодичность TesterPresent
# --------------------------------------------------------------------- #

def tester_present_periodicity(diag_events: List[DiagEvent]) -> Dict[str, Any]:
    timestamps = [ev.t_us for ev in diag_events
                 if ev.is_tx and ev.uds is not None and ev.uds.sid == 0x3E]
    if len(timestamps) < 2:
        return {"count": len(timestamps), "mean_interval_ms": None, "jitter_ms": None}
    intervals = [(timestamps[i + 1] - timestamps[i]) / 1000.0 for i in range(len(timestamps) - 1)]
    return {"count": len(timestamps), "mean_interval_ms": statistics.fmean(intervals),
           "jitter_ms": statistics.pstdev(intervals) if len(intervals) > 1 else 0.0,
           "intervals_ms": intervals}


# --------------------------------------------------------------------- #
# 8. Session control / Security access
# --------------------------------------------------------------------- #

def session_and_security_sequences(diag_events: List[DiagEvent]) -> Dict[str, Any]:
    sessions = []
    security = []
    pending_seed: Dict[Tuple[int, int], Tuple[int, int]] = {}  # (channel,sub) -> (t_us, can_id)
    for ev in diag_events:
        if ev.uds is None:
            continue
        m = ev.uds
        if m.sid == 0x10 and not m.is_response and not m.is_negative:
            sessions.append({"t_us": ev.t_us, "channel_id": ev.channel_id,
                             "session_type": m.sub_function,
                             "session_name": dec.UDS_SESSION_TYPES.get(m.sub_function, "0x%02X" % (m.sub_function or 0))})
        if m.sid == 0x27 and not m.is_negative:
            if dec.uds_is_security_seed_request(m) and ev.is_tx:
                pending_seed[(ev.channel_id, m.sub_function)] = (ev.t_us, ev.payload)
            elif m.is_response and m.sub_function is not None and (m.sub_function % 2 == 1):
                key = (ev.channel_id, m.sub_function)
                seed_info = pending_seed.get(key)
                seed_hex = seed_info[1][2:].hex() if seed_info else None
                security.append({"t_us": ev.t_us, "channel_id": ev.channel_id,
                                 "sub_function": m.sub_function, "kind": "seed",
                                 "seed_hex": ev.payload[2:].hex()})
            elif dec.uds_is_security_key_send(m) and ev.is_tx:
                security.append({"t_us": ev.t_us, "channel_id": ev.channel_id,
                                 "sub_function": m.sub_function, "kind": "key",
                                 "key_hex": ev.payload[2:].hex()})
    return {"sessions": sessions, "security_exchanges": security}


# --------------------------------------------------------------------- #
# 9. Карта возможностей ЭБУ
# --------------------------------------------------------------------- #

def ecu_capability_map(diag_events: List[DiagEvent]) -> Dict[str, Any]:
    by_pair: Dict[Tuple[int, int], Dict[str, Any]] = {}

    def pair_key(ev: DiagEvent) -> Optional[Tuple[int, int]]:
        if ev.can_id is None:
            return None
        info = dec.classify_can_id(ev.can_id, is_29bit=False)
        if info.is_uds_physical_request:
            return (ev.can_id, info.likely_pair_id)
        if info.is_uds_physical_response:
            return (info.likely_pair_id, ev.can_id)
        return None

    for ev in diag_events:
        if ev.uds is None:
            continue
        key = pair_key(ev)
        if key is None:
            continue
        entry = by_pair.setdefault(key, {
            "request_can_id": key[0], "response_can_id": key[1],
            "supported_sids": set(), "supported_dids": set(),
            "nrc_by_sid": {}, "rejected_sids": set(),
        })
        m = ev.uds
        if ev.is_tx:
            entry["supported_sids"].add(m.sid) if not m.is_negative else None
            if m.sid == 0x22 and m.sub_function is not None and len(ev.payload) >= 3:
                did = int.from_bytes(ev.payload[1:3], "big")
                entry.setdefault("_requested_dids", set()).add(did)
        else:
            if m.is_negative:
                entry["rejected_sids"].add(m.sid)
                entry["nrc_by_sid"].setdefault(m.sid, set()).add(m.nrc)
            elif m.sid == 0x22 and len(ev.payload) >= 3:
                did = int.from_bytes(ev.payload[1:3], "big")
                entry["supported_dids"].add(did)

    out = []
    for key, entry in by_pair.items():
        out.append({
            "request_can_id": entry["request_can_id"], "response_can_id": entry["response_can_id"],
            "supported_sids": sorted(entry["supported_sids"]),
            "supported_dids": sorted(entry["supported_dids"]),
            "rejected_sids": sorted(entry["rejected_sids"]),
            "nrc_by_sid": {sid: sorted(nrcs) for sid, nrcs in entry["nrc_by_sid"].items()},
        })
    return {"ecu_pairs": out}


# --------------------------------------------------------------------- #
# Главная точка входа
# --------------------------------------------------------------------- #

def analyze(host_log: LogFile, dev_log: Optional[LogFile] = None) -> Dict[str, Any]:
    channel_protocols = build_channel_protocol_map(host_log)
    diag_events = extract_diag_events(host_log, channel_protocols)

    report: Dict[str, Any] = {
        "producer": host_log.header.producer,
        "pid": host_log.header.pid,
        "channels": {str(cid): dec.sym_protocol(pid) for cid, pid in channel_protocols.items()},
        "baud_rate": detect_baud_rate(host_log),
        "isotp": isotp_params(host_log),
        "kline_timing": kline_timing(host_log),
        "request_response_latency": request_response_latency(diag_events),
        "tester_present": tester_present_periodicity(diag_events),
        "diag_message_count": len(diag_events),
    }
    report.update(session_and_security_sequences(diag_events))
    report.update(ecu_capability_map(diag_events))
    return report


def _cli_main(argv: Optional[List[str]] = None) -> int:
    import argparse
    import json
    from pathlib import Path
    from vci_log import load_log

    ap = argparse.ArgumentParser(description="Извлечение параметров из лога VCI")
    ap.add_argument("logfile")
    ap.add_argument("--device-log", default=None)
    ap.add_argument("-o", "--output", default=None, help="записать JSON в файл")
    args = ap.parse_args(argv)

    host_log = load_log(args.logfile)
    dev_log = load_log(args.device_log) if args.device_log else None
    report = analyze(host_log, dev_log)
    text = json.dumps(report, indent=2, ensure_ascii=False, default=str)
    if args.output:
        Path(args.output).write_text(text, encoding="utf-8")
    else:
        print(text)
    return 0


if __name__ == "__main__":
    sys.exit(_cli_main())
