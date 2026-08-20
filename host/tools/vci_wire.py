#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_wire.py -- низкоуровневый кодек протокола VCI-Link v1 на Python.

Зеркалирует побайтно `host/common/include/vci_link.h` и
`host/common/src/vci_link.c`. Авторитетная спецификация --
docs/protocol/vci_link_v1.md. Используется всеми остальными инструментами
(`vci_log.py`, `vci_sim.py`, `vci_replay.py`), чтобы не дублировать разбор
кадров и сериализацию `PASSTHRU_MSG` в каждом из них.

Модуль не содержит побочных эффектов ввода-вывода -- только структуры
данных и функции кодирования/декодирования.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

# --------------------------------------------------------------------- #
# Транспортный кадр (см. vci_link_v1.md §2)
# --------------------------------------------------------------------- #

SYNC0 = 0x55
SYNC1 = 0xAA
FRAME_HEADER_SIZE = 8
FRAME_CRC_SIZE = 2
FRAME_OVERHEAD = FRAME_HEADER_SIZE + FRAME_CRC_SIZE
MAX_PAYLOAD = 4096
MAX_FRAME = MAX_PAYLOAD + FRAME_OVERHEAD

FLAG_IS_RESPONSE = 0x01
FLAG_IS_EVENT = 0x02
FLAG_MORE_FRAGMENTS = 0x04

# msg_type: запросы
MSG_OPEN = 0x01
MSG_CLOSE = 0x02
MSG_CONNECT = 0x03
MSG_DISCONNECT = 0x04
MSG_READ_MSGS_CFG = 0x05
MSG_WRITE_MSGS = 0x06
MSG_START_PERIODIC = 0x07
MSG_STOP_PERIODIC = 0x08
MSG_START_FILTER = 0x09
MSG_STOP_FILTER = 0x0A
MSG_SET_PROG_VOLTAGE = 0x0B
MSG_READ_VERSION = 0x0C
MSG_IOCTL = 0x0D
MSG_GET_LAST_ERROR = 0x0E
MSG_TIME_SYNC = 0x0F
MSG_LOG_CONTROL = 0x10
MSG_ANALYZER_QUERY = 0x11
MSG_SELF_TEST = 0x12
MSG_ENTER_BOOTLOADER = 0x13

# msg_type: события (flags.IS_EVENT)
EVT_MSG_RX = 0xE0
EVT_LOG_RECORD = 0xE1
EVT_STATUS = 0xE2
EVT_ANALYZER_UPDATE = 0xE3

BOOTLOADER_MAGIC = 0xB00710AD

MSG_TYPE_NAMES = {
    MSG_OPEN: "OPEN", MSG_CLOSE: "CLOSE", MSG_CONNECT: "CONNECT",
    MSG_DISCONNECT: "DISCONNECT", MSG_READ_MSGS_CFG: "READ_MSGS_CFG",
    MSG_WRITE_MSGS: "WRITE_MSGS", MSG_START_PERIODIC: "START_PERIODIC",
    MSG_STOP_PERIODIC: "STOP_PERIODIC", MSG_START_FILTER: "START_FILTER",
    MSG_STOP_FILTER: "STOP_FILTER", MSG_SET_PROG_VOLTAGE: "SET_PROG_VOLTAGE",
    MSG_READ_VERSION: "READ_VERSION", MSG_IOCTL: "IOCTL",
    MSG_GET_LAST_ERROR: "GET_LAST_ERROR", MSG_TIME_SYNC: "TIME_SYNC",
    MSG_LOG_CONTROL: "LOG_CONTROL", MSG_ANALYZER_QUERY: "ANALYZER_QUERY",
    MSG_SELF_TEST: "SELF_TEST", MSG_ENTER_BOOTLOADER: "ENTER_BOOTLOADER",
    EVT_MSG_RX: "EVT_MSG_RX", EVT_LOG_RECORD: "EVT_LOG_RECORD",
    EVT_STATUS: "EVT_STATUS", EVT_ANALYZER_UPDATE: "EVT_ANALYZER_UPDATE",
}


def msg_type_name(msg_type: int) -> str:
    return MSG_TYPE_NAMES.get(msg_type, "0x%02X" % msg_type)


# --------------------------------------------------------------------- #
# CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, без реверсов, xorout 0
# --------------------------------------------------------------------- #

def crc16_ccitt_false(data: bytes, crc: int = 0xFFFF) -> int:
    for b in data:
        crc ^= (b << 8)
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc & 0xFFFF


# --------------------------------------------------------------------- #
# Сборка / разбор кадров
# --------------------------------------------------------------------- #

def frame_build(flags: int, seq: int, msg_type: int, payload: bytes) -> bytes:
    """Собирает один физический кадр VCI-Link (без учёта фрагментации)."""
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("payload превышает MAX_PAYLOAD (%d > %d)" % (len(payload), MAX_PAYLOAD))
    head = struct.pack("<BBBHBH", SYNC0, SYNC1, flags & 0xFF, seq & 0xFFFF,
                       msg_type & 0xFF, len(payload))
    # CRC считается по flags..payload, т.е. без sync (первые 2 байта head).
    crc_region = head[2:] + payload
    crc = crc16_ccitt_false(crc_region)
    return head + payload + struct.pack("<H", crc)


