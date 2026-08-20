/*
 * vci_symbols.c -- таблицы символических имён.
 */
#include "vci_symbols.h"

#include "j2534.h"
#include "j2534_ext.h"
#include "vci_link.h"

#include <stdio.h>
#include <string.h>

const char *vci_sym_protocol(uint32_t p)
{
    switch (p) {
    case J1850VPW:            return "J1850VPW";
    case J1850PWM:            return "J1850PWM";
    case ISO9141:             return "ISO9141";
    case ISO14230:            return "ISO14230";
    case CAN:                 return "CAN";
    case ISO15765:            return "ISO15765";
    case SCI_A_ENGINE:        return "SCI_A_ENGINE";
    case SCI_A_TRANS:         return "SCI_A_TRANS";
    case SCI_B_ENGINE:        return "SCI_B_ENGINE";
    case SCI_B_TRANS:         return "SCI_B_TRANS";
    case J1850VPW_PS:         return "J1850VPW_PS";
    case J1850PWM_PS:         return "J1850PWM_PS";
    case ISO9141_PS:          return "ISO9141_PS";
    case ISO14230_PS:         return "ISO14230_PS";
    case CAN_PS:              return "CAN_PS";
    case ISO15765_PS:         return "ISO15765_PS";
    case J2610_PS:            return "J2610_PS";
    case SW_ISO15765_PS:      return "SW_ISO15765_PS";
    case SW_CAN_PS:           return "SW_CAN_PS";
    case GM_UART_PS:          return "GM_UART_PS";
    default:                  return "PROTOCOL_?";
    }
}

const char *vci_sym_error(uint32_t s)
{
    switch (s) {
    case STATUS_NOERROR:            return "STATUS_NOERROR";
    case ERR_NOT_SUPPORTED:         return "ERR_NOT_SUPPORTED";
    case ERR_INVALID_CHANNEL_ID:    return "ERR_INVALID_CHANNEL_ID";
    case ERR_INVALID_PROTOCOL_ID:   return "ERR_INVALID_PROTOCOL_ID";
    case ERR_NULL_PARAMETER:        return "ERR_NULL_PARAMETER";
    case ERR_INVALID_IOCTL_VALUE:   return "ERR_INVALID_IOCTL_VALUE";
    case ERR_INVALID_FLAGS:         return "ERR_INVALID_FLAGS";
    case ERR_FAILED:                return "ERR_FAILED";
    case ERR_DEVICE_NOT_CONNECTED:  return "ERR_DEVICE_NOT_CONNECTED";
    case ERR_TIMEOUT:               return "ERR_TIMEOUT";
    case ERR_INVALID_MSG:           return "ERR_INVALID_MSG";
    case ERR_INVALID_TIME_INTERVAL: return "ERR_INVALID_TIME_INTERVAL";
    case ERR_EXCEEDED_LIMIT:        return "ERR_EXCEEDED_LIMIT";
    case ERR_INVALID_MSG_ID:        return "ERR_INVALID_MSG_ID";
    case ERR_DEVICE_IN_USE:         return "ERR_DEVICE_IN_USE";
    case ERR_INVALID_IOCTL_ID:      return "ERR_INVALID_IOCTL_ID";
    case ERR_BUFFER_EMPTY:          return "ERR_BUFFER_EMPTY";
    case ERR_BUFFER_FULL:           return "ERR_BUFFER_FULL";
    case ERR_BUFFER_OVERFLOW:       return "ERR_BUFFER_OVERFLOW";
    case ERR_PIN_INVALID:           return "ERR_PIN_INVALID";
    case ERR_CHANNEL_IN_USE:        return "ERR_CHANNEL_IN_USE";
    case ERR_MSG_PROTOCOL_ID:       return "ERR_MSG_PROTOCOL_ID";
    case ERR_INVALID_FILTER_ID:     return "ERR_INVALID_FILTER_ID";
    case ERR_NO_FLOW_CONTROL:       return "ERR_NO_FLOW_CONTROL";
    case ERR_NOT_UNIQUE:            return "ERR_NOT_UNIQUE";
    case ERR_INVALID_BAUDRATE:      return "ERR_INVALID_BAUDRATE";
    case ERR_INVALID_DEVICE_ID:     return "ERR_INVALID_DEVICE_ID";
    default:                        return "ERR_?";
    }
}

