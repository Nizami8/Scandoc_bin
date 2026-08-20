/*
 * vci_transport.h -- абстракция канала до устройства.
 *
 * Две реализации:
 *   * serial  -- Windows: CreateFile("\\\\.\\COMn") + overlapped I/O;
 *                POSIX:   open("/dev/ttyACMn") + termios raw. Штатный канал
 *                для платы StarLine Sigma V2 S204 (USB CDC) --
 *                см. docs/boards/starline_sigma_v2_s204.md.
 *   * tcp     -- универсальный вариант через произвольный Wi-Fi/TCP мост
 *                (host:port); не специфичен для конкретного устройства-
 *                моста и не является частью архитектуры Sigma V2 S204.
 *
 * Семантика чтения: "прочитать сколько есть, но не больше max, ждать
 * не дольше timeout_ms". Возврат 0 прочитанных байт при истёкшем
 * таймауте -- это НЕ ошибка.
 */
#ifndef VCI_TRANSPORT_H
#define VCI_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    VCI_TRANSPORT_NONE   = 0,
    VCI_TRANSPORT_SERIAL = 1,
    VCI_TRANSPORT_TCP    = 2
} vci_transport_kind;

typedef struct {
    vci_transport_kind kind;
    char     port[256];    /* "COM5" / "\\\\.\\COM12" / "/dev/ttyACM0"       */
    uint32_t baud;         /* для serial; USB-CDC игнорирует, но выставляем  */
    char     host[128];    /* для tcp                                        */
    uint16_t tcp_port;
} vci_transport_cfg;

typedef struct vci_transport vci_transport;

/* Коды возврата транспорта */
#define VCI_T_OK        0
#define VCI_T_ERROR    (-1)
#define VCI_T_CLOSED   (-2)

/* Открывает канал. err (может быть NULL) получает текст ошибки. */
int  vci_transport_open(const vci_transport_cfg *cfg, vci_transport **out,
                        char *err, size_t err_size);
void vci_transport_close(vci_transport *t);

/* Читает до max байт. *got -- сколько реально прочитано (может быть 0).
 * Возврат VCI_T_OK / VCI_T_ERROR / VCI_T_CLOSED. */
int vci_transport_read(vci_transport *t, uint8_t *buf, size_t max,
                       uint32_t timeout_ms, size_t *got);

/* Пишет ровно len байт (с досылкой). */
int vci_transport_write(vci_transport *t, const uint8_t *buf, size_t len,
                        uint32_t timeout_ms);

/* Сбрасывает входной буфер ОС (используется при рассинхронизации). */
void vci_transport_flush_input(vci_transport *t);

const char *vci_transport_describe(const vci_transport *t);

#ifdef __cplusplus
}
#endif

#endif /* VCI_TRANSPORT_H */
