/*
 * vci_symbols.h -- символическое декодирование числовых идентификаторов
 * J2534 и VCI-Link для человекочитаемого лога.
 *
 * Все функции, возвращающие const char*, отдают статические строки
 * (потокобезопасно). Функции, разворачивающие битовые маски, пишут
 * в предоставленный буфер.
 */
#ifndef VCI_SYMBOLS_H
#define VCI_SYMBOLS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

const char *vci_sym_protocol(uint32_t protocol_id);
const char *vci_sym_error(uint32_t status);
const char *vci_sym_ioctl(uint32_t ioctl_id);
const char *vci_sym_config_param(uint32_t param_id);
const char *vci_sym_filter_type(uint32_t filter_type);
const char *vci_sym_api(uint32_t api_id);
const char *vci_sym_link_msg_type(uint8_t msg_type);
const char *vci_sym_voltage(uint32_t voltage, char *buf, size_t buf_size);

/* Разворачивает битовую маску в "FLAG_A|FLAG_B|0x1000". Возвращает buf. */
const char *vci_sym_connect_flags(uint32_t flags, char *buf, size_t buf_size);
const char *vci_sym_rx_status(uint32_t rx_status, char *buf, size_t buf_size);
const char *vci_sym_tx_flags(uint32_t tx_flags, char *buf, size_t buf_size);
const char *vci_sym_link_frame_flags(uint8_t flags, char *buf, size_t buf_size);

/* Шестнадцатеричный дамп в одну строку: "01 02 03 ...".
 * Обрезает по max_bytes и дописывает "...(+N)". Возвращает buf. */
const char *vci_hex_line(const uint8_t *data, size_t len, size_t max_bytes,
                         char *buf, size_t buf_size);

/* Идентификаторы API для записей лога (см. docs/protocol/log_format.md). */
#define VCI_API_PASSTHRU_OPEN                  0x0001u
#define VCI_API_PASSTHRU_CLOSE                 0x0002u
#define VCI_API_PASSTHRU_CONNECT               0x0003u
#define VCI_API_PASSTHRU_DISCONNECT            0x0004u
#define VCI_API_PASSTHRU_READ_MSGS             0x0005u
#define VCI_API_PASSTHRU_WRITE_MSGS            0x0006u
#define VCI_API_PASSTHRU_START_PERIODIC_MSG    0x0007u
#define VCI_API_PASSTHRU_STOP_PERIODIC_MSG     0x0008u
#define VCI_API_PASSTHRU_START_MSG_FILTER      0x0009u
#define VCI_API_PASSTHRU_STOP_MSG_FILTER       0x000Au
#define VCI_API_PASSTHRU_SET_PROG_VOLTAGE      0x000Bu
#define VCI_API_PASSTHRU_READ_VERSION          0x000Cu
#define VCI_API_PASSTHRU_GET_LAST_ERROR        0x000Du
#define VCI_API_PASSTHRU_IOCTL                 0x000Eu
#define VCI_API_PASSTHRU_SCAN_FOR_DEVICES      0x0010u
#define VCI_API_PASSTHRU_GET_NEXT_DEVICE       0x0011u
#define VCI_API_PASSTHRU_LOGICAL_CONNECT       0x0012u
#define VCI_API_PASSTHRU_LOGICAL_DISCONNECT    0x0013u
#define VCI_API_PASSTHRU_SELECT                0x0014u
#define VCI_API_PASSTHRU_QUEUE_MSGS            0x0015u

#ifdef __cplusplus
}
#endif

#endif /* VCI_SYMBOLS_H */