const char *vci_sym_ioctl(uint32_t id)
{
    switch (id) {
    case GET_CONFIG:                         return "GET_CONFIG";
    case SET_CONFIG:                         return "SET_CONFIG";
    case READ_VBATT:                         return "READ_VBATT";
    case FIVE_BAUD_INIT:                     return "FIVE_BAUD_INIT";
    case FAST_INIT:                          return "FAST_INIT";
    case CLEAR_TX_BUFFER:                    return "CLEAR_TX_BUFFER";
    case CLEAR_RX_BUFFER:                    return "CLEAR_RX_BUFFER";
    case CLEAR_PERIODIC_MSGS:                return "CLEAR_PERIODIC_MSGS";
    case CLEAR_MSG_FILTERS:                  return "CLEAR_MSG_FILTERS";
    case CLEAR_FUNCT_MSG_LOOKUP_TABLE:       return "CLEAR_FUNCT_MSG_LOOKUP_TABLE";
    case ADD_TO_FUNCT_MSG_LOOKUP_TABLE:      return "ADD_TO_FUNCT_MSG_LOOKUP_TABLE";
    case DELETE_FROM_FUNCT_MSG_LOOKUP_TABLE: return "DELETE_FROM_FUNCT_MSG_LOOKUP_TABLE";
    case READ_PROG_VOLTAGE:                  return "READ_PROG_VOLTAGE";
    default:                                 return "IOCTL_?";
    }
}

const char *vci_sym_config_param(uint32_t p)
{
    switch (p) {
    case DATA_RATE:                 return "DATA_RATE";
    case LOOPBACK:                  return "LOOPBACK";
    case NODE_ADDRESS:              return "NODE_ADDRESS";
    case NETWORK_LINE:              return "NETWORK_LINE";
    case P1_MIN:                    return "P1_MIN";
    case P1_MAX:                    return "P1_MAX";
    case P2_MIN:                    return "P2_MIN";
    case P2_MAX:                    return "P2_MAX";
    case P3_MIN:                    return "P3_MIN";
    case P3_MAX:                    return "P3_MAX";
    case P4_MIN:                    return "P4_MIN";
    case P4_MAX:                    return "P4_MAX";
    case W1:                        return "W1";
    case W2:                        return "W2";
    case W3:                        return "W3";
    case W4:                        return "W4";
    case W5:                        return "W5";
    case TIDLE:                     return "TIDLE";
    case TINIL:                     return "TINIL";
    case TWUP:                      return "TWUP";
    case PARITY:                    return "PARITY";
    case BIT_SAMPLE_POINT:          return "BIT_SAMPLE_POINT";
    case SYNC_JUMP_WIDTH:           return "SYNC_JUMP_WIDTH";
    case W0:                        return "W0";
    case T1_MAX:                    return "T1_MAX";
    case T2_MAX:                    return "T2_MAX";
    case T4_MAX:                    return "T4_MAX";
    case T5_MAX:                    return "T5_MAX";
    case ISO15765_BS:               return "ISO15765_BS";
    case ISO15765_STMIN:            return "ISO15765_STMIN";
    case DATA_BITS:                 return "DATA_BITS";
    case FIVE_BAUD_MOD:             return "FIVE_BAUD_MOD";
    case BS_TX:                     return "BS_TX";
    case STMIN_TX:                  return "STMIN_TX";
    case T3_MAX:                    return "T3_MAX";
    case ISO15765_WFT_MAX:          return "ISO15765_WFT_MAX";
    case CAN_MIXED_FORMAT:          return "CAN_MIXED_FORMAT";
    case J1962_PINS:                return "J1962_PINS";
    case SW_CAN_HS_DATA_RATE:       return "SW_CAN_HS_DATA_RATE";
    case SW_CAN_SPEEDCHANGE_ENABLE: return "SW_CAN_SPEEDCHANGE_ENABLE";
    case SW_CAN_RES_SWITCH:         return "SW_CAN_RES_SWITCH";
    default:                        return "PARAM_?";
    }
}

const char *vci_sym_filter_type(uint32_t t)
{
    switch (t) {
    case PASS_FILTER:         return "PASS_FILTER";
    case BLOCK_FILTER:        return "BLOCK_FILTER";
    case FLOW_CONTROL_FILTER: return "FLOW_CONTROL_FILTER";
    default:                  return "FILTER_?";
    }
}

