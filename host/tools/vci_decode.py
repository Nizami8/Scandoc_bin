#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vci_decode.py -- декодеры протоколов для инструментов анализа VCI.

Содержит:
  * "Python-зеркало" таблиц J2534/VCI-Link из host/common/src/vci_symbols.c
    (см. упоминание в docs/protocol/log_format.md §3.1) -- протоколы, коды
    ошибок, ioctl, параметры конфигурации, флаги;
  * декодер UDS (ISO 14229) -- SID, под-функции, NRC;
  * декодер KWP2000 (ISO 14230) -- сервисы, специфичные для этого стандарта;
  * декодер OBD-II (SAE J1979) -- режимы 01..0A, стандартные PID режима 01;
  * декодер ISO-TP (ISO 15765-2) -- SF/FF/CF/FC;
  * классификация CAN ID (11/29 бит, эвристика пар запрос/ответ).

Модуль не зависит от остальных инструментов и может использоваться
самостоятельно (например, из будущего GUI).
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

# ======================================================================
# 1. Зеркало таблиц J2534 (см. host/common/include/j2534.h,
#    host/common/src/vci_symbols.c). Значения ДОЛЖНЫ совпадать побайтно.
# ======================================================================

PROTOCOLS: Dict[int, str] = {
    0x00000001: "J1850VPW", 0x00000002: "J1850PWM", 0x00000003: "ISO9141",
    0x00000004: "ISO14230", 0x00000005: "CAN", 0x00000006: "ISO15765",
    0x00000007: "SCI_A_ENGINE", 0x00000008: "SCI_A_TRANS",
    0x00000009: "SCI_B_ENGINE", 0x0000000A: "SCI_B_TRANS",
    0x00008000: "J1850VPW_PS", 0x00008001: "J1850PWM_PS", 0x00008002: "ISO9141_PS",
    0x00008003: "ISO14230_PS", 0x00008004: "CAN_PS", 0x00008005: "ISO15765_PS",
    0x00008006: "J2610_PS", 0x00008007: "SW_ISO15765_PS", 0x00008008: "SW_CAN_PS",
    0x00008009: "GM_UART_PS",
}

ERRORS: Dict[int, str] = {
    0x00: "STATUS_NOERROR", 0x01: "ERR_NOT_SUPPORTED", 0x02: "ERR_INVALID_CHANNEL_ID",
    0x03: "ERR_INVALID_PROTOCOL_ID", 0x04: "ERR_NULL_PARAMETER", 0x05: "ERR_INVALID_IOCTL_VALUE",
    0x06: "ERR_INVALID_FLAGS", 0x07: "ERR_FAILED", 0x08: "ERR_DEVICE_NOT_CONNECTED",
    0x09: "ERR_TIMEOUT", 0x0A: "ERR_INVALID_MSG", 0x0B: "ERR_INVALID_TIME_INTERVAL",
    0x0C: "ERR_EXCEEDED_LIMIT", 0x0D: "ERR_INVALID_MSG_ID", 0x0E: "ERR_DEVICE_IN_USE",
    0x0F: "ERR_INVALID_IOCTL_ID", 0x10: "ERR_BUFFER_EMPTY", 0x11: "ERR_BUFFER_FULL",
    0x12: "ERR_BUFFER_OVERFLOW", 0x13: "ERR_PIN_INVALID", 0x14: "ERR_CHANNEL_IN_USE",
    0x15: "ERR_MSG_PROTOCOL_ID", 0x16: "ERR_INVALID_FILTER_ID", 0x17: "ERR_NO_FLOW_CONTROL",
    0x18: "ERR_NOT_UNIQUE", 0x19: "ERR_INVALID_BAUDRATE", 0x1A: "ERR_INVALID_DEVICE_ID",
}

