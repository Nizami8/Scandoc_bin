#include "diag/analyzer.h"

#include <string.h>

/* Известные коды NRC в порядке enum analyzer_known_nrc_t — индекс в этом
 * массиве совпадает с индексом счётчика в analyzer_sid_entry_t.nrc_counts. */
static const uint8_t s_known_nrc[ANALYZER_NRC_TABLE_SIZE] = {
    NRC_GENERAL_REJECT, NRC_SERVICE_NOT_SUPPORTED, NRC_SUBFUNCTION_NOT_SUPPORTED,
    NRC_INCORRECT_LENGTH, NRC_CONDITIONS_NOT_CORRECT, NRC_REQUEST_SEQUENCE_ERROR,
    NRC_REQUEST_OUT_OF_RANGE, NRC_SECURITY_ACCESS_DENIED, NRC_INVALID_KEY,
    NRC_EXCEED_ATTEMPTS, NRC_TIME_DELAY_NOT_EXPIRED, NRC_RESPONSE_PENDING,
    NRC_SUBFUNCTION_NOT_SUPPORTED_ACTIVE_SESSION, NRC_SERVICE_NOT_SUPPORTED_ACTIVE_SESSION,
};

static uint32_t nrc_slot_index(uint8_t nrc)
{
    for (uint32_t i = 0; i < ANALYZER_NRC_TABLE_SIZE; ++i) {
        if (s_known_nrc[i] == nrc) {
            return i;
        }
    }
    return ANALYZER_NRC_OTHER_INDEX;
}

void analyzer_init(analyzer_channel_t *ch)
{
    memset(ch, 0, sizeof(*ch));
}

void analyzer_reset_stats(analyzer_channel_t *ch)
{
    analyzer_init(ch);
}

void analyzer_on_can_frame(analyzer_channel_t *ch, uint32_t can_id, bool extended,
                           vci_time_us_t now_us)
{
    if (ch == NULL) {
        return;
    }
    ch->frames_total++;

    for (uint32_t i = 0; i < ch->can_id_count; ++i) {
        if (ch->can_ids[i].can_id == can_id && ch->can_ids[i].extended == extended) {
            ch->can_ids[i].frame_count++;
            ch->can_ids[i].last_seen_us = now_us;
            return;
        }
    }
    if (ch->can_id_count < ANALYZER_MAX_CAN_IDS) {
        analyzer_can_id_entry_t *e = &ch->can_ids[ch->can_id_count++];
        e->can_id = can_id;
        e->extended = extended;
        e->frame_count = 1u;
        e->last_seen_us = now_us;
    } else {
        ch->can_id_table_overflow++;
    }
}

static analyzer_sid_entry_t *find_or_create_sid(analyzer_channel_t *ch, uint8_t sid)
{
    for (uint32_t i = 0; i < ch->sid_count; ++i) {
        if (ch->sids[i].sid == sid) {
            return &ch->sids[i];
        }
    }
    if (ch->sid_count < ANALYZER_MAX_SID_ENTRIES) {
        analyzer_sid_entry_t *e = &ch->sids[ch->sid_count++];
        memset(e, 0, sizeof(*e));
        e->sid = sid;
        return e;
    }
    ch->sid_table_overflow++;
    return NULL;
}

/* Извлекает DID/PID из тела запроса/ответа для сервисов, у которых он есть
 * на фиксированном месте. Возвращает false, если для этого SID DID не
 * распознаётся (тогда analyzer_sid_entry_t.has_did остаётся как было). */
static bool extract_did(uint8_t sid, const uint8_t *data, uint32_t len, uint16_t *out_did)
{
    switch (sid) {
    case 0x22u: /* UDS ReadDataByIdentifier (sid здесь уже «логический», без +0x40 у ответа) */
    case 0x2Eu: /* UDS WriteDataByIdentifier */
        if (len >= 3u) {
            *out_did = (uint16_t)(((uint16_t)data[1] << 8) | data[2]);
            return true;
        }
        return false;
    case 0x21u: /* KWP ReadDataByLocalIdentifier */
    case 0x01u: /* OBD-II Mode 01 (текущие данные), «DID» = PID */
        if (len >= 2u) {
            *out_did = data[1];
            return true;
        }
        return false;
    default:
        return false;
    }
}