const char *vci_sym_api(uint32_t id)
{
    switch (id) {
    case VCI_API_PASSTHRU_OPEN:               return "PassThruOpen";
    case VCI_API_PASSTHRU_CLOSE:              return "PassThruClose";
    case VCI_API_PASSTHRU_CONNECT:            return "PassThruConnect";
    case VCI_API_PASSTHRU_DISCONNECT:         return "PassThruDisconnect";
    case VCI_API_PASSTHRU_READ_MSGS:          return "PassThruReadMsgs";
    case VCI_API_PASSTHRU_WRITE_MSGS:         return "PassThruWriteMsgs";
    case VCI_API_PASSTHRU_START_PERIODIC_MSG: return "PassThruStartPeriodicMsg";
    case VCI_API_PASSTHRU_STOP_PERIODIC_MSG:  return "PassThruStopPeriodicMsg";
    case VCI_API_PASSTHRU_START_MSG_FILTER:   return "PassThruStartMsgFilter";
    case VCI_API_PASSTHRU_STOP_MSG_FILTER:    return "PassThruStopMsgFilter";
    case VCI_API_PASSTHRU_SET_PROG_VOLTAGE:   return "PassThruSetProgrammingVoltage";
    case VCI_API_PASSTHRU_READ_VERSION:       return "PassThruReadVersion";
    case VCI_API_PASSTHRU_GET_LAST_ERROR:     return "PassThruGetLastError";
    case VCI_API_PASSTHRU_IOCTL:              return "PassThruIoctl";
    case VCI_API_PASSTHRU_SCAN_FOR_DEVICES:   return "PassThruScanForDevices";
    case VCI_API_PASSTHRU_GET_NEXT_DEVICE:    return "PassThruGetNextDevice";
    case VCI_API_PASSTHRU_LOGICAL_CONNECT:    return "PassThruLogicalConnect";
    case VCI_API_PASSTHRU_LOGICAL_DISCONNECT: return "PassThruLogicalDisconnect";
    case VCI_API_PASSTHRU_SELECT:             return "PassThruSelect";
    case VCI_API_PASSTHRU_QUEUE_MSGS:         return "PassThruQueueMsgs";
    default:                                  return "API_?";
    }
}

const char *vci_sym_link_msg_type(uint8_t t)
{
    switch (t) {
    case VCI_MSG_OPEN:             return "OPEN";
    case VCI_MSG_CLOSE:            return "CLOSE";
    case VCI_MSG_CONNECT:          return "CONNECT";
    case VCI_MSG_DISCONNECT:       return "DISCONNECT";
    case VCI_MSG_READ_MSGS_CFG:    return "READ_MSGS_CFG";
    case VCI_MSG_WRITE_MSGS:       return "WRITE_MSGS";
    case VCI_MSG_START_PERIODIC:   return "START_PERIODIC";
    case VCI_MSG_STOP_PERIODIC:    return "STOP_PERIODIC";
    case VCI_MSG_START_FILTER:     return "START_FILTER";
    case VCI_MSG_STOP_FILTER:      return "STOP_FILTER";
    case VCI_MSG_SET_PROG_VOLTAGE: return "SET_PROG_VOLTAGE";
    case VCI_MSG_READ_VERSION:     return "READ_VERSION";
    case VCI_MSG_IOCTL:            return "IOCTL";
    case VCI_MSG_GET_LAST_ERROR:   return "GET_LAST_ERROR";
    case VCI_MSG_TIME_SYNC:        return "TIME_SYNC";
    case VCI_MSG_LOG_CONTROL:      return "LOG_CONTROL";
    case VCI_MSG_ANALYZER_QUERY:   return "ANALYZER_QUERY";
    case VCI_MSG_SELF_TEST:        return "SELF_TEST";
    case VCI_MSG_ENTER_BOOTLOADER: return "ENTER_BOOTLOADER";
    case VCI_EVT_MSG_RX:           return "EVT_MSG_RX";
    case VCI_EVT_LOG_RECORD:       return "EVT_LOG_RECORD";
    case VCI_EVT_STATUS:           return "EVT_STATUS";
    case VCI_EVT_ANALYZER_UPDATE:  return "EVT_ANALYZER_UPDATE";
    default:                       return "MSG_?";
    }
}

const char *vci_sym_voltage(uint32_t v, char *buf, size_t buf_size)
{
    if (!buf || buf_size == 0) return "";
    if (v == VOLTAGE_OFF) {
        snprintf(buf, buf_size, "VOLTAGE_OFF");
    } else if (v == SHORT_TO_GROUND) {
        snprintf(buf, buf_size, "SHORT_TO_GROUND");
    } else {
        snprintf(buf, buf_size, "%u mV", (unsigned)v);
    }
    return buf;
}

/* ------------------------------------------------------------------ */
/* Развёртка битовых масок                                             */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t    bit;
    const char *name;
} bit_name;

