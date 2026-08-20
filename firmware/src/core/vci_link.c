#include "core/vci_link.h"

#include <string.h>

#include "core/crc16.h"

size_t vci_link_encode(uint8_t *out, size_t out_cap, uint8_t flags, uint16_t seq,
                       uint8_t msg_type, const void *payload, uint16_t payload_len)
{
    if (out == NULL) {
        return 0u;
    }
    if (payload_len > VCI_LINK_MAX_PAYLOAD) {
        return 0u;
    }
    if (payload_len != 0u && payload == NULL) {
        return 0u;
    }
    const size_t total = (size_t)VCI_LINK_OVERHEAD + payload_len;
    if (out_cap < total) {
        return 0u;
    }

    out[0] = VCI_LINK_SYNC0;
    out[1] = VCI_LINK_SYNC1;
    out[2] = flags;
    vci_wr_u16(&out[3], seq);
    out[5] = msg_type;
    vci_wr_u16(&out[6], payload_len);
    if (payload_len != 0u) {
        memcpy(&out[VCI_LINK_HEADER_LEN], payload, payload_len);
    }

    /* CRC по flags..payload включительно: 6 байт заголовка после sync + payload. */
    const uint16_t crc = crc16_ccitt_false(&out[2], (size_t)6u + payload_len);
    vci_wr_u16(&out[VCI_LINK_HEADER_LEN + payload_len], crc);
    return total;
}

void vci_link_decoder_init(vci_link_decoder_t *d)
{
    memset(d, 0, sizeof(*d));
    d->state = VCI_DEC_SYNC0;
}

/* Сброс автомата после ошибки; байт b пробуется как возможный новый SYNC0. */
static void decoder_resync(vci_link_decoder_t *d, uint8_t b)
{
    d->stat_resyncs++;
    d->state = (b == VCI_LINK_SYNC0) ? VCI_DEC_SYNC1 : VCI_DEC_SYNC0;
}

bool vci_link_decoder_feed(vci_link_decoder_t *d, uint8_t byte, vci_link_frame_t *out)
{
    switch (d->state) {
    case VCI_DEC_SYNC0:
        if (byte == VCI_LINK_SYNC0) {
            d->state = VCI_DEC_SYNC1;
        }
        break;

    case VCI_DEC_SYNC1:
        if (byte == VCI_LINK_SYNC1) {
            d->crc_calc = CRC16_CCITT_FALSE_INIT;
            d->state = VCI_DEC_FLAGS;
        } else if (byte == VCI_LINK_SYNC0) {
            /* 0x55 0x55 ... — остаёмся в ожидании 0xAA. */
        } else {
            d->state = VCI_DEC_SYNC0;
        }
        break;

    case VCI_DEC_FLAGS:
        d->flags = byte;
        d->crc_calc = crc16_ccitt_false_byte(d->crc_calc, byte);
        d->state = VCI_DEC_SEQ0;
        break;

    case VCI_DEC_SEQ0:
        d->seq = byte;
        d->crc_calc = crc16_ccitt_false_byte(d->crc_calc, byte);
        d->state = VCI_DEC_SEQ1;
        break;

    case VCI_DEC_SEQ1:
        d->seq |= (uint16_t)((uint16_t)byte << 8);
        d->crc_calc = crc16_ccitt_false_byte(d->crc_calc, byte);
        d->state = VCI_DEC_TYPE;
        break;

    case VCI_DEC_TYPE:
        d->msg_type = byte;
        d->crc_calc = crc16_ccitt_false_byte(d->crc_calc, byte);
        d->state = VCI_DEC_LEN0;
        break;

    case VCI_DEC_LEN0:
        d->payload_len = byte;
        d->crc_calc = crc16_ccitt_false_byte(d->crc_calc, byte);
        d->state = VCI_DEC_LEN1;
        break;

    case VCI_DEC_LEN1:
        d->payload_len |= (uint16_t)((uint16_t)byte << 8);
        d->crc_calc = crc16_ccitt_false_byte(d->crc_calc, byte);
        if (d->payload_len > VCI_LINK_MAX_PAYLOAD) {
            d->stat_len_errors++;
            decoder_resync(d, 0u);
            break;
        }
        d->payload_pos = 0u;
        d->state = (d->payload_len == 0u) ? VCI_DEC_CRC0 : VCI_DEC_PAYLOAD;
        break;

    case VCI_DEC_PAYLOAD:
        d->payload[d->payload_pos++] = byte;
        d->crc_calc = crc16_ccitt_false_byte(d->crc_calc, byte);
        if (d->payload_pos >= d->payload_len) {
            d->state = VCI_DEC_CRC0;
        }
        break;

    case VCI_DEC_CRC0:
        d->crc_recv = byte;
        d->state = VCI_DEC_CRC1;
        break;

    case VCI_DEC_CRC1:
        d->crc_recv |= (uint16_t)((uint16_t)byte << 8);
        d->state = VCI_DEC_SYNC0;
        if (d->crc_recv == d->crc_calc) {
            d->stat_frames_ok++;
            if (out != NULL) {
                out->flags = d->flags;
                out->seq = d->seq;
                out->msg_type = d->msg_type;
                out->payload_len = d->payload_len;
                out->payload = d->payload;
            }
            return true;
        }
        d->stat_crc_errors++;
        break;

    default:
        d->state = VCI_DEC_SYNC0;
        break;
    }
    return false;
}

size_t vci_link_decoder_feed_buf(vci_link_decoder_t *d, const uint8_t *data, size_t len,
                                 void (*cb)(const vci_link_frame_t *, void *), void *ctx)
{
    size_t n = 0u;
    vci_link_frame_t frame;
    for (size_t i = 0; i < len; ++i) {
        if (vci_link_decoder_feed(d, data[i], &frame)) {
            n++;
            if (cb != NULL) {
                cb(&frame, ctx);
            }
        }
    }
    return n;
}
