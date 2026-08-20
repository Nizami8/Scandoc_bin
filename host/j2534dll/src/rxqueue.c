/*
 * rxqueue.c -- кольцевая приёмная очередь одного логического канала.
 *
 * Наполняется фоновым потоком RPC-слоя при получении EVT_MSG_RX,
 * опустошается вызовами PassThruReadMsgs. При переполнении -- старые
 * сообщения НЕ теряются молча: увеличивается dropped_total и один раз
 * взводится overflow_pending, чтобы PassThruReadMsgs смог вернуть
 * ERR_BUFFER_OVERFLOW согласно J2534-1.
 */
#include "dll_internal.h"

#include <stdlib.h>
#include <string.h>

void rxq_init(rx_queue_t *q, uint32_t channel_id)
{
    memset(q, 0, sizeof(*q));
    q->used = 1;
    q->channel_id = channel_id;
    q->mutex = vci_mutex_create();
    q->items = (PASSTHRU_MSG *)calloc(RPC_RXQ_CAPACITY, sizeof(PASSTHRU_MSG));
}

void rxq_destroy(rx_queue_t *q)
{
    if (!q->used) return;
    vci_mutex_destroy(q->mutex);
    free(q->items);
    memset(q, 0, sizeof(*q));
}

void rxq_push(rx_queue_t *q, const PASSTHRU_MSG *m)
{
    if (!q->used) return;
    vci_mutex_lock(q->mutex);
    if (q->count >= RPC_RXQ_CAPACITY) {
        /* Вытесняем самое старое сообщение -- лучше отдать хоть что-то
         * актуальное, чем застрять на устаревших данных. */
        q->head = (q->head + 1u) % RPC_RXQ_CAPACITY;
        q->count--;
        q->dropped_total++;
        q->overflow_pending = 1;
    }
    q->items[q->tail] = *m;
    q->tail = (q->tail + 1u) % RPC_RXQ_CAPACITY;
    q->count++;
    vci_mutex_unlock(q->mutex);
}

uint32_t rxq_pop_many(rx_queue_t *q, PASSTHRU_MSG *out, uint32_t max)
{
    uint32_t n = 0;
    if (!q->used) return 0;
    vci_mutex_lock(q->mutex);
    while (n < max && q->count > 0) {
        out[n++] = q->items[q->head];
        q->head = (q->head + 1u) % RPC_RXQ_CAPACITY;
        q->count--;
    }
    vci_mutex_unlock(q->mutex);
    return n;
}

uint32_t rxq_depth(const rx_queue_t *q)
{
    return q->used ? q->count : 0;
}

int rxq_take_overflow(rx_queue_t *q)
{
    int v;
    if (!q->used) return 0;
    vci_mutex_lock(q->mutex);
    v = q->overflow_pending;
    q->overflow_pending = 0;
    vci_mutex_unlock(q->mutex);
    return v;
}
