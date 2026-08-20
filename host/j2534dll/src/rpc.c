/*
 * rpc.c -- слой "запрос/ответ + события" над VCI-Link v1 (docs/protocol/vci_link_v1.md).
 *
 * Архитектура:
 *  - один фоновый поток (reader) непрерывно читает транспорт, собирает
 *    кадры (с реассемблингом фрагментов) и раздаёт их: ответы -- в
 *    "почтовый ящик" ожидающего вызова, события -- в очереди каналов /
 *    трейс;
 *  - вызовы PassThruXxx обращаются к rpc_call(), которая сериализует
 *    отправителей мьютексом (в один момент времени "в полёте" только один
 *    запрос) и ждёт заполнения почтового ящика поллингом с шагом
 *    RPC_MAILBOX_POLL_MS -- на платформе без переносимых condvar в
 *    host/common/vci_platform это самый простой корректный вариант при
 *    приемлемой для диагностического линка задержке;
 *  - отдельный поток периодически выполняет TIME_SYNC (см. log_format.md
 *    §6), используя тот же rpc_call() -- в этом нет конфликта с reader,
 *    так как реального ожидания на одном и том же потоке нет.
 */
#include "dll_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RPC_IO_READ_SLICE_MS   50u
#define RPC_TIME_SYNC_PERIOD_MS 5000u

struct vci_rpc {
    vci_transport *t;
    vci_trace     *tr;

    vci_mutex *send_mutex;   /* серилизует отправителей rpc_call()          */
    vci_mutex *state_mutex;  /* защищает почтовый ящик, каналы, флаги ниже  */

    uint16_t next_seq;

    int      waiting;
    uint8_t  wait_msg_type;
    uint16_t wait_seq;
    int      response_ready;
    uint8_t  response_payload[RPC_REASSEMBLY_CAP];
    size_t   response_len;

    volatile int running;
    vci_thread *reader_thread;
    vci_thread *timesync_thread;

    int        link_down;
    int64_t    time_offset_us;
    uint64_t   time_rtt_us;
    int        time_synced;

    rx_queue_t channels[RPC_MAX_CHANNELS];
};

/* ------------------------------------------------------------------ */
/* Отправка одного логического сообщения (с фрагментацией)              */
/* ------------------------------------------------------------------ */

static int send_logical(vci_rpc *r, uint8_t flags_base, uint16_t seq, uint8_t msg_type,
                        const uint8_t *payload, size_t len, uint32_t timeout_ms)
{
    uint8_t frame[VCI_MAX_FRAME];
    size_t sent = 0;

    do {
        size_t chunk = len - sent;
        uint8_t flags = flags_base;
        size_t flen;
        if (chunk > VCI_MAX_PAYLOAD) chunk = VCI_MAX_PAYLOAD;
        if (sent + chunk < len) flags |= VCI_FLAG_MORE_FRAGMENTS;

        flen = vci_frame_build(frame, sizeof(frame), flags, seq, msg_type, payload + sent, chunk);
        if (flen == 0) return VCI_T_ERROR;
        vci_trace_link_frame(r->tr, 1, frame, flen);
        {
            int wrc = vci_transport_write(r->t, frame, flen, timeout_ms);
            if (wrc != VCI_T_OK) return wrc;
        }
        sent += chunk;
    } while (sent < len);

    return VCI_T_OK;
}

/* ------------------------------------------------------------------ */
/* rpc_call: отправить запрос, дождаться ответа с тем же seq/msg_type    */
/* ------------------------------------------------------------------ */

