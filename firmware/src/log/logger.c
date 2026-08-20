#include "log/logger.h"

#include <string.h>

#include "core/crc16.h"

size_t log_record_encode(uint8_t *out, size_t out_cap, const log_record_hdr_t *hdr,
                         const void *payload)
{
    if (out == NULL || hdr == NULL) {
        return 0u;
    }
    if (hdr->payload_len > VCI_LOG_MAX_PAYLOAD) {
        return 0u;
    }
    if (hdr->payload_len != 0u && payload == NULL) {
        return 0u;
    }
    const size_t total = (size_t)LOG_RECORD_OVERHEAD + hdr->payload_len;
    if (out_cap < total) {
        return 0u;
    }

    out[0] = LOG_RECORD_MAGIC;
    out[1] = hdr->type;
    out[2] = hdr->channel_id;
    out[3] = hdr->direction;
    out[4] = hdr->bus_flags;
    out[5] = 0u; /* reserved */
    vci_wr_u16(&out[6], hdr->seq);
    vci_wr_u64(&out[8], hdr->timestamp_us);
    vci_wr_u16(&out[16], hdr->payload_len);
    if (hdr->payload_len != 0u) {
        memcpy(&out[LOG_RECORD_HDR_LEN], payload, hdr->payload_len);
    }

    const uint16_t crc =
        crc16_ccitt_false(&out[1], (size_t)(LOG_RECORD_HDR_LEN - 1u) + hdr->payload_len);
    vci_wr_u16(&out[LOG_RECORD_HDR_LEN + hdr->payload_len], crc);
    return total;
}

size_t log_record_decode(const uint8_t *in, size_t in_len, log_record_hdr_t *out_hdr,
                         const uint8_t **out_payload)
{
    if (in == NULL || in_len < LOG_RECORD_HDR_LEN) {
        return 0u;
    }
    if (in[0] != LOG_RECORD_MAGIC) {
        return 0u;
    }

    const uint16_t payload_len = vci_rd_u16(&in[16]);
    if (payload_len > VCI_LOG_MAX_PAYLOAD) {
        return 0u;
    }
    const size_t total = (size_t)LOG_RECORD_OVERHEAD + payload_len;
    if (in_len < total) {
        return 0u;
    }

    const uint16_t crc_calc =
        crc16_ccitt_false(&in[1], (size_t)(LOG_RECORD_HDR_LEN - 1u) + payload_len);
    const uint16_t crc_recv = vci_rd_u16(&in[LOG_RECORD_HDR_LEN + payload_len]);
    if (crc_calc != crc_recv) {
        return 0u;
    }

    if (out_hdr != NULL) {
        out_hdr->type = in[1];
        out_hdr->channel_id = in[2];
        out_hdr->direction = in[3];
        out_hdr->bus_flags = in[4];
        out_hdr->seq = vci_rd_u16(&in[6]);
        out_hdr->timestamp_us = vci_rd_u64(&in[8]);
        out_hdr->payload_len = payload_len;
    }
    if (out_payload != NULL) {
        *out_payload = &in[LOG_RECORD_HDR_LEN];
    }
    return total;
}

bool logger_init(logger_t *lg, uint8_t *storage, uint32_t storage_cap,
                 const logger_sinks_t *sinks)
{
    if (lg == NULL) {
        return false;
    }
    memset(lg, 0, sizeof(*lg));
    if (!vci_ring_init(&lg->ring, storage, storage_cap)) {
        return false;
    }
    lg->storage = storage;
    lg->storage_cap = storage_cap;
    if (sinks != NULL) {
        lg->sinks = *sinks;
    }
    lg->sink_usb_enabled = true;
    lg->sink_uart_enabled = false;
    lg->sink_flash_enabled = true;
    return true;
}

void logger_set_sink_enabled(logger_t *lg, bool usb, bool uart, bool flash)
{
    if (lg == NULL) {
        return;
    }
    lg->sink_usb_enabled = usb;
    lg->sink_uart_enabled = uart;
    lg->sink_flash_enabled = flash;
}

