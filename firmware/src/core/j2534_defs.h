/*
 * j2534_defs.h — константы SAE J2534-1 (PassThru), используемые прошивкой.
 *
 * Это часть КОНТРАКТА с Windows-стороной (J2534 DLL). Значения кодов ошибок,
 * идентификаторов протоколов, флагов и IOCTL совпадают с j2534.h из SDK.
 * Менять их нельзя без синхронного изменения DLL.
 */
#ifndef VCI_CORE_J2534_DEFS_H
#define VCI_CORE_J2534_DEFS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Коды ошибок (возвращаются в поле u32 status ответа VCI-Link).
 * ------------------------------------------------------------------------ */
typedef enum {
    J2534_STATUS_NOERROR = 0,
    J2534_ERR_NOT_SUPPORTED = 1,
    J2534_ERR_INVALID_CHANNEL_ID = 2,
    J2534_ERR_INVALID_PROTOCOL_ID = 3,
    J2534_ERR_NULL_PARAMETER = 4,
    J2534_ERR_INVALID_IOCTL_VALUE = 5,
    J2534_ERR_INVALID_FLAGS = 6,
    J2534_ERR_FAILED = 7,
    J2534_ERR_DEVICE_NOT_CONNECTED = 8,
    J2534_ERR_TIMEOUT = 9,
    J2534_ERR_INVALID_MSG = 10,
    J2534_ERR_INVALID_TIME_INTERVAL = 11,
    J2534_ERR_EXCEEDED_LIMIT = 12,
    J2534_ERR_INVALID_MSG_ID = 13,
    J2534_ERR_DEVICE_IN_USE = 14,
    J2534_ERR_INVALID_IOCTL_ID = 15,
    J2534_ERR_BUFFER_EMPTY = 16,
    J2534_ERR_BUFFER_FULL = 17,
    J2534_ERR_BUFFER_OVERFLOW = 18,
    J2534_ERR_PIN_INVALID = 19,
    J2534_ERR_CHANNEL_IN_USE = 20,
    J2534_ERR_MSG_PROTOCOL_ID = 21,
    J2534_ERR_INVALID_FILTER_ID = 22,
    J2534_ERR_NO_FLOW_CONTROL = 23,
    J2534_ERR_NOT_UNIQUE = 24,
    J2534_ERR_INVALID_BAUDRATE = 25,
    J2534_ERR_INVALID_DEVICE_ID = 26,
} j2534_status_t;

/* ---------------------------------------------------------------------------
 * Идентификаторы протоколов.
 * ------------------------------------------------------------------------ */
typedef enum {
    J2534_PROTO_J1850VPW = 1,
    J2534_PROTO_J1850PWM = 2,
    J2534_PROTO_ISO9141 = 3,
    J2534_PROTO_ISO14230 = 4,
    J2534_PROTO_CAN = 5,
    J2534_PROTO_ISO15765 = 6,
    J2534_PROTO_SCI_A_ENGINE = 7,
    J2534_PROTO_SCI_A_TRANS = 8,
    J2534_PROTO_SCI_B_ENGINE = 9,
    J2534_PROTO_SCI_B_TRANS = 10,
    /* Каналы «PS» (pin select) прошивкой не поддерживаются. */
} j2534_protocol_t;

/* ---------------------------------------------------------------------------
 * Флаги ConnectFlags (PassThruConnect).
 * ------------------------------------------------------------------------ */
#define J2534_CONNECT_CAN_29BIT_ID 0x00000100u
#define J2534_CONNECT_ISO9141_NO_CHECKSUM 0x00000200u
#define J2534_CONNECT_CAN_ID_BOTH 0x00000800u
#define J2534_CONNECT_ISO9141_K_LINE_ONLY 0x00001000u

/* ---------------------------------------------------------------------------
 * TxFlags сообщения.
 * ------------------------------------------------------------------------ */
#define J2534_TX_ISO15765_FRAME_PAD 0x00000040u
#define J2534_TX_ISO15765_ADDR_TYPE 0x00000080u /* расширенная адресация */
#define J2534_TX_CAN_29BIT_ID 0x00000100u
#define J2534_TX_WAIT_P3_MIN_ONLY 0x00000200u
#define J2534_TX_SW_CAN_HV_TX 0x00000400u
#define J2534_TX_SCI_MODE 0x00400000u
#define J2534_TX_SCI_TX_VOLTAGE 0x00800000u

/* ---------------------------------------------------------------------------
 * RxStatus сообщения.
 * ------------------------------------------------------------------------ */
#define J2534_RX_TX_MSG_TYPE 0x00000001u      /* эхо переданного сообщения */
#define J2534_RX_START_OF_MESSAGE 0x00000002u /* индикация начала (ISO15765 FF) */
#define J2534_RX_RX_BREAK 0x00000004u
#define J2534_RX_TX_INDICATION 0x00000008u /* подтверждение отправки */
#define J2534_RX_ISO15765_PADDING_ERROR 0x00000010u
#define J2534_RX_ISO15765_ADDR_TYPE 0x00000080u
#define J2534_RX_CAN_29BIT_ID 0x00000100u