static void update_latency(analyzer_latency_t *lat, uint32_t latency_us)
{
    if (lat->count == 0u) {
        lat->min_us = latency_us;
        lat->max_us = latency_us;
    } else {
        if (latency_us < lat->min_us) {
            lat->min_us = latency_us;
        }
        if (latency_us > lat->max_us) {
            lat->max_us = latency_us;
        }
    }
    lat->sum_us += latency_us;
    lat->count++;

    const uint32_t latency_ms = latency_us / 1000u;
    uint32_t idx = latency_ms / ANALYZER_LATENCY_BUCKET0_MS;
    if (idx >= ANALYZER_LATENCY_BUCKETS) {
        idx = ANALYZER_LATENCY_BUCKETS - 1u;
    }
    lat->histogram[idx]++;
}

void analyzer_on_message(analyzer_channel_t *ch, bool is_request, const uint8_t *data,
                         uint32_t len, vci_time_us_t now_us)
{
    if (ch == NULL || data == NULL || len == 0u) {
        return;
    }

    if (is_request) {
        ch->requests_total++;
        ch->request_pending = true;
        ch->request_sent_us = now_us;
        ch->request_sid = data[0];

        if (data[0] == 0x3Eu) { /* tester present: UDS и KWP2000 используют один SID */
            if (ch->tester_present_seen) {
                const uint32_t period_us =
                    (uint32_t)(now_us - ch->last_tester_present_us);
                ch->tester_present_period_ms = period_us / 1000u;
            }
            ch->tester_present_seen = true;
            ch->last_tester_present_us = now_us;
        }

        analyzer_sid_entry_t *e = find_or_create_sid(ch, data[0]);
        if (e != NULL) {
            uint16_t did;
            if (extract_did(data[0], data, len, &did)) {
                e->has_did = true;
                e->did = did;
            }
        }
        return;
    }

    ch->responses_total++;
    if (ch->request_pending) {
        const uint32_t latency_us = (uint32_t)(now_us - ch->request_sent_us);
        update_latency(&ch->latency, latency_us);
        ch->request_pending = false;
    }

    bool negative = false;
    uint8_t sid = data[0];
    uint8_t nrc = 0u;
    if (data[0] == 0x7Fu && len >= 3u) {
        negative = true;
        sid = data[1];
        nrc = data[2];
    } else if (data[0] >= 0x40u) {
        sid = (uint8_t)(data[0] - 0x40u);
    }

    analyzer_sid_entry_t *e = find_or_create_sid(ch, sid);
    if (e == NULL) {
        return;
    }
    if (negative) {
        e->neg_count++;
        e->nrc_counts[nrc_slot_index(nrc)]++;
    } else {
        e->pos_count++;
        uint16_t did;
        if (extract_did(sid, data, len, &did)) {
            e->has_did = true;
            e->did = did;
        }
    }
}

void analyzer_feed_bus_baud(analyzer_channel_t *ch, uint32_t baud)
{
    if (ch != NULL && baud != 0u) {
        ch->detected_bus_baud = baud;
    }
}

void analyzer_feed_isotp_fc(analyzer_channel_t *ch, bool fc_seen, uint32_t bs,
                           uint32_t stmin_us)
{
    if (ch == NULL) {
        return;
    }
    ch->isotp_fc_seen = fc_seen;
    if (fc_seen) {
        ch->detected_isotp_bs = bs;
        ch->detected_isotp_stmin_us = stmin_us;
    }
}

/* --------------------------------------------------------------------------
 * Сериализация в TLV (тег u8, длина u16 LE, значение). Формат описан в
 * docs/firmware/parameter_derivation.md — он НЕ зафиксирован в J2534, это
 * собственный формат прошивки; host/tools разбирает его так же по тегам.
 * ------------------------------------------------------------------------ */

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    bool overflow;
} tlv_writer_t;

static void tlv_begin(tlv_writer_t *w, uint8_t tag, uint16_t len)
{
    if (w->overflow || w->pos + 3u + len > w->cap) {
        w->overflow = true;
        return;
    }
    w->buf[w->pos++] = tag;
    vci_wr_u16(&w->buf[w->pos], len);
    w->pos += 2u;
}

static void tlv_u8(tlv_writer_t *w, uint8_t v)
{
    if (w->overflow || w->pos + 1u > w->cap) {
        w->overflow = true;
        return;
    }
    w->buf[w->pos++] = v;
}

static void tlv_u16(tlv_writer_t *w, uint16_t v)
{
    if (w->overflow || w->pos + 2u > w->cap) {
        w->overflow = true;
        return;
    }
    vci_wr_u16(&w->buf[w->pos], v);
    w->pos += 2u;
}