def frame_build_fragmented(flags_base: int, seq: int, msg_type: int, payload: bytes) -> List[bytes]:
    """Разбивает логическое сообщение на кадры, если оно больше MAX_PAYLOAD
    (docs/protocol/vci_link_v1.md §2.3)."""
    frames = []
    sent = 0
    n = len(payload)
    if n == 0:
        return [frame_build(flags_base, seq, msg_type, b"")]
    while sent < n:
        chunk = payload[sent:sent + MAX_PAYLOAD]
        flags = flags_base
        if sent + len(chunk) < n:
            flags |= FLAG_MORE_FRAGMENTS
        frames.append(frame_build(flags, seq, msg_type, chunk))
        sent += len(chunk)
    return frames


@dataclass
class Frame:
    flags: int
    seq: int
    msg_type: int
    payload: bytes

    @property
    def is_response(self) -> bool:
        return bool(self.flags & FLAG_IS_RESPONSE)

    @property
    def is_event(self) -> bool:
        return bool(self.flags & FLAG_IS_EVENT)

    @property
    def more_fragments(self) -> bool:
        return bool(self.flags & FLAG_MORE_FRAGMENTS)


class ParseError(Exception):
    """CRC не сошёлся либо длина вне диапазона -- кадр отброшен, поток
    ресинхронизируется (не является фатальной ошибкой транспорта)."""


class FrameParser:
    """Инкрементальный разбор потока байт в кадры VCI-Link v1.

    Зеркалирует `vci_parser` из vci_link.c: побайтовый поиск sync,
    отбрасывание кадров с плохим CRC/длиной, статистика ресинхронизации.
    """

    def __init__(self):
        self._buf = bytearray()
        self.stat_frames = 0
        self.stat_crc_errors = 0
        self.stat_resync_bytes = 0

    def push(self, data: bytes) -> None:
        self._buf.extend(data)

    def __iter__(self):
        return self

    def __next__(self) -> Frame:
        f = self.next_frame()
        if f is None:
            raise StopIteration
        return f

    def next_frame(self) -> Optional[Frame]:
        """Возвращает следующий валидный кадр или None, если данных пока
        недостаточно. Кадры с плохим CRC/длиной пропускаются молча (как
        в референсной реализации), счётчики обновляются."""
        while True:
            # найти sync
            idx = self._buf.find(bytes([SYNC0, SYNC1]))
            if idx < 0:
                if len(self._buf) > 1:
                    self.stat_resync_bytes += len(self._buf) - 1
                    del self._buf[:-1]
                return None
            if idx > 0:
                self.stat_resync_bytes += idx
                del self._buf[:idx]

            if len(self._buf) < FRAME_HEADER_SIZE:
                return None
            flags, seq, msg_type, plen = struct.unpack_from("<BHBH", self._buf, 2)
            if plen > MAX_PAYLOAD:
                # плохая длина -- ресинхронизация побайтовым поиском следующего sync
                self.stat_crc_errors += 1
                del self._buf[:2]
                self.stat_resync_bytes += 2
                continue
            total = FRAME_HEADER_SIZE + plen + FRAME_CRC_SIZE
            if len(self._buf) < total:
                return None
            payload = bytes(self._buf[FRAME_HEADER_SIZE:FRAME_HEADER_SIZE + plen])
            (crc_rx,) = struct.unpack_from("<H", self._buf, FRAME_HEADER_SIZE + plen)
            crc_calc = crc16_ccitt_false(bytes(self._buf[2:FRAME_HEADER_SIZE]) + payload)
            if crc_rx != crc_calc:
                self.stat_crc_errors += 1
                del self._buf[:2]  # сдвиг на 1 sync-пару, дальше поиск заново
                self.stat_resync_bytes += 2
                continue
            del self._buf[:total]
            self.stat_frames += 1
            return Frame(flags=flags, seq=seq, msg_type=msg_type, payload=payload)


class Reassembler:
    """Склеивает фрагментированные логические сообщения (MORE_FRAGMENTS)."""

    def __init__(self):
        self._active = False
        self._msg_type = 0
        self._seq = 0
        self._buf = bytearray()

    def feed(self, frame: Frame) -> Optional[Tuple[int, int, bytes]]:
        """Возвращает (flags_без_MORE, seq, полный_payload), когда логическое
        сообщение полностью собрано, иначе None."""
        if frame.more_fragments:
            if not self._active or self._msg_type != frame.msg_type or self._seq != frame.seq:
                self._active = True
                self._msg_type = frame.msg_type
                self._seq = frame.seq
                self._buf = bytearray()
            self._buf.extend(frame.payload)
            return None
        if self._active and self._msg_type == frame.msg_type and self._seq == frame.seq:
            self._buf.extend(frame.payload)
            full = bytes(self._buf)
            self._active = False
            self._buf = bytearray()
            return (frame.flags, frame.seq, full)
        self._active = False
        self._buf = bytearray()
        return (frame.flags, frame.seq, frame.payload)