int rpc_call(vci_rpc *r, uint8_t msg_type, const uint8_t *req, size_t req_len,
            uint8_t *resp, size_t *resp_len, uint32_t timeout_ms, int *timed_out)
{
    uint16_t seq;
    int rc;
    uint64_t start_us, deadline_us;

    if (timed_out) *timed_out = 0;
    if (!r) return VCI_T_ERROR;

    vci_mutex_lock(r->send_mutex);

    vci_mutex_lock(r->state_mutex);
    seq = r->next_seq++;
    r->waiting = 1;
    r->wait_msg_type = msg_type;
    r->wait_seq = seq;
    r->response_ready = 0;
    r->response_len = 0;
    vci_mutex_unlock(r->state_mutex);

    rc = send_logical(r, 0, seq, msg_type, req, req_len, timeout_ms ? timeout_ms : 1000u);
    if (rc != VCI_T_OK) {
        vci_mutex_lock(r->state_mutex);
        r->waiting = 0;
        vci_mutex_unlock(r->state_mutex);
        vci_mutex_unlock(r->send_mutex);
        return rc;
    }

    start_us = vci_mono_us();
    deadline_us = start_us + (uint64_t)timeout_ms * 1000ull;
    for (;;) {
        int ready = 0;
        vci_mutex_lock(r->state_mutex);
        ready = r->response_ready;
        if (ready) {
            size_t n = r->response_len;
            size_t cap = resp_len ? *resp_len : 0;
            if (n > cap) n = cap;
            if (resp && n) memcpy(resp, r->response_payload, n);
            if (resp_len) *resp_len = n;
            r->waiting = 0;
        }
        vci_mutex_unlock(r->state_mutex);
        if (ready) {
            vci_mutex_unlock(r->send_mutex);
            return VCI_T_OK;
        }
        if (vci_mono_us() >= deadline_us) {
            vci_mutex_lock(r->state_mutex);
            r->waiting = 0;
            vci_mutex_unlock(r->state_mutex);
            vci_mutex_unlock(r->send_mutex);
            if (timed_out) *timed_out = 1;
            return VCI_T_ERROR;
        }
        vci_sleep_ms(RPC_MAILBOX_POLL_MS);
    }
}

/* ------------------------------------------------------------------ */
/* Обработка событий устройства                                        */
/* ------------------------------------------------------------------ */

static rx_queue_t *find_channel_locked(vci_rpc *r, uint32_t channel_id)
{
    uint32_t i;
    for (i = 0; i < RPC_MAX_CHANNELS; i++) {
        if (r->channels[i].used && r->channels[i].channel_id == channel_id) return &r->channels[i];
    }
    return NULL;
}

static void handle_event(vci_rpc *r, uint8_t msg_type, const uint8_t *payload, size_t len)
{
    vci_reader rd;
    vci_reader_init(&rd, payload, len);

    switch (msg_type) {
    case VCI_EVT_MSG_RX: {
        uint32_t channel_id = vci_reader_u32(&rd);
        vci_wire_msg wm;
        size_t consumed;
        const uint8_t *rest = payload + 4;
        size_t rest_len = (len > 4) ? (len - 4) : 0;
        consumed = vci_msg_parse(rest, rest_len, &wm);
        if (consumed) {
            PASSTHRU_MSG m;
            memset(&m, 0, sizeof(m));
            m.ProtocolID = wm.protocol_id;
            m.RxStatus = wm.rx_status;
            m.TxFlags = wm.tx_flags;
            m.Timestamp = wm.timestamp_us;
            m.DataSize = wm.data_size;
            m.ExtraDataIndex = wm.extra_data_index;
            if (wm.data_size && wm.data_size <= sizeof(m.Data)) {
                memcpy(m.Data, wm.data, wm.data_size);
            }
            vci_trace_bus_msg(r->tr, 0, channel_id, &wm);
            {
                rx_queue_t *q;
                vci_mutex_lock(r->state_mutex);
                q = find_channel_locked(r, channel_id);
                vci_mutex_unlock(r->state_mutex);
                if (q) rxq_push(q, &m);
            }
        }
        break;
    }
    case VCI_EVT_LOG_RECORD:
        vci_trace_device_records(r->tr, payload, len);
        break;
    case VCI_EVT_STATUS: {
        uint32_t vbatt_mv;
        (void)vci_reader_u32(&rd); /* uptime_s */
        vbatt_mv = vci_reader_u32(&rd);
        vci_trace_vbatt(r->tr, 0, vbatt_mv);
        break;
    }
    case VCI_EVT_ANALYZER_UPDATE: {
        uint32_t channel_id = vci_reader_u32(&rd);
        uint32_t tlv_len = vci_reader_u32(&rd);
        const uint8_t *tlv = vci_reader_bytes(&rd, tlv_len);
        vci_trace_analyzer(r->tr, channel_id, tlv, tlv_len);
        break;
    }
    default:
        break;
    }
}