static const char *expand_bits(uint32_t value, const bit_name *table, size_t count,
                               char *buf, size_t buf_size)
{
    size_t i;
    uint32_t left = value;
    int first = 1;
    size_t pos = 0;

    if (!buf || buf_size == 0) return "";
    buf[0] = '\0';
    if (value == 0) {
        snprintf(buf, buf_size, "0");
        return buf;
    }
    for (i = 0; i < count; i++) {
        if ((value & table[i].bit) == table[i].bit) {
            int n = snprintf(buf + pos, buf_size - pos, "%s%s",
                             first ? "" : "|", table[i].name);
            if (n < 0 || (size_t)n >= buf_size - pos) { buf[buf_size - 1] = '\0'; return buf; }
            pos += (size_t)n;
            first = 0;
            left &= ~table[i].bit;
        }
    }
    if (left) {
        snprintf(buf + pos, buf_size - pos, "%s0x%08X", first ? "" : "|", (unsigned)left);
    }
    return buf;
}

static const bit_name connect_flag_bits[] = {
    { CAN_29BIT_ID,        "CAN_29BIT_ID" },
    { ISO9141_NO_CHECKSUM, "ISO9141_NO_CHECKSUM" },
    { CAN_ID_BOTH,         "CAN_ID_BOTH" },
    { ISO9141_K_LINE_ONLY, "ISO9141_K_LINE_ONLY" },
    { SNIFF_MODE,          "SNIFF_MODE" }
};

static const bit_name rx_status_bits[] = {
    { TX_MSG_TYPE,            "TX_MSG_TYPE" },
    { START_OF_MESSAGE,       "START_OF_MESSAGE" },
    { RX_BREAK,               "RX_BREAK" },
    { TX_INDICATION,          "TX_INDICATION" },
    { ISO15765_PADDING_ERROR, "ISO15765_PADDING_ERROR" },
    { ISO15765_ADDR_TYPE,     "ISO15765_ADDR_TYPE" },
    { CAN_29BIT_ID,           "CAN_29BIT_ID" },
    { SW_CAN_HV_RX,           "SW_CAN_HV_RX" },
    { SW_CAN_HS_RX,           "SW_CAN_HS_RX" },
    { SW_CAN_NS_RX,           "SW_CAN_NS_RX" }
};

static const bit_name tx_flag_bits[] = {
    { ISO15765_FRAME_PAD, "ISO15765_FRAME_PAD" },
    { ISO15765_ADDR_TYPE, "ISO15765_ADDR_TYPE" },
    { CAN_29BIT_ID,       "CAN_29BIT_ID" },
    { WAIT_P3_MIN_ONLY,   "WAIT_P3_MIN_ONLY" },
    { SW_CAN_HV_TX,       "SW_CAN_HV_TX" },
    { SCI_MODE,           "SCI_MODE" },
    { SCI_TX_VOLTAGE,     "SCI_TX_VOLTAGE" }
};

static const bit_name link_frame_flag_bits[] = {
    { VCI_FLAG_IS_RESPONSE,    "IS_RESPONSE" },
    { VCI_FLAG_IS_EVENT,       "IS_EVENT" },
    { VCI_FLAG_MORE_FRAGMENTS, "MORE_FRAGMENTS" }
};

#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))

const char *vci_sym_connect_flags(uint32_t f, char *buf, size_t n)
{
    return expand_bits(f, connect_flag_bits, ARRAY_COUNT(connect_flag_bits), buf, n);
}
const char *vci_sym_rx_status(uint32_t f, char *buf, size_t n)
{
    return expand_bits(f, rx_status_bits, ARRAY_COUNT(rx_status_bits), buf, n);
}
const char *vci_sym_tx_flags(uint32_t f, char *buf, size_t n)
{
    return expand_bits(f, tx_flag_bits, ARRAY_COUNT(tx_flag_bits), buf, n);
}
const char *vci_sym_link_frame_flags(uint8_t f, char *buf, size_t n)
{
    return expand_bits((uint32_t)f, link_frame_flag_bits,
                       ARRAY_COUNT(link_frame_flag_bits), buf, n);
}

const char *vci_hex_line(const uint8_t *data, size_t len, size_t max_bytes,
                         char *buf, size_t buf_size)
{
    static const char hexd[] = "0123456789ABCDEF";
    size_t i, pos = 0, shown;

    if (!buf || buf_size == 0) return "";
    buf[0] = '\0';
    if (!data || len == 0) return buf;
    shown = (max_bytes && len > max_bytes) ? max_bytes : len;
    for (i = 0; i < shown; i++) {
        if (pos + 3 >= buf_size) break;
        if (i) buf[pos++] = ' ';
        buf[pos++] = hexd[(data[i] >> 4) & 0x0F];
        buf[pos++] = hexd[data[i] & 0x0F];
    }
    buf[pos] = '\0';
    if (shown < len) {
        snprintf(buf + pos, buf_size - pos, " ...(+%u)", (unsigned)(len - shown));
    }
    return buf;
}