bool logger_log(logger_t *lg, uint8_t type, uint8_t channel_id, uint8_t direction,
                uint8_t bus_flags, vci_time_us_t timestamp_us, const void *payload,
                uint16_t payload_len)
{
    if (lg == NULL) {
        return false;
    }
    if (payload_len > VCI_LOG_MAX_PAYLOAD) {
        payload_len = VCI_LOG_MAX_PAYLOAD; /* обрезаем, а не отбрасываем запись целиком */
    }

    uint8_t buf[LOG_RECORD_OVERHEAD + VCI_LOG_MAX_PAYLOAD];
    log_record_hdr_t hdr = {
        .type = type,
        .channel_id = channel_id,
        .direction = direction,
        .bus_flags = bus_flags,
        .seq = lg->next_seq,
        .timestamp_us = timestamp_us,
        .payload_len = payload_len,
    };
    const size_t len = log_record_encode(buf, sizeof(buf), &hdr, payload);
    if (len == 0u) {
        return false;
    }

    if (!vci_ring_write(&lg->ring, buf, (uint32_t)len)) {
        lg->records_dropped++;
        return false;
    }
    lg->next_seq++;
    lg->records_written++;
    return true;
}

bool logger_log_bus_frame(logger_t *lg, uint8_t channel_id, uint8_t direction,
                          uint8_t bus_flags, vci_time_us_t timestamp_us, const void *data,
                          uint16_t len)
{
    return logger_log(lg, (uint8_t)LOG_REC_BUS_FRAME, channel_id, direction, bus_flags,
                      timestamp_us, data, len);
}

bool logger_log_text(logger_t *lg, vci_time_us_t timestamp_us, const char *text)
{
    if (text == NULL) {
        return false;
    }
    size_t len = strlen(text);
    if (len > VCI_LOG_MAX_PAYLOAD) {
        len = VCI_LOG_MAX_PAYLOAD;
    }
    return logger_log(lg, (uint8_t)LOG_REC_TEXT, 0xFFu, 0u, 0u, timestamp_us, text,
                      (uint16_t)len);
}

bool logger_drain_one(logger_t *lg)
{
    if (lg == NULL || vci_ring_empty(&lg->ring)) {
        return false;
    }

    uint8_t hdr_buf[LOG_RECORD_HDR_LEN];
    if (vci_ring_peek(&lg->ring, hdr_buf, LOG_RECORD_HDR_LEN) < LOG_RECORD_HDR_LEN) {
        return false; /* не должно происходить: пишем только целые записи */
    }
    if (hdr_buf[0] != LOG_RECORD_MAGIC) {
        /* Повреждённое кольцо (не должно случаться в норме) — сбрасываем всё,
         * чтобы не застрять в бесконечном цикле. */
        lg->decode_errors++;
        vci_ring_reset(&lg->ring);
        return false;
    }
    const uint16_t payload_len = vci_rd_u16(&hdr_buf[16]);
    const uint32_t total = (uint32_t)LOG_RECORD_OVERHEAD + payload_len;

    uint8_t full[LOG_RECORD_OVERHEAD + VCI_LOG_MAX_PAYLOAD];
    if (payload_len > VCI_LOG_MAX_PAYLOAD || vci_ring_peek(&lg->ring, full, total) < total) {
        lg->decode_errors++;
        vci_ring_reset(&lg->ring);
        return false;
    }

    log_record_hdr_t hdr;
    const uint8_t *payload = NULL;
    if (log_record_decode(full, total, &hdr, &payload) == 0u) {
        lg->decode_errors++;
        vci_ring_skip(&lg->ring, total);
        return false;
    }

    if (lg->sink_usb_enabled && lg->sinks.usb_cdc_write != NULL) {
        lg->sinks.usb_cdc_write(lg->sinks.user, full, total);
    }
    if (lg->sink_uart_enabled && lg->sinks.uart_bridge_write != NULL) {
        lg->sinks.uart_bridge_write(lg->sinks.user, full, total);
    }
    if (lg->sink_flash_enabled && lg->sinks.flash_write != NULL) {
        lg->sinks.flash_write(lg->sinks.user, full, total);
    }

    vci_ring_skip(&lg->ring, total);
    lg->records_drained++;
    return true;
}

uint32_t logger_drain(logger_t *lg, uint32_t max_records)
{
    uint32_t n = 0u;
    while ((max_records == 0u || n < max_records) && logger_drain_one(lg)) {
        n++;
    }
    return n;
}

uint32_t logger_pending_bytes(const logger_t *lg)
{
    return (lg != NULL) ? vci_ring_used(&lg->ring) : 0u;
}