/* ---------------------------------------------------------------------------
 * Типы фильтров.
 * ------------------------------------------------------------------------ */
typedef enum {
    J2534_FILTER_PASS = 1,
    J2534_FILTER_BLOCK = 2,
    J2534_FILTER_FLOW_CONTROL = 3,
} j2534_filter_type_t;

/* ---------------------------------------------------------------------------
 * IOCTL ID.
 * ------------------------------------------------------------------------ */
typedef enum {
    J2534_IOCTL_GET_CONFIG = 0x01,
    J2534_IOCTL_SET_CONFIG = 0x02,
    J2534_IOCTL_READ_VBATT = 0x03,
    J2534_IOCTL_FIVE_BAUD_INIT = 0x04,
    J2534_IOCTL_FAST_INIT = 0x05,
    J2534_IOCTL_CLEAR_TX_BUFFER = 0x07,
    J2534_IOCTL_CLEAR_RX_BUFFER = 0x08,
    J2534_IOCTL_CLEAR_PERIODIC_MSGS = 0x09,
    J2534_IOCTL_CLEAR_MSG_FILTERS = 0x0A,
    J2534_IOCTL_CLEAR_FUNCT_MSG_LOOKUP_TABLE = 0x0B,
    J2534_IOCTL_ADD_TO_FUNCT_MSG_LOOKUP_TABLE = 0x0C,
    J2534_IOCTL_DELETE_FROM_FUNCT_MSG_LOOKUP_TABLE = 0x0D,
    J2534_IOCTL_READ_PROG_VOLTAGE = 0x0E,
} j2534_ioctl_id_t;

/* ---------------------------------------------------------------------------
 * Параметры SET_CONFIG / GET_CONFIG (SCONFIG.Parameter).
 * ------------------------------------------------------------------------ */
typedef enum {
    J2534_PARAM_DATA_RATE = 0x01,
    J2534_PARAM_LOOPBACK = 0x03,
    J2534_PARAM_NODE_ADDRESS = 0x04,
    J2534_PARAM_NETWORK_LINE = 0x05,
    J2534_PARAM_P1_MIN = 0x06,
    J2534_PARAM_P1_MAX = 0x07,
    J2534_PARAM_P2_MIN = 0x08,
    J2534_PARAM_P2_MAX = 0x09,
    J2534_PARAM_P3_MIN = 0x0A,
    J2534_PARAM_P3_MAX = 0x0B,
    J2534_PARAM_P4_MIN = 0x0C,
    J2534_PARAM_P4_MAX = 0x0D,
    J2534_PARAM_W0 = 0x19,
    J2534_PARAM_W1 = 0x0E,
    J2534_PARAM_W2 = 0x0F,
    J2534_PARAM_W3 = 0x10,
    J2534_PARAM_W4 = 0x11,
    J2534_PARAM_W5 = 0x12,
    J2534_PARAM_TIDLE = 0x13,
    J2534_PARAM_TINIL = 0x14,
    J2534_PARAM_TWUP = 0x15,
    J2534_PARAM_PARITY = 0x16,
    J2534_PARAM_BIT_SAMPLE_POINT = 0x17,
    J2534_PARAM_SYNC_JUMP_WIDTH = 0x18,
    J2534_PARAM_T1_MAX = 0x1A,
    J2534_PARAM_T2_MAX = 0x1B,
    J2534_PARAM_T4_MAX = 0x1C,
    J2534_PARAM_T5_MAX = 0x1D,
    J2534_PARAM_ISO15765_BS = 0x1E,
    J2534_PARAM_ISO15765_STMIN = 0x1F,
    J2534_PARAM_DATA_BITS = 0x20,
    J2534_PARAM_FIVE_BAUD_MOD = 0x21,
    J2534_PARAM_BS_TX = 0x22,
    J2534_PARAM_STMIN_TX = 0x23,
    J2534_PARAM_T3_MAX = 0x24,
    J2534_PARAM_ISO15765_WFT_MAX = 0x25,
} j2534_config_param_t;

/* Значения J2534_PARAM_PARITY. */
#define J2534_PARITY_NONE 0u
#define J2534_PARITY_ODD 1u
#define J2534_PARITY_EVEN 2u

/* Значения J2534_PARAM_LOOPBACK. */
#define J2534_LOOPBACK_OFF 0u
#define J2534_LOOPBACK_ON 1u

/* ---------------------------------------------------------------------------
 * Идентификаторы пинов для SET_PROGRAMMING_VOLTAGE.
 * ------------------------------------------------------------------------ */
#define J2534_PIN_AUXILIARY_OUTPUT 0u
#define J2534_VOLTAGE_OFF 0xFFFFFFFFu
#define J2534_SHORT_TO_GROUND 0xFFFFFFFEu

#ifdef __cplusplus
}
#endif

#endif /* VCI_CORE_J2534_DEFS_H */