static void tlv_u32(tlv_writer_t *w, uint32_t v)
{
    if (w->overflow || w->pos + 4u > w->cap) {
        w->overflow = true;
        return;
    }
    vci_wr_u32(&w->buf[w->pos], v);
    w->pos += 4u;
}

static void tlv_u64(tlv_writer_t *w, uint64_t v)
{
    if (w->overflow || w->pos + 8u > w->cap) {
        w->overflow = true;
        return;
    }
    vci_wr_u64(&w->buf[w->pos], v);
    w->pos += 8u;
}

size_t analyzer_serialize(const analyzer_channel_t *ch, uint8_t channel_id, uint8_t *out,
                          size_t out_cap)
{
    if (ch == NULL || out == NULL) {
        return 0u;
    }
    tlv_writer_t w = {.buf = out, .cap = out_cap, .pos = 0u, .overflow = false};

    if (out_cap < 1u) {
        return 0u;
    }
    out[w.pos++] = channel_id;

    /* Тег 0x01: битрейт шины. */
    tlv_begin(&w, 0x01u, 4u);
    tlv_u32(&w, ch->detected_bus_baud);

    /* Тег 0x02: ISO-TP FC (fc_seen, bs, stmin_us). */
    tlv_begin(&w, 0x02u, 1u + 1u + 4u);
    tlv_u8(&w, ch->isotp_fc_seen ? 1u : 0u);
    tlv_u8(&w, (uint8_t)ch->detected_isotp_bs);
    tlv_u32(&w, ch->detected_isotp_stmin_us);

    /* Тег 0x03: латентность запрос-ответ. */
    tlv_begin(&w, 0x03u, 4u + 4u + 8u + 4u + (uint16_t)(ANALYZER_LATENCY_BUCKETS * 4u));
    tlv_u32(&w, ch->latency.min_us);
    tlv_u32(&w, ch->latency.max_us);
    tlv_u64(&w, ch->latency.sum_us);
    tlv_u32(&w, ch->latency.count);
    for (uint32_t i = 0; i < ANALYZER_LATENCY_BUCKETS; ++i) {
        tlv_u32(&w, ch->latency.histogram[i]);
    }

    /* Тег 0x04: период tester-present. */
    tlv_begin(&w, 0x04u, 1u + 4u);
    tlv_u8(&w, ch->tester_present_seen ? 1u : 0u);
    tlv_u32(&w, ch->tester_present_period_ms);

    /* Тег 0x05: карта CAN ID (переменная длина). */
    {
        const uint16_t entry_len = 4u + 1u + 4u;
        const uint16_t body_len = (uint16_t)(2u + ch->can_id_count * entry_len);
        tlv_begin(&w, 0x05u, body_len);
        tlv_u16(&w, (uint16_t)ch->can_id_count);
        for (uint32_t i = 0; i < ch->can_id_count; ++i) {
            tlv_u32(&w, ch->can_ids[i].can_id);
            tlv_u8(&w, ch->can_ids[i].extended ? 1u : 0u);
            tlv_u32(&w, ch->can_ids[i].frame_count);
        }
    }

    /* Тег 0x06: карта SID/DID/NRC (переменная длина). */
    {
        const uint16_t entry_len =
            1u + 1u + 2u + 4u + 4u + (uint16_t)(ANALYZER_NRC_SLOTS * 4u);
        const uint16_t body_len = (uint16_t)(2u + ch->sid_count * entry_len);
        tlv_begin(&w, 0x06u, body_len);
        tlv_u16(&w, (uint16_t)ch->sid_count);
        for (uint32_t i = 0; i < ch->sid_count; ++i) {
            const analyzer_sid_entry_t *e = &ch->sids[i];
            tlv_u8(&w, e->sid);
            tlv_u8(&w, e->has_did ? 1u : 0u);
            tlv_u16(&w, e->did);
            tlv_u32(&w, e->pos_count);
            tlv_u32(&w, e->neg_count);
            for (uint32_t n = 0; n < ANALYZER_NRC_SLOTS; ++n) {
                tlv_u32(&w, e->nrc_counts[n]);
            }
        }
    }

    /* Тег 0x07: суммарные счётчики. */
    tlv_begin(&w, 0x07u, 4u + 4u + 4u);
    tlv_u32(&w, ch->frames_total);
    tlv_u32(&w, ch->requests_total);
    tlv_u32(&w, ch->responses_total);

    return w.overflow ? 0u : w.pos;
}