IOCTLS: Dict[int, str] = {
    0x01: "GET_CONFIG", 0x02: "SET_CONFIG", 0x03: "READ_VBATT", 0x04: "FIVE_BAUD_INIT",
    0x05: "FAST_INIT", 0x07: "CLEAR_TX_BUFFER", 0x08: "CLEAR_RX_BUFFER",
    0x09: "CLEAR_PERIODIC_MSGS", 0x0A: "CLEAR_MSG_FILTERS",
    0x0B: "CLEAR_FUNCT_MSG_LOOKUP_TABLE", 0x0C: "ADD_TO_FUNCT_MSG_LOOKUP_TABLE",
    0x0D: "DELETE_FROM_FUNCT_MSG_LOOKUP_TABLE", 0x0E: "READ_PROG_VOLTAGE",
}

CONFIG_PARAMS: Dict[int, str] = {
    0x01: "DATA_RATE", 0x03: "LOOPBACK", 0x04: "NODE_ADDRESS", 0x05: "NETWORK_LINE",
    0x06: "P1_MIN", 0x07: "P1_MAX", 0x08: "P2_MIN", 0x09: "P2_MAX", 0x0A: "P3_MIN",
    0x0B: "P3_MAX", 0x0C: "P4_MIN", 0x0D: "P4_MAX", 0x0E: "W1", 0x0F: "W2", 0x10: "W3",
    0x11: "W4", 0x12: "W5", 0x13: "TIDLE", 0x14: "TINIL", 0x15: "TWUP", 0x16: "PARITY",
    0x17: "BIT_SAMPLE_POINT", 0x18: "SYNC_JUMP_WIDTH", 0x19: "W0", 0x1A: "T1_MAX",
    0x1B: "T2_MAX", 0x1C: "T4_MAX", 0x1D: "T5_MAX", 0x1E: "ISO15765_BS",
    0x1F: "ISO15765_STMIN", 0x20: "DATA_BITS", 0x21: "FIVE_BAUD_MOD", 0x22: "BS_TX",
    0x23: "STMIN_TX", 0x24: "T3_MAX", 0x25: "ISO15765_WFT_MAX",
    0x00008000: "CAN_MIXED_FORMAT", 0x00008001: "J1962_PINS",
    0x00008010: "SW_CAN_HS_DATA_RATE", 0x00008011: "SW_CAN_SPEEDCHANGE_ENABLE",
    0x00008012: "SW_CAN_RES_SWITCH",
}

FILTER_TYPES: Dict[int, str] = {1: "PASS_FILTER", 2: "BLOCK_FILTER", 3: "FLOW_CONTROL_FILTER"}

CONNECT_FLAG_BITS: List[Tuple[int, str]] = [
    (0x00000100, "CAN_29BIT_ID"), (0x00000200, "ISO9141_NO_CHECKSUM"),
    (0x00000800, "CAN_ID_BOTH"), (0x00001000, "ISO9141_K_LINE_ONLY"),
    (0x10000000, "SNIFF_MODE"),
]

RX_STATUS_BITS: List[Tuple[int, str]] = [
    (0x00000001, "TX_MSG_TYPE"), (0x00000002, "START_OF_MESSAGE"), (0x00000004, "RX_BREAK"),
    (0x00000008, "TX_INDICATION"), (0x00000010, "ISO15765_PADDING_ERROR"),
    (0x00000080, "ISO15765_ADDR_TYPE"), (0x00000100, "CAN_29BIT_ID"),
    (0x00010000, "SW_CAN_HV_RX"), (0x00020000, "SW_CAN_HS_RX"), (0x00040000, "SW_CAN_NS_RX"),
]

TX_FLAG_BITS: List[Tuple[int, str]] = [
    (0x00000040, "ISO15765_FRAME_PAD"), (0x00000080, "ISO15765_ADDR_TYPE"),
    (0x00000100, "CAN_29BIT_ID"), (0x00000200, "WAIT_P3_MIN_ONLY"),
    (0x00000400, "SW_CAN_HV_TX"), (0x00400000, "SCI_MODE"), (0x00800000, "SCI_TX_VOLTAGE"),
]


