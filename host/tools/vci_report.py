#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_report.py -- генерация Markdown/HTML/JSON-отчёта по захваченной сессии VCI.

Потребляет JSON timeline (из vci_log.py --json) и dict параметров
(из vci_params.analyze / vci_params.py). См. docs/protocol/capture_workflow.md.
"""
from __future__ import annotations

import argparse
import html
import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vci_decode as dec  # noqa: E402


def to_jsonable(obj: Any) -> Any:
    """Приводит результат vci_params.analyze к JSON-сериализуемому виду."""
    if isinstance(obj, set):
        return sorted(obj)
    if isinstance(obj, dict):
        return {k: to_jsonable(v) for k, v in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [to_jsonable(v) for v in obj]
    return obj


def _load_json(path: str) -> Any:
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def _init_sequence(timeline: List[Dict[str, Any]]) -> List[str]:
    lines = []
    for ev in timeline:
        if ev.get("type_name") not in ("API_ENTER", "API_EXIT"):
            continue
        api = ev.get("fields", {}).get("api_name", "?")
        if ev["type_name"] == "API_ENTER":
            lines.append("→ %s" % api)
        else:
            st = ev.get("fields", {}).get("status", 0)
            lines.append("← %s (%s)" % (api, dec.sym_error(st)))
    return lines


def render_markdown(timeline: List[Dict[str, Any]], params: Dict[str, Any]) -> str:
    parts = ["# Отчёт VCI-сессии", ""]
    parts.append("## Метаданные")
    parts.append("- producer: `%s`" % params.get("producer", "?"))
    parts.append("- pid: `%s`" % params.get("pid", "?"))
    parts.append("- каналы: `%s`" % params.get("channels", {}))
    parts.append("")

    parts.append("## Последовательность инициализации")
    for line in _init_sequence(timeline):
        parts.append("- %s" % line)
    parts.append("")

    parts.append("## Скорость шины")
    br = params.get("baud_rate", {})
    parts.append("- настроена: `%s` bps" % br.get("configured_bps"))
    parts.append("- наблюдаемая: `%s` bps" % br.get("observed_bps"))
    parts.append("")

    parts.append("## ISO-TP параметры")
    isotp = params.get("isotp", {})
    parts.append("```json")
    parts.append(json.dumps(isotp, ensure_ascii=False, indent=2))
    parts.append("```")
    parts.append("")

    parts.append("## K-line тайминги")
    parts.append("```json")
    parts.append(json.dumps(params.get("kline_timing", {}), ensure_ascii=False, indent=2))
    parts.append("```")
    parts.append("")

    parts.append("## Тайминги запрос→ответ")
    parts.append("```json")
    parts.append(json.dumps(params.get("request_response_latency", {}), ensure_ascii=False, indent=2))
    parts.append("```")
    parts.append("")

    parts.append("## TesterPresent")
    parts.append("```json")
    parts.append(json.dumps(params.get("tester_present", {}), ensure_ascii=False, indent=2))
    parts.append("```")
    parts.append("")

    parts.append("## Session control")
    for s in params.get("sessions", []):
        parts.append("- t=%d session=0x%02X (%s)" % (
            s.get("t_us", 0), s.get("session_type", 0), s.get("session_name", "?")))
    parts.append("")

    parts.append("## Security Access")
    parts.append("> Записи seed/key приводятся как сырые байты **без** попытки расшифровки.")
    for ex in params.get("security_exchanges", []):
        if ex.get("kind") == "seed":
            parts.append("- seed sub=0x%02X: `%s`" % (ex.get("sub_function", 0), ex.get("seed_hex", "")))
        elif ex.get("kind") == "key":
            parts.append("- key sub=0x%02X: `%s`" % (ex.get("sub_function", 0), ex.get("key_hex", "")))
    parts.append("")

    parts.append("## Карта возможностей ECU")
    for pair in params.get("ecu_pairs", []):
        parts.append("### CAN 0x%03X → 0x%03X" % (pair.get("request_can_id", 0),
                                                    pair.get("response_can_id", 0)))
        parts.append("- SID: `%s`" % pair.get("supported_sids", []))
        parts.append("- DID: `%s`" % pair.get("supported_dids", []))
        if pair.get("rejected_sids"):
            parts.append("- отклонённые SID: `%s`" % pair.get("rejected_sids"))
        parts.append("")

    return "\n".join(parts)


def render_html(md_text: str, params: Dict[str, Any]) -> str:
    body = []
    for line in md_text.splitlines():
        if line.startswith("# "):
            body.append("<h1>%s</h1>" % html.escape(line[2:]))
        elif line.startswith("## "):
            body.append("<h2>%s</h2>" % html.escape(line[3:]))
        elif line.startswith("### "):
            body.append("<h3>%s</h3>" % html.escape(line[4:]))
        elif line.startswith("- "):
            body.append("<li>%s</li>" % html.escape(line[2:]))
        elif line.startswith("```"):
            continue
        elif line.strip() == "":
            body.append("<br/>")
        else:
            body.append("<p>%s</p>" % html.escape(line))
    return ("<!DOCTYPE html><html><head><meta charset='utf-8'>"
            "<title>Отчёт VCI</title></head><body>%s</body></html>" % "\n".join(body))


def write_reports(out_prefix: str, timeline: List[Dict[str, Any]], params: Dict[str, Any]) -> None:
    params_clean = to_jsonable(params)
    md = render_markdown(timeline, params_clean)
    Path(out_prefix + ".md").write_text(md, encoding="utf-8")
    Path(out_prefix + ".html").write_text(render_html(md, params_clean), encoding="utf-8")
    Path(out_prefix + ".json").write_text(
        json.dumps({"params": params_clean, "timeline_count": len(timeline)},
                   ensure_ascii=False, indent=2),
        encoding="utf-8")


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Генерация отчёта VCI (MD/HTML/JSON)")
    ap.add_argument("timeline_json", help="JSON timeline из vci_log.py --json")
    ap.add_argument("params_json", help="JSON параметров из vci_params.py")
    ap.add_argument("-o", "--output", required=True, help="префикс выходных файлов")
    args = ap.parse_args(argv)

    timeline = _load_json(args.timeline_json)
    params = _load_json(args.params_json)
    write_reports(args.output, timeline, params)
    print("Записано: %s.{md,html,json}" % args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