# --------------------------------------------------------------------- #
# Writer / Reader -- построение и разбор payload прикладного уровня
# --------------------------------------------------------------------- #

class Writer:
    def __init__(self):
        self._parts: List[bytes] = []

    def u8(self, v: int) -> "Writer":
        self._parts.append(struct.pack("<B", v & 0xFF))
        return self

    def u16(self, v: int) -> "Writer":
        self._parts.append(struct.pack("<H", v & 0xFFFF))
        return self

    def u32(self, v: int) -> "Writer":
        self._parts.append(struct.pack("<I", v & 0xFFFFFFFF))
        return self

    def u64(self, v: int) -> "Writer":
        self._parts.append(struct.pack("<Q", v & 0xFFFFFFFFFFFFFFFF))
        return self

    def i64(self, v: int) -> "Writer":
        self._parts.append(struct.pack("<q", v))
        return self

    def bytes_raw(self, data: bytes) -> "Writer":
        self._parts.append(bytes(data))
        return self

    def str_u16(self, s: str) -> "Writer":
        """u16 length + байты UTF-8 без завершающего нуля (см. §1)."""
        b = s.encode("utf-8") if s else b""
        self.u16(len(b))
        self._parts.append(b)
        return self

    def bytes_u32(self, data: bytes) -> "Writer":
        """u32 length + байты (общий формат байтовых массивов, §1)."""
        self.u32(len(data))
        self._parts.append(bytes(data))
        return self

    def getvalue(self) -> bytes:
        return b"".join(self._parts)


class UnderflowError(Exception):
    pass


class Reader:
    def __init__(self, data: bytes):
        self._data = data
        self.pos = 0

    def remaining(self) -> int:
        return len(self._data) - self.pos

    def _need(self, n: int) -> None:
        if self.remaining() < n:
            raise UnderflowError("нужно %d байт, осталось %d" % (n, self.remaining()))

    def u8(self) -> int:
        self._need(1)
        v = self._data[self.pos]
        self.pos += 1
        return v

    def u16(self) -> int:
        self._need(2)
        v = struct.unpack_from("<H", self._data, self.pos)[0]
        self.pos += 2
        return v

    def u32(self) -> int:
        self._need(4)
        v = struct.unpack_from("<I", self._data, self.pos)[0]
        self.pos += 4
        return v

    def u64(self) -> int:
        self._need(8)
        v = struct.unpack_from("<Q", self._data, self.pos)[0]
        self.pos += 8
        return v

    def i64(self) -> int:
        self._need(8)
        v = struct.unpack_from("<q", self._data, self.pos)[0]
        self.pos += 8
        return v

    def bytes_raw(self, n: int) -> bytes:
        self._need(n)
        v = self._data[self.pos:self.pos + n]
        self.pos += n
        return bytes(v)

    def str_u16(self) -> str:
        n = self.u16()
        return self.bytes_raw(n).decode("utf-8", errors="replace")

    def bytes_u32(self) -> bytes:
        n = self.u32()
        return self.bytes_raw(n)

    def rest(self) -> bytes:
        v = self._data[self.pos:]
        self.pos = len(self._data)
        return bytes(v)


# --------------------------------------------------------------------- #
# Сериализация PASSTHRU_MSG ("wire message", vci_link_v1.md §3)
# --------------------------------------------------------------------- #

WIRE_MSG_HDR_SIZE = 24
WIRE_MSG_MAX_DATA = 4128


@dataclass
class WireMsg:
    protocol_id: int = 0
    rx_status: int = 0
    tx_flags: int = 0
    timestamp_us: int = 0
    data_size: int = 0
    extra_data_index: int = 0
    data: bytes = b""

    def serialize(self) -> bytes:
        w = Writer()
        w.u32(self.protocol_id).u32(self.rx_status).u32(self.tx_flags)
        w.u32(self.timestamp_us).u32(len(self.data)).u32(self.extra_data_index)
        w.bytes_raw(self.data)
        return w.getvalue()

    @staticmethod
    def parse(data: bytes, offset: int = 0) -> Tuple["WireMsg", int]:
        """Возвращает (сообщение, число_прочитанных_байт)."""
        if len(data) - offset < WIRE_MSG_HDR_SIZE:
            raise UnderflowError("wire PASSTHRU_MSG: заголовок обрезан")
        r = Reader(data[offset:])
        protocol_id = r.u32()
        rx_status = r.u32()
        tx_flags = r.u32()
        timestamp_us = r.u32()
        data_size = r.u32()
        extra_data_index = r.u32()
        payload = r.bytes_raw(min(data_size, WIRE_MSG_MAX_DATA))
        consumed = WIRE_MSG_HDR_SIZE + len(payload)
        return WireMsg(protocol_id, rx_status, tx_flags, timestamp_us,
                        data_size, extra_data_index, payload), consumed