def _expand_bits(value: int, table: List[Tuple[int, str]]) -> str:
    if value == 0:
        return "0"
    names = []
    left = value
    for bit, name in table:
        if (value & bit) == bit:
            names.append(name)
            left &= ~bit
    if left:
        names.append("0x%08X" % left)
    return "|".join(names)


def sym_protocol(v: int) -> str:
    return PROTOCOLS.get(v, "PROTOCOL_0x%X" % v)


def sym_error(v: int) -> str:
    return ERRORS.get(v, "ERR_0x%X" % v)


def sym_ioctl(v: int) -> str:
    return IOCTLS.get(v, "IOCTL_0x%X" % v)


def sym_config_param(v: int) -> str:
    return CONFIG_PARAMS.get(v, "PARAM_0x%X" % v)


def sym_filter_type(v: int) -> str:
    return FILTER_TYPES.get(v, "FILTER_0x%X" % v)


def sym_connect_flags(v: int) -> str:
    return _expand_bits(v, CONNECT_FLAG_BITS)


def sym_rx_status(v: int) -> str:
    return _expand_bits(v, RX_STATUS_BITS)


def sym_tx_flags(v: int) -> str:
    return _expand_bits(v, TX_FLAG_BITS)


# ======================================================================
# 2. UDS (ISO 14229-1)
# ======================================================================

UDS_SID: Dict[int, str] = {
    0x10: "DiagnosticSessionControl", 0x11: "ECUReset", 0x14: "ClearDiagnosticInformation",
    0x19: "ReadDTCInformation", 0x22: "ReadDataByIdentifier", 0x23: "ReadMemoryByAddress",
    0x24: "ReadScalingDataByIdentifier", 0x27: "SecurityAccess",
    0x28: "CommunicationControl", 0x29: "Authentication", 0x2A: "ReadDataByPeriodicIdentifier",
    0x2C: "DynamicallyDefineDataIdentifier", 0x2E: "WriteDataByIdentifier",
    0x2F: "InputOutputControlByIdentifier", 0x31: "RoutineControl",
    0x34: "RequestDownload", 0x35: "RequestUpload", 0x36: "TransferData",
    0x37: "RequestTransferExit", 0x38: "RequestFileTransfer",
    0x3D: "WriteMemoryByAddress", 0x3E: "TesterPresent",
    0x84: "SecuredDataTransmission", 0x85: "ControlDTCSetting",
    0x86: "ResponseOnEvent", 0x87: "LinkControl",
}
# Позитивные ответы -- SID + 0x40.
UDS_NEG_RESPONSE_SID = 0x7F

UDS_NRC: Dict[int, str] = {
    0x10: "generalReject", 0x11: "serviceNotSupported",
    0x12: "subFunctionNotSupported", 0x13: "incorrectMessageLengthOrInvalidFormat",
    0x14: "responseTooLong", 0x21: "busyRepeatRequest", 0x22: "conditionsNotCorrect",
    0x24: "requestSequenceError", 0x25: "noResponseFromSubnetComponent",
    0x26: "failurePreventsExecutionOfRequestedAction", 0x31: "requestOutOfRange",
    0x33: "securityAccessDenied", 0x35: "invalidKey", 0x36: "exceedNumberOfAttempts",
    0x37: "requiredTimeDelayNotExpired", 0x70: "uploadDownloadNotAccepted",
    0x71: "transferDataSuspended", 0x72: "generalProgrammingFailure",
    0x73: "wrongBlockSequenceCounter", 0x78: "requestCorrectlyReceived-ResponsePending",
    0x7E: "subFunctionNotSupportedInActiveSession",
    0x7F: "serviceNotSupportedInActiveSession", 0x81: "rpmTooHigh", 0x82: "rpmTooLow",
    0x83: "engineIsRunning", 0x84: "engineIsNotRunning", 0x85: "engineRunTimeTooLow",
    0x86: "temperatureTooHigh", 0x87: "temperatureTooLow", 0x88: "vehicleSpeedTooHigh",
    0x89: "vehicleSpeedTooLow", 0x8A: "throttle/PedalTooHigh", 0x8B: "throttle/PedalTooLow",
    0x8C: "transmissionRangeNotInNeutral", 0x8D: "transmissionRangeNotInGear",
    0x8F: "brakeSwitch(es)NotClosed", 0x90: "shifterLeverNotInPark",
    0x91: "torqueConverterClutchLocked", 0x92: "voltageTooHigh", 0x93: "voltageTooLow",
}

