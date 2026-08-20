/*
 * vci_trace.h -- слой трассировки полной точности.
 *
 * Два синка, пишутся одновременно:
 *   1) текстовый лог  <prefix>-<pid>-<time>.log   -- для человека;
 *   2) бинарный лог   <prefix>-<pid>-<time>.vlog  -- для инструментов
 *      (host/tools/vci_log.py). Формат контейнера тот же, что у лога
 *      устройства, различается только поле source в заголовке файла.
 *   3) опционально <prefix>-<pid>-<time>.dev.vlog -- записи, присланные
 *      устройством событиями LOG_RECORD, как есть.
 *
 * Формат описан в docs/protocol/log_format.md.
 *
 * Время: монотонные микросекунды (QueryPerformanceCounter /
 * clock_gettime(CLOCK_MONOTONIC)), плюс длительность вызова в
 * наносекундах.
 */
#ifndef VCI_TRACE_H
#define VCI_TRACE_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "j2534.h"
#include "vci_config.h"
#include "vci_link.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------- Заголовок файла ---------------- */
#define VCI_LOG_MAGIC        "VCILOG1"      /* 7 символов + NUL = 8 байт */
#define VCI_LOG_VERSION      1u
#define VCI_LOG_HEADER_SIZE  64u
#define VCI_LOG_ENDIAN_MARK  0x04030201u

/* source */
#define VCI_LOG_SOURCE_DEVICE 1u
#define VCI_LOG_SOURCE_DLL    2u
#define VCI_LOG_SOURCE_SHIM   3u
#define VCI_LOG_SOURCE_TOOL   4u

/* ---------------- Типы записей ---------------- */
#define VCI_REC_API_ENTER    0x0001u
#define VCI_REC_API_EXIT     0x0002u
#define VCI_REC_LINK_TX      0x0010u
#define VCI_REC_LINK_RX      0x0011u
#define VCI_REC_MSG_TX       0x0020u
#define VCI_REC_MSG_RX       0x0021u
#define VCI_REC_TIME_SYNC    0x0030u
#define VCI_REC_TEXT         0x0040u
#define VCI_REC_CONFIG       0x0050u
#define VCI_REC_VBATT        0x0060u
#define VCI_REC_ERROR        0x0070u
#define VCI_REC_ANALYZER     0x0080u
#define VCI_REC_DEVICE_META  0x0090u

/* ---------------- Теги аргументов ---------------- */
#define VCI_ARG_U32           0x0001u
#define VCI_ARG_HEX32         0x0002u
#define VCI_ARG_PTR           0x0003u
#define VCI_ARG_STR           0x0004u
#define VCI_ARG_BYTES         0x0005u
#define VCI_ARG_PROTOCOL      0x0010u
#define VCI_ARG_ERROR         0x0011u
#define VCI_ARG_IOCTL         0x0012u
#define VCI_ARG_FILTER_TYPE   0x0013u
#define VCI_ARG_CONNECT_FLAGS 0x0014u
#define VCI_ARG_RX_STATUS     0x0015u
#define VCI_ARG_TX_FLAGS      0x0016u
#define VCI_ARG_VOLTAGE       0x0017u
#define VCI_ARG_MSG           0x0020u
#define VCI_ARG_SCONFIG_LIST  0x0021u
#define VCI_ARG_SBYTE_ARRAY   0x0022u
#define VCI_ARG_TIMEOUT       0x0023u
#define VCI_ARG_NUM_MSGS      0x0024u
#define VCI_ARG_MSG_ARRAY     0x0025u

/* Максимальный размер блока аргументов одной записи. */
#define VCI_TRACE_ARG_MAX     8192u
#define VCI_TRACE_TEXT_MAX    4096u

typedef struct vci_trace vci_trace;

/* Контекст одного вызова API. Живёт на стеке вызывающей функции. */
typedef struct {
    vci_trace *tr;
    uint32_t   api_id;
    uint32_t   thread_id;
    uint32_t   call_seq;                      /* связывает ENTER/EXIT, см. log_format.md */
    uint64_t   t_enter_ns;
    int        entered;                       /* ENTER уже записан */
    uint16_t   arg_count;
    size_t     args_len;
    uint8_t    args[VCI_TRACE_ARG_MAX];
    size_t     text_len;
    size_t     text_in_len;                   /* граница входных/выходных аргументов в text[] */
    char       text[VCI_TRACE_TEXT_MAX];
} vci_call;

