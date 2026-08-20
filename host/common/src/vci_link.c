/*
 * vci_link.c -- реализация кодека кадров VCI-Link v1.
 * Никаких выделений памяти: всё через буферы вызывающей стороны.
 */
#include "vci_link.h"

#include <string.h>

/* ------------------------------------------------------------------ */
/* CRC-16/CCITT-FALSE                                                  */
/* ------------------------------------------------------------------ */
uint16_t vci_crc16_update(uint16_t crc, const uint8_t *data, size_t len)
{
    size_t i;
    unsigned b;
    for (i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (b = 0; b < 8; b++) {
            if (crc & 0x8000u) {
                crc = (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

uint16_t vci_crc16_ccitt_false(const uint8_t *data, size_t len)
{
    return vci_crc16_update(0xFFFFu, data, len);
}

/* ------------------------------------------------------------------ */
/* LE-помощники                                                        */
/* ------------------------------------------------------------------ */
void vci_put_u8(uint8_t *p, uint8_t v) { p[0] = v; }

void vci_put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

void vci_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

void vci_put_u64(uint8_t *p, uint64_t v)
{
    vci_put_u32(p, (uint32_t)(v & 0xFFFFFFFFull));
    vci_put_u32(p + 4, (uint32_t)((v >> 32) & 0xFFFFFFFFull));
}

uint8_t  vci_get_u8 (const uint8_t *p) { return p[0]; }

uint16_t vci_get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

uint32_t vci_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t vci_get_u64(const uint8_t *p)
{
    return (uint64_t)vci_get_u32(p) | ((uint64_t)vci_get_u32(p + 4) << 32);
}

/* ------------------------------------------------------------------ */
/* Сборка кадра                                                        */
/* ------------------------------------------------------------------ */
size_t vci_frame_build(uint8_t *out, size_t out_size,
                       uint8_t flags, uint16_t seq, uint8_t msg_type,
                       const uint8_t *payload, size_t payload_len)
{
    size_t total;
    uint16_t crc;

    if (!out || payload_len > VCI_MAX_PAYLOAD) return 0;
    total = payload_len + VCI_FRAME_OVERHEAD;
    if (out_size < total) return 0;

    out[0] = VCI_SYNC0;
    out[1] = VCI_SYNC1;
    out[2] = flags;
    vci_put_u16(out + 3, seq);
    out[5] = msg_type;
    vci_put_u16(out + 6, (uint16_t)payload_len);
    if (payload_len && payload) {
        memcpy(out + VCI_FRAME_HEADER_SIZE, payload, payload_len);
    }
    /* CRC: flags..payload включительно, т.е. с байта 2. */
    crc = vci_crc16_ccitt_false(out + 2, payload_len + (VCI_FRAME_HEADER_SIZE - 2));
    vci_put_u16(out + VCI_FRAME_HEADER_SIZE + payload_len, crc);
    return total;
}

/* ------------------------------------------------------------------ */
/* Инкрементальный парсер                                              */
/* ------------------------------------------------------------------ */
void vci_parser_init(vci_parser *p)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
}

int vci_parser_push(vci_parser *p, const uint8_t *data, size_t len)
{
    if (!p || !data) return -1;
    if (len > sizeof(p->buf) - p->len) {
        /* Поток рассинхронизован или сторона прислала мусор: чистим. */
        p->len = 0;
        if (len > sizeof(p->buf)) return -1;
    }
    memcpy(p->buf + p->len, data, len);
    p->len += len;
    return 0;
}

static void parser_consume(vci_parser *p, size_t n)
{
    if (n >= p->len) {
        p->len = 0;
    } else {
        memmove(p->buf, p->buf + n, p->len - n);
        p->len -= n;
    }
}

vci_parse_result vci_parser_next(vci_parser *p, vci_frame *out_frame)
{
    if (!p || !out_frame) return VCI_PARSE_NEED_MORE;

    for (;;) {
        size_t i = 0;
        uint16_t payload_len, crc_calc, crc_frame;
        size_t total;

        /* Ищем синхропоследовательность. */
        while (i + 1 < p->len && !(p->buf[i] == VCI_SYNC0 && p->buf[i + 1] == VCI_SYNC1)) {
            i++;
        }
        if (i > 0) {
            p->stat_resync_bytes += (uint32_t)i;
            parser_consume(p, i);
        }
        if (p->len < 2) return VCI_PARSE_NEED_MORE;
        if (!(p->buf[0] == VCI_SYNC0 && p->buf[1] == VCI_SYNC1)) {
            /* Остался один байт-кандидат: ждём продолжения. */
            return VCI_PARSE_NEED_MORE;
        }
        if (p->len < VCI_FRAME_HEADER_SIZE) return VCI_PARSE_NEED_MORE;

        payload_len = vci_get_u16(p->buf + 6);
        if (payload_len > VCI_MAX_PAYLOAD) {
            /* Заведомо битый заголовок: сдвигаемся на 2 байта и ищем снова. */
            parser_consume(p, 2);
            p->stat_crc_errors++;
            return VCI_PARSE_BAD_LEN;
        }
        total = (size_t)payload_len + VCI_FRAME_OVERHEAD;
        if (p->len < total) return VCI_PARSE_NEED_MORE;

        crc_calc = vci_crc16_ccitt_false(p->buf + 2,
                                        (size_t)payload_len + (VCI_FRAME_HEADER_SIZE - 2));
        crc_frame = vci_get_u16(p->buf + VCI_FRAME_HEADER_SIZE + payload_len);
        if (crc_calc != crc_frame) {
            parser_consume(p, 2);
            p->stat_crc_errors++;
            return VCI_PARSE_BAD_CRC;
        }

        out_frame->flags = p->buf[2];
        out_frame->seq = vci_get_u16(p->buf + 3);
        out_frame->msg_type = p->buf[5];
        out_frame->payload_len = payload_len;
        if (payload_len) {
            memcpy(p->payload, p->buf + VCI_FRAME_HEADER_SIZE, payload_len);
        }
        out_frame->payload = p->payload;
        parser_consume(p, total);
        p->stat_frames++;
        return VCI_PARSE_FRAME;
    }
}

/* ------------------------------------------------------------------ */
/* Сериализация сообщения                                              */
/* ------------------------------------------------------------------ */
size_t vci_msg_serialize(uint8_t *out, size_t out_size, const vci_wire_msg *m)
{
    size_t need;
    if (!out || !m) return 0;
    need = VCI_MSG_HDR_SIZE + m->data_size;
    if (out_size < need) return 0;
    vci_put_u32(out + 0,  m->protocol_id);
    vci_put_u32(out + 4,  m->rx_status);
    vci_put_u32(out + 8,  m->tx_flags);
    vci_put_u32(out + 12, m->timestamp_us);
    vci_put_u32(out + 16, m->data_size);
    vci_put_u32(out + 20, m->extra_data_index);
    if (m->data_size && m->data) {
        memcpy(out + VCI_MSG_HDR_SIZE, m->data, m->data_size);
    }
    return need;
}

size_t vci_msg_parse(const uint8_t *in, size_t in_size, vci_wire_msg *out)
{
    uint32_t data_size;
    if (!in || !out || in_size < VCI_MSG_HDR_SIZE) return 0;
    data_size = vci_get_u32(in + 16);
    if (data_size > VCI_MAX_PAYLOAD || (size_t)data_size + VCI_MSG_HDR_SIZE > in_size) {
        return 0;
    }
    out->protocol_id      = vci_get_u32(in + 0);
    out->rx_status        = vci_get_u32(in + 4);
    out->tx_flags         = vci_get_u32(in + 8);
    out->timestamp_us     = vci_get_u32(in + 12);
    out->data_size        = data_size;
    out->extra_data_index = vci_get_u32(in + 20);
    out->data             = (data_size ? in + VCI_MSG_HDR_SIZE : NULL);
    return VCI_MSG_HDR_SIZE + data_size;
}

/* ------------------------------------------------------------------ */
/* Writer / Reader                                                     */
/* ------------------------------------------------------------------ */
void vci_writer_init(vci_writer *w, uint8_t *buf, size_t size)
{
    w->buf = buf;
    w->size = size;
    w->pos = 0;
    w->overflow = 0;
}

static uint8_t *w_reserve(vci_writer *w, size_t n)
{
    uint8_t *p;
    if (w->overflow || w->pos + n > w->size) { w->overflow = 1; return NULL; }
    p = w->buf + w->pos;
    w->pos += n;
    return p;
}

void vci_writer_u8(vci_writer *w, uint8_t v)
{
    uint8_t *p = w_reserve(w, 1);
    if (p) vci_put_u8(p, v);
}
void vci_writer_u16(vci_writer *w, uint16_t v)
{
    uint8_t *p = w_reserve(w, 2);
    if (p) vci_put_u16(p, v);
}
void vci_writer_u32(vci_writer *w, uint32_t v)
{
    uint8_t *p = w_reserve(w, 4);
    if (p) vci_put_u32(p, v);
}
void vci_writer_u64(vci_writer *w, uint64_t v)
{
    uint8_t *p = w_reserve(w, 8);
    if (p) vci_put_u64(p, v);
}
void vci_writer_bytes(vci_writer *w, const void *data, size_t len)
{
    uint8_t *p;
    if (len == 0) return;
    p = w_reserve(w, len);
    if (p && data) memcpy(p, data, len);
}
void vci_writer_str(vci_writer *w, const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (n > 0xFFFFu) n = 0xFFFFu;
    vci_writer_u16(w, (uint16_t)n);
    vci_writer_bytes(w, s, n);
}

void vci_reader_init(vci_reader *r, const uint8_t *buf, size_t size)
{
    r->buf = buf;
    r->size = size;
    r->pos = 0;
    r->underflow = 0;
}

static const uint8_t *r_take(vci_reader *r, size_t n)
{
    const uint8_t *p;
    if (r->underflow || r->pos + n > r->size) { r->underflow = 1; return NULL; }
    p = r->buf + r->pos;
    r->pos += n;
    return p;
}

uint8_t vci_reader_u8(vci_reader *r)
{
    const uint8_t *p = r_take(r, 1);
    return p ? vci_get_u8(p) : 0;
}
uint16_t vci_reader_u16(vci_reader *r)
{
    const uint8_t *p = r_take(r, 2);
    return p ? vci_get_u16(p) : 0;
}
uint32_t vci_reader_u32(vci_reader *r)
{
    const uint8_t *p = r_take(r, 4);
    return p ? vci_get_u32(p) : 0;
}
uint64_t vci_reader_u64(vci_reader *r)
{
    const uint8_t *p = r_take(r, 8);
    return p ? vci_get_u64(p) : 0;
}
const uint8_t *vci_reader_bytes(vci_reader *r, size_t len)
{
    return r_take(r, len);
}
size_t vci_reader_remaining(const vci_reader *r)
{
    return (r->pos <= r->size) ? (r->size - r->pos) : 0;
}