UDS_SESSION_TYPES: Dict[int, str] = {
    0x01: "defaultSession", 0x02: "programmingSession", 0x03: "extendedDiagnosticSession",
    0x04: "safetySystemDiagnosticSession",
}

UDS_RESET_TYPES: Dict[int, str] = {
    0x01: "hardReset", 0x02: "keyOffOnReset", 0x03: "softReset",
    0x04: "enableRapidPowerShutDown", 0x05: "disableRapidPowerShutDown",
}

UDS_SECURITY_ACCESS_KIND: Dict[int, str] = {
    # нечётные подфункции -- requestSeed, чётные -- sendKey (стандартная схема).
}


@dataclass
class UdsMessage:
    sid: int
    is_response: bool
    is_negative: bool
    service_name: str
    sub_function: Optional[int] = None
    nrc: Optional[int] = None
    nrc_name: Optional[str] = None
    data: bytes = b""
    summary: str = ""


def decode_uds(payload: bytes) -> Optional[UdsMessage]:
    """Декодирует один UDS-payload (без ISO-TP/CAN обёртки).
    Возвращает None, если payload пуст."""
    if not payload:
        return None
    sid = payload[0]
    if sid == UDS_NEG_RESPONSE_SID:
        orig_sid = payload[1] if len(payload) > 1 else 0
        nrc = payload[2] if len(payload) > 2 else 0
        name = UDS_SID.get(orig_sid, "SID_0x%02X" % orig_sid)
        nrc_name = UDS_NRC.get(nrc, "NRC_0x%02X" % nrc)
        return UdsMessage(sid=orig_sid, is_response=True, is_negative=True,
                          service_name=name, nrc=nrc, nrc_name=nrc_name, data=payload,
                          summary="NegativeResponse(%s) NRC=%s" % (name, nrc_name))
    is_response = bool(sid & 0x40)
    base_sid = sid & ~0x40 if is_response else sid
    name = UDS_SID.get(base_sid, "SID_0x%02X" % base_sid)
    sub = payload[1] if len(payload) > 1 else None
    summary = "%s%s" % (name, "(sub=0x%02X)" % sub if sub is not None else "")
    return UdsMessage(sid=base_sid, is_response=is_response, is_negative=False,
                      service_name=name, sub_function=sub, data=payload, summary=summary)


def uds_is_security_seed_request(msg: UdsMessage) -> bool:
    """SecurityAccess, нечётная под-функция запроса (requestSeed)."""
    return (msg.sid == 0x27 and not msg.is_response and msg.sub_function is not None
            and (msg.sub_function % 2 == 1))


def uds_is_security_key_send(msg: UdsMessage) -> bool:
    return (msg.sid == 0x27 and not msg.is_response and msg.sub_function is not None
            and (msg.sub_function % 2 == 0))


# ======================================================================
# 3. KWP2000 (ISO 14230-3)
# ======================================================================

