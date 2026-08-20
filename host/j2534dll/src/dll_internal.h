/*
 * dll_internal.h -- внутреннее состояние host/j2534dll.
 *
 * Публичный API -- j2534.h/j2534_ext.h из host/common/include. Здесь --
 * то, что реализует протокол VCI-Link v1 (docs/protocol/vci_link_v1.md)
 * над транспортом и хранит состояние устройств/каналов на стороне хоста.
 */
#ifndef VCI_J2534DLL_INTERNAL_H
#define VCI_J2534DLL_INTERNAL_H

#include "j2534.h"
#include "vci_config.h"
#include "vci_link.h"
#include "vci_platform.h"
#include "vci_trace.h"
#include "vci_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VCI_DLL_VERSION "1.0.0"
#define VCI_DLL_API_VERSION "04.04"

#define RPC_MAX_CHANNELS      8u
#define RPC_MAX_DEVICES       8u
#define RPC_RXQ_CAPACITY      2048u
#define RPC_REASSEMBLY_CAP    16384u
#define RPC_MAILBOX_POLL_MS   2u

/* ------------------------------------------------------------------ */
/* Приёмная очередь одного логического канала                          */
/* ------------------------------------------------------------------ */
typedef struct {
    int       used;
    uint32_t  channel_id;
    vci_mutex *mutex;
    PASSTHRU_MSG *items;   /* кольцевой буфер, RPC_RXQ_CAPACITY элементов */
    uint32_t  head;
    uint32_t  tail;
    uint32_t  count;
    uint32_t  dropped_total;
    int       overflow_pending;  /* ERR_BUFFER_OVERFLOW ещё не сообщён вызывающему */
} rx_queue_t;

void rxq_init(rx_queue_t *q, uint32_t channel_id);
void rxq_destroy(rx_queue_t *q);
void rxq_push(rx_queue_t *q, const PASSTHRU_MSG *m);
/* Забирает до max сообщений в out. Возвращает сколько забрал. */
uint32_t rxq_pop_many(rx_queue_t *q, PASSTHRU_MSG *out, uint32_t max);
uint32_t rxq_depth(const rx_queue_t *q);
int      rxq_take_overflow(rx_queue_t *q);

/* ------------------------------------------------------------------ */
/* RPC-слой: запрос/ответ + фоновый поток чтения событий                */
/* ------------------------------------------------------------------ */
typedef struct vci_rpc vci_rpc;

vci_rpc *rpc_open(const vci_config *cfg, vci_trace *tr, char *err, size_t err_size);
void     rpc_close(vci_rpc *r);

/* Отправляет запрос и ждёт ответ с тем же msg_type/seq. payload запроса
 * собирается вызывающим в req[0..req_len). Ответ (после общего u32 status,
 * ЕГО включает сам буфер) копируется в resp[0..*resp_len), *resp_len -- на
 * входе размер буфера, на выходе -- фактическая длина. Возвращает
 * VCI_T_OK/VCI_T_ERROR/VCI_T_CLOSED, либо VCI_T_ERROR при таймауте
 * (таймаут дополнительно сигнализируется через *timed_out=1). */
int rpc_call(vci_rpc *r, uint8_t msg_type, const uint8_t *req, size_t req_len,
            uint8_t *resp, size_t *resp_len, uint32_t timeout_ms, int *timed_out);

/* Регистрирует/снимает канал в таблице маршрутизации EVT_MSG_RX. */
rx_queue_t *rpc_channel_open(vci_rpc *r, uint32_t channel_id);
void        rpc_channel_close(vci_rpc *r, uint32_t channel_id);
rx_queue_t *rpc_channel_find(vci_rpc *r, uint32_t channel_id);

/* Последний результат TIME_SYNC (для диагностики/тестов). */
int64_t  rpc_time_offset_us(const vci_rpc *r);

/* ------------------------------------------------------------------ */
/* Последняя ошибка (per-thread, см. j2534_notes.md §2)                 */
/* ------------------------------------------------------------------ */
void        last_error_set(const char *api_name, uint32_t code, const char *context);
void        last_error_clear(void);
const char *last_error_get(void);

/* ------------------------------------------------------------------ */
/* Глобальное состояние модуля                                        */
/* ------------------------------------------------------------------ */
typedef struct {
    int       used;
    uint32_t  device_id;
} device_slot_t;

typedef struct {
    int       used;
    uint32_t  channel_id;
    uint32_t  device_id;
    uint32_t  protocol_id;
} channel_slot_t;

typedef struct {
    vci_mutex     *mutex;      /* защищает всё состояние модуля целиком */
    int            open_count; /* сколько раз PassThruOpen без Close    */
    vci_config     cfg;
    vci_trace     *trace;
    vci_rpc       *rpc;
    uint32_t       next_device_id;
    uint32_t       wire_device_id;      /* идентификатор устройства на проводе (один на все логические Open) */
    char           firmware_version[80];
    device_slot_t  devices[RPC_MAX_DEVICES];
    channel_slot_t channels[RPC_MAX_CHANNELS];
} dll_state_t;

extern dll_state_t g_dll;

/* Инициализирует g_dll.mutex и константы. Вызывается из конструктора
 * модуля (dll_main.c), до появления конкурентных потоков. */
void dll_state_construct(void);

/* Гарантирует, что транспорт/трейсер открыты (вызывается из PassThruOpen). */
int  dll_ensure_started(char *err, size_t err_size);
/* Останавливает всё, когда закрыт последний device_id. */
void dll_maybe_stop(void);

channel_slot_t *dll_find_channel(uint32_t channel_id);
device_slot_t  *dll_find_device(uint32_t device_id);

#ifdef __cplusplus
}
#endif

#endif /* VCI_J2534DLL_INTERNAL_H */
