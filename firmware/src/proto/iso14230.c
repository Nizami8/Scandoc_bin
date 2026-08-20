#include "proto/iso14230.h"

#include <string.h>

void iso14230_cfg_defaults(kline_cfg_t *cfg)
{
    kline_cfg_defaults(cfg, KLINE_VARIANT_ISO14230);
}

uint32_t iso14230_build(uint8_t *out, uint32_t out_cap, uint8_t target, uint8_t source,
                        bool has_addresses, bool functional, const uint8_t *data,
                        uint32_t data_len)
{
    if (out == NULL || data == NULL || data_len == 0u) {
        return 0u;
    }

    const bool need_len_byte = (data_len > 0x3Fu);
    const uint32_t total = 1u + (has_addresses ? 2u : 0u) + (need_len_byte ? 1u : 0u) + data_len;
    if (total > out_cap) {
        return 0u;
    }

    uint8_t fmt;
    if (!has_addresses) {
        fmt = ISO14230_FMT_NO_ADDRESS;
    } else {
        fmt = functional ? ISO14230_FMT_FUNCTIONAL : ISO14230_FMT_PHYSICAL;
    }
    if (!need_len_byte) {
        fmt |= (uint8_t)(data_len & 0x3Fu);
    }

    uint32_t k = 0u;
    out[k++] = fmt;
    if (has_addresses) {
        out[k++] = target;
        out[k++] = source;
    }
    if (need_len_byte) {
        if (data_len > 255u) {
            return 0u;
        }
        out[k++] = (uint8_t)data_len;
    }
    memcpy(&out[k], data, data_len);
    return k + data_len;
}

bool iso14230_parse(const uint8_t *msg, uint32_t len, iso14230_header_t *out)
{
    if (msg == NULL || out == NULL || len < 1u) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->fmt = msg[0];
    const uint8_t a1a0 = (uint8_t)(msg[0] & 0xC0u);
    out->has_addresses = (a1a0 == ISO14230_FMT_PHYSICAL) || (a1a0 == ISO14230_FMT_FUNCTIONAL);

    uint32_t k = 1u;
    if (out->has_addresses) {
        if (len < 3u) {
            return false;
        }
        out->target = msg[1];
        out->source = msg[2];
        k = 3u;
    }

    uint32_t data_len = (uint32_t)(msg[0] & 0x3Fu);
    if (data_len == 0u) {
        if (len < k + 1u) {
            return false;
        }
        data_len = msg[k];
        k += 1u;
    }

    out->data_offset = k;
    out->data_len = data_len;
    out->total_len = k + data_len + 1u;
    return true;
}

bool iso14230_is_response_pending(const uint8_t *msg, uint32_t len)
{
    iso14230_header_t h;
    if (!iso14230_parse(msg, len, &h)) {
        return false;
    }
    if (h.data_len < 3u || len < h.data_offset + 3u) {
        return false;
    }
    return msg[h.data_offset] == ISO14230_NEGATIVE_RESPONSE &&
           msg[h.data_offset + 2u] == ISO14230_NRC_RESPONSE_PENDING;
}

j2534_status_t iso14230_fast_init(kline_ctx_t *ctx, uint8_t target, uint8_t source,
                                  bool functional, vci_time_us_t now_us)
{
    uint8_t msg[8];
    const uint8_t payload = ISO14230_SID_START_COMM;
    const uint32_t len =
        iso14230_build(msg, sizeof(msg), target, source, true, functional, &payload, 1u);
    if (len == 0u) {
        return J2534_ERR_FAILED;
    }
    return kline_start_fast_init(ctx, msg, len, now_us);
}

j2534_status_t iso14230_five_baud_init(kline_ctx_t *ctx, uint8_t addr, vci_time_us_t now_us)
{
    return kline_start_five_baud_init(ctx, addr, now_us);
}