KWP_SID: Dict[int, str] = {
    0x10: "StartDiagnosticSession", 0x11: "ECUReset", 0x12: "ReadFreezeFrameData",
    0x14: "ClearDiagnosticInformation", 0x17: "ReadStatusOfDiagnosticTroubleCodes",
    0x18: "ReadDiagnosticTroubleCodesByStatus", 0x1A: "ReadECUIdentification",
    0x21: "ReadDataByLocalIdentifier", 0x22: "ReadDataByCommonIdentifier",
    0x23: "ReadMemoryByAddress", 0x27: "SecurityAccess", 0x2C: "DynamicallyDefineLocalIdentifier",
    0x2E: "WriteDataByCommonIdentifier", 0x30: "InputOutputControlByCommonIdentifier",
    0x31: "StartRoutineByLocalIdentifier", 0x32: "StopRoutineByLocalIdentifier",
    0x33: "RequestRoutineResultsByLocalIdentifier", 0x34: "RequestDownload",
    0x35: "RequestUpload", 0x36: "TransferData", 0x37: "RequestTransferExit",
    0x3B: "WriteDataByLocalIdentifier", 0x3E: "TesterPresent", 0x81: "StartCommunication",
    0x82: "StopCommunication", 0x83: "AccessTimingParameter",
}
KWP_NEG_RESPONSE_SID = 0x7F
# Коды NRC KWP2000 в значительной степени пересекаются с UDS; используем ту
# же таблицу как приближение (см. docs/protocol/j2534_notes.md).
KWP_NRC = UDS_NRC


def decode_kwp(payload: bytes) -> Optional[UdsMessage]:
    if not payload:
        return None
    sid = payload[0]
    if sid == KWP_NEG_RESPONSE_SID:
        orig_sid = payload[1] if len(payload) > 1 else 0
        nrc = payload[2] if len(payload) > 2 else 0
        name = KWP_SID.get(orig_sid, "SID_0x%02X" % orig_sid)
        nrc_name = KWP_NRC.get(nrc, "NRC_0x%02X" % nrc)
        return UdsMessage(sid=orig_sid, is_response=True, is_negative=True,
                          service_name=name, nrc=nrc, nrc_name=nrc_name, data=payload,
                          summary="NegativeResponse(%s) NRC=%s" % (name, nrc_name))
    is_response = bool(sid & 0x40)
    base_sid = sid & ~0x40 if is_response else sid
    name = KWP_SID.get(base_sid, "SID_0x%02X" % base_sid)
    sub = payload[1] if len(payload) > 1 else None
    return UdsMessage(sid=base_sid, is_response=is_response, is_negative=False,
                      service_name=name, sub_function=sub, data=payload,
                      summary="%s" % name)


# ======================================================================
# 4. OBD-II (SAE J1979)
# ======================================================================

OBD_MODES: Dict[int, str] = {
    0x01: "ShowCurrentData", 0x02: "ShowFreezeFrameData", 0x03: "ShowStoredDTCs",
    0x04: "ClearDTCs", 0x05: "TestResultsO2Sensors", 0x06: "TestResultsOtherComponents",
    0x07: "ShowPendingDTCs", 0x08: "ControlOperations", 0x09: "VehicleInformation",
    0x0A: "PermanentDTCs",
}

