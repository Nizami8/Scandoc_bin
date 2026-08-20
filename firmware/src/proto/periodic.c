#include "proto/periodic.h"

#include <string.h>

/* Минимальный период по J2534-1 (PassThruStartPeriodicMsg): 5..65535 мс. */
#define PERIODIC_MIN_PERIOD_MS 5u
#define PERIODIC_MAX_PERIOD_MS 65535u

void periodic_queue_init(periodic_queue_t *q)
{
    memset(q, 0, sizeof(*q));
    q->next_id = 1u;
}

j2534_status_t periodic_add(periodic_queue_t *q, const uint8_t *data, uint32_t data_len,
                            uint32_t tx_flags, uint32_t period_ms, vci_time_us_t now_us,
                            uint32_t *out_id)
{
    if (q == NULL || data == NULL || out_id == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    if (data_len == 0u || data_len > VCI_PERIODIC_MAX_DATA) {
        return J2534_ERR_INVALID_MSG;
    }
    if (period_ms < PERIODIC_MIN_PERIOD_MS || period_ms > PERIODIC_MAX_PERIOD_MS) {
        return J2534_ERR_INVALID_TIME_INTERVAL;
    }

    for (uint32_t i = 0; i < VCI_MAX_PERIODIC_PER_CHANNEL; ++i) {
        periodic_slot_t *s = &q->items[i];
        if (s->used) {
            continue;
        }
        memset(s, 0, sizeof(*s));
        s->used = true;
        s->id = q->next_id++;
        s->period_ms = period_ms;
        memcpy(s->data, data, data_len);
        s->data_len = data_len;
        s->tx_flags = tx_flags;
        s->next_due_us = now_us + (vci_time_us_t)period_ms * 1000u;
        *out_id = s->id;
        return J2534_STATUS_NOERROR;
    }
    return J2534_ERR_EXCEEDED_LIMIT;
}

j2534_status_t periodic_remove(periodic_queue_t *q, uint32_t id)
{
    if (q == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    for (uint32_t i = 0; i < VCI_MAX_PERIODIC_PER_CHANNEL; ++i) {
        if (q->items[i].used && q->items[i].id == id) {
            memset(&q->items[i], 0, sizeof(q->items[i]));
            return J2534_STATUS_NOERROR;
        }
    }
    return J2534_ERR_INVALID_MSG_ID;
}

void periodic_clear(periodic_queue_t *q)
{
    const uint32_t next = q->next_id;
    memset(q->items, 0, sizeof(q->items));
    q->next_id = next;
}

uint32_t periodic_count(const periodic_queue_t *q)
{
    uint32_t n = 0u;
    for (uint32_t i = 0; i < VCI_MAX_PERIODIC_PER_CHANNEL; ++i) {
        if (q->items[i].used) {
            n++;
        }
    }
    return n;
}

periodic_slot_t *periodic_poll(periodic_queue_t *q, vci_time_us_t now_us)
{
    if (q == NULL) {
        return NULL;
    }
    for (uint32_t i = 0; i < VCI_MAX_PERIODIC_PER_CHANNEL; ++i) {
        periodic_slot_t *s = &q->items[i];
        if (s->used && now_us >= s->next_due_us) {
            return s;
        }
    }
    return NULL;
}

void periodic_mark_sent(periodic_slot_t *slot, vci_time_us_t now_us)
{
    if (slot == NULL) {
        return;
    }
    slot->sent_count++;
    slot->last_sent_us = now_us;
    slot->next_due_us = now_us + (vci_time_us_t)slot->period_ms * 1000u;
}