static void dispatch_frame(vci_rpc *r, uint8_t flags, uint16_t seq, uint8_t msg_type,
                           const uint8_t *payload, size_t len)
{
    if (flags & VCI_FLAG_IS_RESPONSE) {
        vci_mutex_lock(r->state_mutex);
        if (r->waiting && r->wait_msg_type == msg_type && r->wait_seq == seq) {
            size_t n = len;
            if (n > sizeof(r->response_payload)) n = sizeof(r->response_payload);
            memcpy(r->response_payload, payload, n);
            r->response_len = n;
            r->response_ready = 1;
        }
        vci_mutex_unlock(r->state_mutex);
    } else if (flags & VCI_FLAG_IS_EVENT) {
        handle_event(r, msg_type, payload, len);
    }
}

/* ------------------------------------------------------------------ */
/* Поток чтения транспорта                                             */
/* ------------------------------------------------------------------ */

typedef struct {
    int      active;
    uint8_t  msg_type;
    uint16_t seq;
    uint8_t  buf[RPC_REASSEMBLY_CAP];
    size_t   len;
} reasm_state_t;

static void *reader_main(void *arg)
{
    vci_rpc *r = (vci_rpc *)arg;
    uint8_t iobuf[4096];
    vci_parser parser;
    reasm_state_t reasm;

    vci_parser_init(&parser);
    memset(&reasm, 0, sizeof(reasm));

    while (r->running) {
        size_t got = 0;
        int rc = vci_transport_read(r->t, iobuf, sizeof(iobuf), RPC_IO_READ_SLICE_MS, &got);
        if (rc == VCI_T_CLOSED || rc == VCI_T_ERROR) {
            r->link_down = 1;
            vci_sleep_ms(20);
            continue;
        }
        r->link_down = 0;
        if (got == 0) continue;
        if (vci_parser_push(&parser, iobuf, got) != 0) continue;

        for (;;) {
            vci_frame f;
            vci_parse_result pr = vci_parser_next(&parser, &f);
            if (pr == VCI_PARSE_NEED_MORE) break;
            if (pr != VCI_PARSE_FRAME) continue; /* CRC/длина -- парсер уже отбросил */

            {
                uint8_t raw[VCI_MAX_FRAME];
                size_t rawlen = vci_frame_build(raw, sizeof(raw), f.flags, f.seq, f.msg_type,
                                               f.payload, f.payload_len);
                if (rawlen) vci_trace_link_frame(r->tr, 0, raw, rawlen);
            }

            if (f.flags & VCI_FLAG_MORE_FRAGMENTS) {
                if (!reasm.active || reasm.msg_type != f.msg_type || reasm.seq != f.seq) {
                    reasm.active = 1;
                    reasm.msg_type = f.msg_type;
                    reasm.seq = f.seq;
                    reasm.len = 0;
                }
                if (reasm.len + f.payload_len <= sizeof(reasm.buf)) {
                    memcpy(reasm.buf + reasm.len, f.payload, f.payload_len);
                    reasm.len += f.payload_len;
                }
                continue;
            }

            if (reasm.active && reasm.msg_type == f.msg_type && reasm.seq == f.seq) {
                if (reasm.len + f.payload_len <= sizeof(reasm.buf)) {
                    memcpy(reasm.buf + reasm.len, f.payload, f.payload_len);
                    reasm.len += f.payload_len;
                }
                dispatch_frame(r, f.flags, f.seq, f.msg_type, reasm.buf, reasm.len);
                reasm.active = 0;
                reasm.len = 0;
            } else {
                if (reasm.active) { reasm.active = 0; reasm.len = 0; }
                dispatch_frame(r, f.flags, f.seq, f.msg_type, f.payload, f.payload_len);
            }
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* TIME_SYNC (docs/protocol/vci_link_v1.md §4.15)                       */
/* ------------------------------------------------------------------ */

static int do_time_sync(vci_rpc *r)
{
    uint8_t req[8];
    uint8_t resp[64];
    size_t resp_len = sizeof(resp);
    uint64_t host_t0, host_t3;
    int timed_out = 0;
    int rc;

    host_t0 = vci_mono_us();
    vci_put_u64(req, host_t0);
    rc = rpc_call(r, VCI_MSG_TIME_SYNC, req, sizeof(req), resp, &resp_len, 1000, &timed_out);
    host_t3 = vci_mono_us();
    if (rc != VCI_T_OK || resp_len < 20) return -1;

    {
        vci_reader rd;
        uint32_t status;
        uint64_t dev_rx, dev_tx;
        int64_t offset_us;
        uint64_t rtt_us;

        vci_reader_init(&rd, resp, resp_len);
        status = vci_reader_u32(&rd);
        dev_rx = vci_reader_u64(&rd);
        dev_tx = vci_reader_u64(&rd);
        if (status != STATUS_NOERROR) return -1;

        offset_us = (int64_t)(((int64_t)(dev_rx - host_t0) + (int64_t)(dev_tx - host_t3)) / 2);
        rtt_us = (host_t3 - host_t0) - (dev_tx - dev_rx);

        r->time_offset_us = offset_us;
        r->time_rtt_us = rtt_us;
        r->time_synced = 1;
        vci_trace_time_sync(r->tr, host_t0, dev_rx, dev_tx, host_t3, offset_us, rtt_us);
    }
    return 0;
}

static void *timesync_main(void *arg)
{
    vci_rpc *r = (vci_rpc *)arg;
    uint32_t waited_ms = 0;
    while (r->running) {
        vci_sleep_ms(50);
        waited_ms += 50;
        if (!r->running) break;
        if (waited_ms >= RPC_TIME_SYNC_PERIOD_MS) {
            waited_ms = 0;
            do_time_sync(r);
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Жизненный цикл RPC                                                   */
/* ------------------------------------------------------------------ */

vci_rpc *rpc_open(const vci_config *cfg, vci_trace *tr, char *err, size_t err_size)
{
    vci_rpc *r = (vci_rpc *)calloc(1, sizeof(*r));
    if (!r) return NULL;

    if (vci_transport_open(&cfg->transport, &r->t, err, err_size) != VCI_T_OK) {
        free(r);
        return NULL;
    }
    r->tr = tr;
    r->send_mutex = vci_mutex_create();
    r->state_mutex = vci_mutex_create();
    r->next_seq = 1;
    r->running = 1;

    r->reader_thread = vci_thread_start(reader_main, r);
    if (!r->reader_thread) {
        if (err) snprintf(err, err_size, "не удалось запустить поток чтения VCI-Link");
        r->running = 0;
        vci_transport_close(r->t);
        vci_mutex_destroy(r->send_mutex);
        vci_mutex_destroy(r->state_mutex);
        free(r);
        return NULL;
    }

    do_time_sync(r); /* лучшая попытка сразу; неудача не фатальна */

    r->timesync_thread = vci_thread_start(timesync_main, r);
    return r;
}

void rpc_close(vci_rpc *r)
{
    uint32_t i;
    if (!r) return;
    r->running = 0;
    if (r->timesync_thread) vci_thread_join(r->timesync_thread);
    if (r->reader_thread) vci_thread_join(r->reader_thread);
    vci_transport_close(r->t);
    for (i = 0; i < RPC_MAX_CHANNELS; i++) {
        if (r->channels[i].used) rxq_destroy(&r->channels[i]);
    }
    vci_mutex_destroy(r->send_mutex);
    vci_mutex_destroy(r->state_mutex);
    free(r);
}

rx_queue_t *rpc_channel_open(vci_rpc *r, uint32_t channel_id)
{
    uint32_t i;
    if (!r) return NULL;
    vci_mutex_lock(r->state_mutex);
    for (i = 0; i < RPC_MAX_CHANNELS; i++) {
        if (!r->channels[i].used) {
            rxq_init(&r->channels[i], channel_id);
            vci_mutex_unlock(r->state_mutex);
            return &r->channels[i];
        }
    }
    vci_mutex_unlock(r->state_mutex);
    return NULL;
}

void rpc_channel_close(vci_rpc *r, uint32_t channel_id)
{
    uint32_t i;
    if (!r) return;
    vci_mutex_lock(r->state_mutex);
    for (i = 0; i < RPC_MAX_CHANNELS; i++) {
        if (r->channels[i].used && r->channels[i].channel_id == channel_id) {
            rxq_destroy(&r->channels[i]);
            break;
        }
    }
    vci_mutex_unlock(r->state_mutex);
}

rx_queue_t *rpc_channel_find(vci_rpc *r, uint32_t channel_id)
{
    rx_queue_t *q;
    if (!r) return NULL;
    vci_mutex_lock(r->state_mutex);
    q = find_channel_locked(r, channel_id);
    vci_mutex_unlock(r->state_mutex);
    return q;
}

int64_t rpc_time_offset_us(const vci_rpc *r)
{
    return r ? r->time_offset_us : 0;
}