# Стандартные PID режима 01 (SAE J1979) -- достаточно широкое подмножество.
OBD_MODE01_PIDS: Dict[int, str] = {
    0x00: "PIDsSupported[01-20]", 0x01: "MonitorStatusSinceDTCsCleared",
    0x02: "FreezeDTC", 0x03: "FuelSystemStatus", 0x04: "CalculatedEngineLoad",
    0x05: "EngineCoolantTemperature", 0x06: "ShortTermFuelTrimBank1",
    0x07: "LongTermFuelTrimBank1", 0x08: "ShortTermFuelTrimBank2",
    0x09: "LongTermFuelTrimBank2", 0x0A: "FuelPressure", 0x0B: "IntakeManifoldPressure",
    0x0C: "EngineRPM", 0x0D: "VehicleSpeed", 0x0E: "TimingAdvance",
    0x0F: "IntakeAirTemperature", 0x10: "MAFAirFlowRate", 0x11: "ThrottlePosition",
    0x12: "CommandedSecondaryAirStatus", 0x13: "OxygenSensorsPresent2Banks",
    0x14: "OxygenSensor1", 0x15: "OxygenSensor2", 0x1C: "OBDStandards",
    0x1F: "RunTimeSinceEngineStart", 0x20: "PIDsSupported[21-40]",
    0x21: "DistanceWithMILOn", 0x22: "FuelRailPressure", 0x23: "FuelRailGaugePressure",
    0x2F: "FuelTankLevelInput", 0x33: "AbsoluteBarometricPressure",
    0x40: "PIDsSupported[41-60]", 0x42: "ControlModuleVoltage", 0x43: "AbsoluteLoadValue",
    0x44: "CommandedEquivRatio", 0x45: "RelativeThrottlePosition",
    0x46: "AmbientAirTemperature", 0x49: "AccelerPedalPositionD",
    0x4C: "CommandedThrottleActuator", 0x51: "FuelType", 0x5C: "EngineOilTemperature",
}


@dataclass
class ObdMessage:
    mode: int
    mode_name: str
    is_response: bool
    pid: Optional[int] = None
    pid_name: Optional[str] = None
    data: bytes = b""


def decode_obd(payload: bytes) -> Optional[ObdMessage]:
    if not payload:
        return None
    mode = payload[0]
    is_response = bool(mode & 0x40)
    base_mode = mode & ~0x40 if is_response else mode
    mode_name = OBD_MODES.get(base_mode, "Mode_0x%02X" % base_mode)
    pid = payload[1] if len(payload) > 1 else None
    pid_name = None
    if base_mode == 0x01 and pid is not None:
        pid_name = OBD_MODE01_PIDS.get(pid, "PID_0x%02X" % pid)
    return ObdMessage(mode=base_mode, mode_name=mode_name, is_response=is_response,
                      pid=pid, pid_name=pid_name, data=payload)


# ======================================================================
# 5. ISO-TP (ISO 15765-2)
# ======================================================================

ISOTP_SF = 0  # Single Frame
ISOTP_FF = 1  # First Frame
ISOTP_CF = 2  # Consecutive Frame
ISOTP_FC = 3  # Flow Control

ISOTP_FC_STATUS = {0: "ContinueToSend", 1: "Wait", 2: "Overflow"}


@dataclass
class IsoTpFrame:
    frame_type: int
    frame_type_name: str
    data: bytes = b""
    # FF/SF:
    total_length: Optional[int] = None
    # CF:
    seq_number: Optional[int] = None
    # FC:
    fc_status: Optional[int] = None
    block_size: Optional[int] = None
    st_min_raw: Optional[int] = None
    st_min_us: Optional[int] = None


_ISOTP_NAMES = {ISOTP_SF: "SF", ISOTP_FF: "FF", ISOTP_CF: "CF", ISOTP_FC: "FC"}


def stmin_to_us(raw: int) -> int:
    """STmin по ISO 15765-2: 0x00-0x7F -- мс (как есть); 0xF1-0xF9 --
    100..900 мкс; иначе зарезервировано/трактуется как 0."""
    if 0x00 <= raw <= 0x7F:
        return raw * 1000
    if 0xF1 <= raw <= 0xF9:
        return (raw - 0xF0) * 100
    return 0