/* ------------------------------------------------------------------ */
/* Жизненный цикл                                                      */
/* ------------------------------------------------------------------ */
/* component -- короткое имя ("j2534dll" / "j2534shim"), попадает в имя
 * файла и в поле producer. source -- VCI_LOG_SOURCE_*. */
vci_trace *vci_trace_create(const vci_config *cfg, const char *component, uint32_t source);
void       vci_trace_destroy(vci_trace *tr);

/* Базовое время (монотонные мкс) начала трассировки. */
uint64_t vci_trace_t0_us(const vci_trace *tr);

/* Пути созданных файлов (для диагностики; "" если синк выключен). */
const char *vci_trace_text_path(const vci_trace *tr);
const char *vci_trace_binary_path(const vci_trace *tr);
const char *vci_trace_device_path(const vci_trace *tr);

int vci_trace_enabled(const vci_trace *tr, vci_log_level lvl);

/* ------------------------------------------------------------------ */
/* Трассировка вызова API                                              */
/* ------------------------------------------------------------------ */
void vci_call_begin(vci_trace *tr, vci_call *c, uint32_t api_id);

/* Аргументы ВХОДА. Добавлять между begin и in. */
void vci_call_arg_u32   (vci_call *c, const char *name, uint32_t v);
void vci_call_arg_hex32 (vci_call *c, const char *name, uint32_t v);
void vci_call_arg_ptr   (vci_call *c, const char *name, const void *p);
void vci_call_arg_str   (vci_call *c, const char *name, const char *s);
void vci_call_arg_bytes (vci_call *c, const char *name, const uint8_t *d, size_t n);
void vci_call_arg_protocol(vci_call *c, const char *name, uint32_t v);
void vci_call_arg_error (vci_call *c, const char *name, uint32_t v);
void vci_call_arg_ioctl (vci_call *c, const char *name, uint32_t v);
void vci_call_arg_filter_type(vci_call *c, const char *name, uint32_t v);
void vci_call_arg_connect_flags(vci_call *c, const char *name, uint32_t v);
void vci_call_arg_voltage(vci_call *c, const char *name, uint32_t v);
void vci_call_arg_timeout(vci_call *c, const char *name, uint32_t ms);
void vci_call_arg_num_msgs(vci_call *c, const char *name, uint32_t n);
void vci_call_arg_msg   (vci_call *c, const char *name, const PASSTHRU_MSG *m);
void vci_call_arg_msg_array(vci_call *c, const char *name,
                            const PASSTHRU_MSG *m, uint32_t count);
void vci_call_arg_sconfig_list(vci_call *c, const char *name, const SCONFIG_LIST *l);
void vci_call_arg_sbyte_array(vci_call *c, const char *name, const SBYTE_ARRAY *a);

/* Записывает ENTER и переключает накопитель на аргументы ВЫХОДА. */
void vci_call_in(vci_call *c);

/* Записывает EXIT с кодом возврата и длительностью. Возвращает rc,
 * чтобы можно было писать `return vci_call_end(&c, rc);`. */
uint32_t vci_call_end(vci_call *c, uint32_t rc);

/* ------------------------------------------------------------------ */
/* Прочие записи                                                       */
/* ------------------------------------------------------------------ */
void vci_trace_textf(vci_trace *tr, vci_log_level lvl, const char *fmt, ...);
void vci_trace_link_frame(vci_trace *tr, int is_tx, const uint8_t *frame, size_t len);
void vci_trace_bus_msg(vci_trace *tr, int is_tx, uint32_t channel_id,
                       const vci_wire_msg *m);
void vci_trace_time_sync(vci_trace *tr, uint64_t host_t0_us, uint64_t dev_rx_us,
                         uint64_t dev_tx_us, uint64_t host_t3_us,
                         int64_t offset_us, uint64_t rtt_us);
void vci_trace_config(vci_trace *tr, uint32_t channel_id, uint32_t ioctl_id,
                      const SCONFIG *params, uint32_t count);
void vci_trace_vbatt(vci_trace *tr, uint32_t device_id, uint32_t millivolts);
void vci_trace_error(vci_trace *tr, uint32_t code, const char *text);
void vci_trace_analyzer(vci_trace *tr, uint32_t channel_id, const uint8_t *tlv, size_t n);

/* Записи, присланные устройством (событие LOG_RECORD): пишутся как есть
 * в отдельный файл .dev.vlog. */
void vci_trace_device_records(vci_trace *tr, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_TRACE_H */
