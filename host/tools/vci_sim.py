#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_sim.py -- симулятор устройства VCI-Link v1 поверх TCP.

Реализует протокол из docs/protocol/vci_link_v1.md и минимальную эмуляцию
ЭБУ по ISO-TP/UDS для регрессионных тестов host/tests/run_all.py и
разработки host/j2534dll без физического STM32.

Для протокола ISO15765 J2534 передаёт уже реассемблированный UDS-payload
(см. docs/protocol/j2534_notes.md §6); симулятор отвечает на уровне UDS,
упаковывая ответ обратно в PASSTHRU_MSG с CAN ID.
"""
from __future__ import annotations

import argparse
import socket
import struct
import sys
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
from vci_wire import (  # noqa: E402
    EVT_MSG_RX, EVT_STATUS, FLAG_IS_EVENT, FLAG_IS_RESPONSE, FrameParser,
    MSG_CLOSE, MSG_CONNECT, MSG_DISCONNECT, MSG_GET_LAST_ERROR, MSG_IOCTL,
    MSG_LOG_CONTROL, MSG_OPEN, MSG_READ_MSGS_CFG, MSG_READ_VERSION,
    MSG_SELF_TEST, MSG_SET_PROG_VOLTAGE, MSG_START_FILTER, MSG_START_PERIODIC,
    MSG_STOP_FILTER, MSG_STOP_PERIODIC, MSG_TIME_SYNC, MSG_WRITE_MSGS,
    Reassembler, WireMsg, Writer, Reader, UnderflowError,
    frame_build,
)

STATUS_NOERROR_U32 = 0
ERR_INVALID_PROTOCOL_ID = 3
ERR_INVALID_CHANNEL_ID = 2
ERR_INVALID_DEVICE_ID = 0x1A
ERR_FAILED = 7
ERR_INVALID_IOCTL_VALUE = 5

ISO15765 = 0x00000006
CAN = 0x00000005
ISO14230 = 0x00000004

GET_CONFIG = 0x01
SET_CONFIG = 0x02
READ_VBATT = 0x03
DATA_RATE = 0x01
ISO15765_BS = 0x1E
ISO15765_STMIN = 0x1F

DEFAULT_REQ_CAN = 0x7E0
DEFAULT_RSP_CAN = 0x7E8


def mono_us() -> int:
    return int(time.monotonic() * 1_000_000)


@dataclass
class FilterSlot:
    filter_id: int
    filter_type: int
    mask: WireMsg
    pattern: WireMsg
    flow_control: Optional[WireMsg] = None


@dataclass
class Channel:
    channel_id: int
    device_id: int
    protocol_id: int
    flags: int
    baudrate: int
    config: Dict[int, int] = field(default_factory=dict)
    filters: Dict[int, FilterSlot] = field(default_factory=dict)
    rx_queue: List[WireMsg] = field(default_factory=list)
    dropped_total: int = 0


class UdsEcu:
    """Минимальный UDS-ЭБУ для тестов (без вычисления security key)."""

    def __init__(self):
        self.session = 0x01
        self.seed_counter = 0xA5
        self.did_data: Dict[int, bytes] = {
            0xF190: b"VCI-SIM-ECU-1.0",
            0x0100: b"\x01\x02\x03\x04",
            0xF187: b"STM32F105-VCI",
        }

    def handle(self, payload: bytes) -> bytes:
        if not payload:
            return bytes([0x7F, 0x00, 0x13])
        sid = payload[0]
        if sid == 0x10 and len(payload) >= 2:
            self.session = payload[1]
            return bytes([0x50, payload[1]])
        if sid == 0x3E:
            sub = payload[1] if len(payload) > 1 else 0x00
            return bytes([0x7E, sub])
        if sid == 0x22 and len(payload) >= 3:
            did = (payload[1] << 8) | payload[2]
            if did in self.did_data:
                return bytes([0x62, payload[1], payload[2]]) + self.did_data[did]
            return bytes([0x7F, 0x22, 0x31])
        if sid == 0x27 and len(payload) >= 2:
            sub = payload[1]
            if sub % 2 == 1:
                self.seed_counter = (self.seed_counter * 17 + 3) & 0xFF
                return bytes([0x67, sub, self.seed_counter, self.seed_counter ^ 0x55])
            return bytes([0x67, sub])
        if sid == 0x1A and len(payload) >= 2:
            return bytes([0x5A, payload[1]]) + b"SIM"
        return bytes([0x7F, sid, 0x11])


class VciDevice:
    def __init__(self, firmware_version: str = "1.0.0-sim"):
        self.firmware_version = firmware_version
        self.device_id = 1
        self.next_channel_id = 1
        self.next_filter_id = 1
        self.next_periodic_id = 1
        self.channels: Dict[int, Channel] = {}
        self.device_open = False
        self.ecu = UdsEcu()
        self.log_enabled = False
        self.log_level = 0
        self.device_error_text = ""
        self.event_seq = 1
        self._lock = threading.Lock()

    def _response(self, msg_type: int, seq: int, body: bytes) -> bytes:
        return frame_build(FLAG_IS_RESPONSE, seq, msg_type, body)

    def _status_ok(self, extra: bytes = b"") -> bytes:
        w = Writer()
        w.u32(STATUS_NOERROR_U32)
        w.bytes_raw(extra)
        return w.getvalue()

    def _status(self, code: int, extra: bytes = b"") -> bytes:
        w = Writer()
        w.u32(code)
        w.bytes_raw(extra)
        return w.getvalue()

    def _emit_event(self, sock: socket.socket, msg_type: int, payload: bytes) -> None:
        seq = self.event_seq
        self.event_seq = (self.event_seq + 1) & 0xFFFF
        sock.sendall(frame_build(FLAG_IS_EVENT, seq, msg_type, payload))

    def _emit_msg_rx(self, sock: socket.socket, channel_id: int, msg: WireMsg) -> None:
        w = Writer()
        w.u32(channel_id)
        w.bytes_raw(msg.serialize())
        self._emit_event(sock, EVT_MSG_RX, w.getvalue())

    def _make_can_msg(self, protocol_id: int, can_id: int, payload: bytes,
                      tx_flags: int = 0) -> WireMsg:
        data = struct.pack(">I", can_id & 0xFFFFFFFF) + payload
        return WireMsg(protocol_id=protocol_id, rx_status=0, tx_flags=tx_flags,
                       timestamp_us=mono_us() & 0xFFFFFFFF, data=data)

    def _process_iso15765_tx(self, sock: socket.socket, ch: Channel, msg: WireMsg) -> None:
        if len(msg.data) < 4:
            return
        req_can = struct.unpack(">I", msg.data[0:4])[0]
        uds_req = msg.data[4:]
        uds_resp = self.ecu.handle(uds_req)
        rsp_can = DEFAULT_RSP_CAN if req_can == DEFAULT_REQ_CAN else req_can + 8
        rx = self._make_can_msg(ch.protocol_id, rsp_can, uds_resp)
        ch.rx_queue.append(rx)
        self._emit_msg_rx(sock, ch.channel_id, rx)

    def _process_can_tx(self, sock: socket.socket, ch: Channel, msg: WireMsg) -> None:
        if len(msg.data) < 4:
            return
        can_id = struct.unpack(">I", msg.data[0:4])[0]
        frame_data = msg.data[4:]
        if len(frame_data) >= 1:
            pci = frame_data[0] >> 4
            if pci == 0 and len(frame_data) >= 2:
                uds = frame_data[1:]
                uds_resp = self.ecu.handle(uds)
                sf = bytes([0x00 | (len(uds_resp) & 0x0F)]) + uds_resp
                rx = self._make_can_msg(CAN, can_id + 8, sf)
                ch.rx_queue.append(rx)
                self._emit_msg_rx(sock, ch.channel_id, rx)

    def handle_request(self, sock: socket.socket, msg_type: int, seq: int, payload: bytes) -> bytes:
        try:
            return self._dispatch(sock, msg_type, seq, payload)
        except UnderflowError:
            return self._response(msg_type, seq, self._status(ERR_FAILED))

    def _dispatch(self, sock: socket.socket, msg_type: int, seq: int, payload: bytes) -> bytes:
        if msg_type == MSG_OPEN:
            r = Reader(payload)
            name = r.str_u16()
            self.device_open = True
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u32(self.device_id)
            w.str_u16(self.firmware_version)
            return self._response(MSG_OPEN, seq, w.getvalue())

        if msg_type == MSG_CLOSE:
            r = Reader(payload)
            dev_id = r.u32()
            if dev_id != self.device_id:
                return self._response(MSG_CLOSE, seq, self._status(ERR_INVALID_DEVICE_ID))
            self.device_open = False
            self.channels.clear()
            return self._response(MSG_CLOSE, seq, self._status_ok())

        if msg_type == MSG_CONNECT:
            r = Reader(payload)
            dev_id = r.u32()
            protocol_id = r.u32()
            flags = r.u32()
            baudrate = r.u32()
            if dev_id != self.device_id or not self.device_open:
                return self._response(MSG_CONNECT, seq, self._status(ERR_INVALID_DEVICE_ID))
            if protocol_id not in (ISO15765, CAN, ISO14230):
                return self._response(MSG_CONNECT, seq, self._status(ERR_INVALID_PROTOCOL_ID))
            cid = self.next_channel_id
            self.next_channel_id += 1
            ch = Channel(cid, dev_id, protocol_id, flags, baudrate)
            ch.config[DATA_RATE] = baudrate
            ch.config[ISO15765_BS] = 0
            ch.config[ISO15765_STMIN] = 0
            self.channels[cid] = ch
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u32(cid)
            return self._response(MSG_CONNECT, seq, w.getvalue())

        if msg_type == MSG_DISCONNECT:
            r = Reader(payload)
            cid = r.u32()
            if cid not in self.channels:
                return self._response(MSG_DISCONNECT, seq, self._status(ERR_INVALID_CHANNEL_ID))
            del self.channels[cid]
            return self._response(MSG_DISCONNECT, seq, self._status_ok())

        if msg_type == MSG_READ_MSGS_CFG:
            r = Reader(payload)
            cid = r.u32()
            max_flush = r.u32()
            ch = self.channels.get(cid)
            if not ch:
                return self._response(MSG_READ_MSGS_CFG, seq, self._status(ERR_INVALID_CHANNEL_ID))
            flushed = 0
            while max_flush and ch.rx_queue:
                self._emit_msg_rx(sock, cid, ch.rx_queue.pop(0))
                flushed += 1
                max_flush -= 1
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u32(len(ch.rx_queue))
            w.u32(ch.dropped_total)
            return self._response(MSG_READ_MSGS_CFG, seq, w.getvalue())

        if msg_type == MSG_WRITE_MSGS:
            r = Reader(payload)
            cid = r.u32()
            _timeout = r.u32()
            count = r.u32()
            ch = self.channels.get(cid)
            if not ch:
                return self._response(MSG_WRITE_MSGS, seq, self._status(ERR_INVALID_CHANNEL_ID))
            sent = 0
            for _ in range(count):
                msg, consumed = WireMsg.parse(payload, r.pos)
                r.pos += consumed
                if ch.protocol_id == ISO15765:
                    self._process_iso15765_tx(sock, ch, msg)
                elif ch.protocol_id == CAN:
                    self._process_can_tx(sock, ch, msg)
                sent += 1
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u32(sent)
            return self._response(MSG_WRITE_MSGS, seq, w.getvalue())

        if msg_type == MSG_START_FILTER:
            r = Reader(payload)
            cid = r.u32()
            filter_type = r.u32()
            ch = self.channels.get(cid)
            if not ch:
                return self._response(MSG_START_FILTER, seq, self._status(ERR_INVALID_CHANNEL_ID))
            mask, n1 = WireMsg.parse(payload, r.pos)
            r.pos += n1
            pattern, n2 = WireMsg.parse(payload, r.pos)
            r.pos += n2
            has_fc = r.u8()
            flow = None
            if has_fc:
                flow, n3 = WireMsg.parse(payload, r.pos)
                r.pos += n3
            fid = self.next_filter_id
            self.next_filter_id += 1
            ch.filters[fid] = FilterSlot(fid, filter_type, mask, pattern, flow)
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u32(fid)
            return self._response(MSG_START_FILTER, seq, w.getvalue())

        if msg_type == MSG_STOP_FILTER:
            r = Reader(payload)
            cid = r.u32()
            fid = r.u32()
            ch = self.channels.get(cid)
            if not ch or fid not in ch.filters:
                return self._response(MSG_STOP_FILTER, seq, self._status(ERR_INVALID_CHANNEL_ID))
            del ch.filters[fid]
            return self._response(MSG_STOP_FILTER, seq, self._status_ok())

        if msg_type == MSG_START_PERIODIC:
            r = Reader(payload)
            cid = r.u32()
            _interval = r.u32()
            ch = self.channels.get(cid)
            if not ch:
                return self._response(MSG_START_PERIODIC, seq, self._status(ERR_INVALID_CHANNEL_ID))
            pid = self.next_periodic_id
            self.next_periodic_id += 1
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u32(pid)
            return self._response(MSG_START_PERIODIC, seq, w.getvalue())

        if msg_type == MSG_STOP_PERIODIC:
            return self._response(MSG_STOP_PERIODIC, seq, self._status_ok())

        if msg_type == MSG_SET_PROG_VOLTAGE:
            return self._response(MSG_SET_PROG_VOLTAGE, seq, self._status_ok())

        if msg_type == MSG_READ_VERSION:
            r = Reader(payload)
            dev_id = r.u32()
            if dev_id != self.device_id:
                return self._response(MSG_READ_VERSION, seq, self._status(ERR_INVALID_DEVICE_ID))
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.str_u16(self.firmware_version)
            return self._response(MSG_READ_VERSION, seq, w.getvalue())

        if msg_type == MSG_IOCTL:
            return self._handle_ioctl(seq, payload)

        if msg_type == MSG_GET_LAST_ERROR:
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.str_u16(self.device_error_text)
            return self._response(MSG_GET_LAST_ERROR, seq, w.getvalue())

        if msg_type == MSG_TIME_SYNC:
            r = Reader(payload)
            host_t0 = r.u64()
            dev_rx = mono_us()
            time.sleep(0.001)
            dev_tx = mono_us()
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u64(dev_rx)
            w.u64(dev_tx)
            return self._response(MSG_TIME_SYNC, seq, w.getvalue())

        if msg_type == MSG_LOG_CONTROL:
            r = Reader(payload)
            self.log_enabled = bool(r.u8())
            self.log_level = r.u32()
            return self._response(MSG_LOG_CONTROL, seq, self._status_ok())

        if msg_type == MSG_SELF_TEST:
            w = Writer()
            w.u32(STATUS_NOERROR_U32)
            w.u32(int(time.monotonic() * 1000) & 0xFFFFFFFF)
            w.u32(48 * 1024)
            w.u32(0)
            w.u32(0)
            w.u32(0)
            w.u32(0)
            return self._response(MSG_SELF_TEST, seq, w.getvalue())

        return self._response(msg_type, seq, self._status(ERR_FAILED))

    def _handle_ioctl(self, seq: int, payload: bytes) -> bytes:
        r = Reader(payload)
        cid = r.u32()
        ioctl_id = r.u32()
        plen = r.u32()
        iopayload = r.bytes_raw(plen) if plen else b""
        ch = self.channels.get(cid)
        if not ch and ioctl_id not in (READ_VBATT,):
            return self._response(MSG_IOCTL, seq, self._status(ERR_INVALID_CHANNEL_ID))

        if ioctl_id == SET_CONFIG:
            ir = Reader(iopayload)
            count = ir.u32()
            for _ in range(count):
                pid = ir.u32()
                val = ir.u32()
                ch.config[pid] = val
            return self._response(MSG_IOCTL, seq, self._status_ok())

        if ioctl_id == GET_CONFIG:
            ir = Reader(iopayload)
            count = ir.u32()
            pairs = []
            for _ in range(count):
                pid = ir.u32()
                pairs.append((pid, ch.config.get(pid, 0)))
            body = Writer()
            body.u32(len(pairs))
            for pid, val in pairs:
                body.u32(pid).u32(val)
            blob = body.getvalue()
            out = Writer()
            out.u32(STATUS_NOERROR_U32)
            out.u32(len(blob))
            out.bytes_raw(blob)
            return self._response(MSG_IOCTL, seq, out.getvalue())

        if ioctl_id == READ_VBATT:
            out = Writer()
            out.u32(STATUS_NOERROR_U32)
            out.u32(4)
            out.u32(12500)
            return self._response(MSG_IOCTL, seq, out.getvalue())

        if ioctl_id in (0x07, 0x08, 0x09, 0x0A, 0x0B):
            return self._response(MSG_IOCTL, seq, self._status_ok())

        return self._response(MSG_IOCTL, seq, self._status(ERR_INVALID_IOCTL_VALUE))


class ClientHandler(threading.Thread):
    def __init__(self, conn: socket.socket, addr: Tuple[str, int], device: VciDevice):
        super().__init__(daemon=True)
        self.conn = conn
        self.addr = addr
        self.device = device
        self.parser = FrameParser()
        self.reasm = Reassembler()

    def run(self) -> None:
        try:
            while True:
                data = self.conn.recv(4096)
                if not data:
                    break
                self.parser.push(data)
                while True:
                    frame = self.parser.next_frame()
                    if frame is None:
                        break
                    result = self.reasm.feed(frame)
                    if result is None:
                        continue
                    _flags, seq, pl = result
                    if frame.flags & (FLAG_IS_RESPONSE | FLAG_IS_EVENT):
                        continue
                    resp = self.device.handle_request(self.conn, frame.msg_type, seq, pl)
                    self.conn.sendall(resp)
        except (ConnectionResetError, BrokenPipeError, OSError):
            pass
        finally:
            try:
                self.conn.close()
            except OSError:
                pass


class VciSimServer:
    def __init__(self, host: str, port: int, firmware_version: str):
        self.host = host
        self.port = port
        self.device = VciDevice(firmware_version)
        self._sock: Optional[socket.socket] = None
        self._heartbeat: Optional[threading.Thread] = None
        self._running = False

    def start(self) -> None:
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._sock.bind((self.host, self.port))
        self._sock.listen(4)
        self._running = True
        self._heartbeat = threading.Thread(target=self._heartbeat_loop, daemon=True)
        self._heartbeat.start()

    def _heartbeat_loop(self) -> None:
        while self._running:
            time.sleep(3.0)
            # heartbeat отправляется активным клиентам через ClientHandler при необходимости

    def serve_forever(self) -> None:
        assert self._sock is not None
        while self._running:
            conn, addr = self._sock.accept()
            ClientHandler(conn, addr, self.device).start()

    def close(self) -> None:
        self._running = False
        if self._sock:
            self._sock.close()


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Симулятор VCI-Link v1 (TCP)")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=35000)
    ap.add_argument("--firmware-version", default="1.0.0-sim")
    args = ap.parse_args(argv)

    srv = VciSimServer(args.host, args.port, args.firmware_version)
    srv.start()
    print("vci_sim: слушаю %s:%d (Ctrl+C для остановки)" % (args.host, args.port), flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    srv.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