def decode_isotp(data: bytes) -> Optional[IsoTpFrame]:
    """Разбирает один физический кадр CAN (8 байт данных, классический CAN
    без выравнивания FD) как ISO-TP PCI + payload."""
    if not data:
        return None
    pci0 = data[0]
    ftype = (pci0 >> 4) & 0x0F
    name = _ISOTP_NAMES.get(ftype, "?0x%X" % ftype)
    if ftype == ISOTP_SF:
        length = pci0 & 0x0F
        return IsoTpFrame(frame_type=ftype, frame_type_name=name,
                          data=data[1:1 + length], total_length=length)
    if ftype == ISOTP_FF:
        if len(data) < 2:
            return None
        length = ((pci0 & 0x0F) << 8) | data[1]
        return IsoTpFrame(frame_type=ftype, frame_type_name=name,
                          data=data[2:], total_length=length)
    if ftype == ISOTP_CF:
        seq = pci0 & 0x0F
        return IsoTpFrame(frame_type=ftype, frame_type_name=name,
                          data=data[1:], seq_number=seq)
    if ftype == ISOTP_FC:
        status = pci0 & 0x0F
        bs = data[1] if len(data) > 1 else 0
        stmin_raw = data[2] if len(data) > 2 else 0
        return IsoTpFrame(frame_type=ftype, frame_type_name=name, data=data[3:],
                          fc_status=status, block_size=bs, st_min_raw=stmin_raw,
                          st_min_us=stmin_to_us(stmin_raw))
    return None


class IsoTpReassembler:
    """Склеивает CF-кадры после FF в один логический payload (без сети,
    для оффлайн-анализа лога -- предполагается, что кадры уже в порядке)."""

    def __init__(self):
        self._total = 0
        self._buf = bytearray()
        self._active = False
        self._next_seq = 1

    def feed(self, frame: IsoTpFrame) -> Optional[bytes]:
        if frame.frame_type == ISOTP_SF:
            return bytes(frame.data)
        if frame.frame_type == ISOTP_FF:
            self._active = True
            self._total = frame.total_length or 0
            self._buf = bytearray(frame.data)
            self._next_seq = 1
            if len(self._buf) >= self._total:
                self._active = False
                return bytes(self._buf[: self._total])
            return None
        if frame.frame_type == ISOTP_CF and self._active:
            self._buf.extend(frame.data)
            self._next_seq = (self._next_seq + 1) & 0x0F
            if len(self._buf) >= self._total:
                self._active = False
                return bytes(self._buf[: self._total])
            return None
        return None


# ======================================================================
# 5b. Раскладка PASSTHRU_MSG.Data для CAN/ISO15765
#     (см. docs/protocol/j2534_notes.md §6: 4 байта big-endian CAN ID +
#     полезная нагрузка; для ISO15765 payload уже реассемблирован устройством)
# ======================================================================

def split_can_data(data: bytes) -> Tuple[Optional[int], bytes]:
    """Возвращает (can_id, payload) либо (None, data), если data короче 4 байт."""
    if len(data) < 4:
        return None, data
    can_id = int.from_bytes(data[0:4], byteorder="big")
    return can_id, data[4:]


# ======================================================================
# 6. Классификация CAN ID
# ======================================================================

@dataclass
class CanIdInfo:
    raw_id: int
    is_extended: bool
    is_obd_functional: bool
    is_uds_physical_request: bool
    is_uds_physical_response: bool
    likely_pair_id: Optional[int]


def classify_can_id(can_id: int, is_29bit: bool) -> CanIdInfo:
    """Эвристическая классификация ID для типичной разводки диагностики
    легковых авто (11-битный CAN, физическая адресация 0x7Ex/0x7Ey).
    Для 29-битных ID (ISO 15765-4 расширенный) эвристика не применяется --
    возвращается только базовая информация."""
    is_obd_func = (not is_29bit) and can_id == 0x7DF
    is_uds_req = (not is_29bit) and 0x7E0 <= can_id <= 0x7E7
    is_uds_resp = (not is_29bit) and 0x7E8 <= can_id <= 0x7EF
    pair = None
    if is_uds_req:
        pair = can_id + 8
    elif is_uds_resp:
        pair = can_id - 8
    return CanIdInfo(raw_id=can_id, is_extended=is_29bit, is_obd_functional=is_obd_func,
                     is_uds_physical_request=is_uds_req, is_uds_physical_response=is_uds_resp,
                     likely_pair_id=pair)
