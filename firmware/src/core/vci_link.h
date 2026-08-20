/*
 * vci_link.h — кодек транспортного протокола «VCI-Link v1».
 *
 * Формат кадра (все многобайтовые поля — little-endian):
 *
 *   0x55 0xAA | u8 flags | u16 seq | u8 msg_type | u16 payload_len |
 *   payload[payload_len] | u16 crc16_ccitt_false
 *
 * CRC считается по полям flags..payload включительно (то есть по всему
 * кадру за вычетом двух байт синхропоследовательности и самого CRC).
 *
 * Спецификация: docs/firmware/vci_link_v1.md — файл является контрактом
 * с Windows-стороной (J2534 DLL), менять формат в одностороннем порядке нельзя.
 */
#ifndef VCI_CORE_VCI_LINK_H
#define VCI_CORE_VCI_LINK_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VCI_LINK_SYNC0 0x55u
#define VCI_LINK_SYNC1 0xAAu

/* Размер заголовка (sync..payload_len) и хвоста (crc). */
#define VCI_LINK_HEADER_LEN 8u
#define VCI_LINK_TRAILER_LEN 2u
#define VCI_LINK_OVERHEAD (VCI_LINK_HEADER_LEN + VCI_LINK_TRAILER_LEN)
#define VCI_LINK_MAX_FRAME (VCI_LINK_OVERHEAD + VCI_LINK_MAX_PAYLOAD)

/* Биты поля flags. */
#define VCI_LINK_FLAG_RESPONSE 0x01u
#define VCI_LINK_FLAG_EVENT 0x02u
#define VCI_LINK_FLAG_MORE_FRAGMENTS 0x04u

/* Типы сообщений: запросы (0x01..0x13) и события (0xE0..0xE3). */
typedef enum {
    VCI_MSG_OPEN = 0x01,
    VCI_MSG_CLOSE = 0x02,
    VCI_MSG_CONNECT = 0x03,
    VCI_MSG_DISCONNECT = 0x04,
    VCI_MSG_READ_MSGS_CFG = 0x05,
    VCI_MSG_WRITE_MSGS = 0x06,
    VCI_MSG_START_PERIODIC = 0x07,
    VCI_MSG_STOP_PERIODIC = 0x08,
    VCI_MSG_START_FILTER = 0x09,
    VCI_MSG_STOP_FILTER = 0x0A,
    VCI_MSG_SET_PROG_VOLTAGE = 0x0B,
    VCI_MSG_READ_VERSION = 0x0C,
    VCI_MSG_IOCTL = 0x0D,
    VCI_MSG_GET_LAST_ERROR = 0x0E,
    VCI_MSG_TIME_SYNC = 0x0F,
    VCI_MSG_LOG_CONTROL = 0x10,
    VCI_MSG_ANALYZER_QUERY = 0x11,
    VCI_MSG_SELF_TEST = 0x12,
    VCI_MSG_ENTER_BOOTLOADER = 0x13,

    VCI_EVT_MSG_RX = 0xE0,
    VCI_EVT_LOG_RECORD = 0xE1,
    VCI_EVT_STATUS = 0xE2,
    VCI_EVT_ANALYZER_UPDATE = 0xE3,
} vci_msg_type_t;

/* Разобранный кадр. Указатель payload ссылается на буфер декодера и
 * действителен до следующего вызова vci_link_decoder_feed(). */
typedef struct {
    uint8_t flags;
    uint16_t seq;
    uint8_t msg_type;
    uint16_t payload_len;
    const uint8_t *payload;
} vci_link_frame_t;

static inline bool vci_link_is_response(const vci_link_frame_t *f)
{
    return (f->flags & VCI_LINK_FLAG_RESPONSE) != 0u;
}

static inline bool vci_link_is_event(const vci_link_frame_t *f)
{
    return (f->flags & VCI_LINK_FLAG_EVENT) != 0u;
}

/* ---------------------------------------------------------------------------
 * Кодирование
 * ------------------------------------------------------------------------ */

/* Собирает кадр в out (размер out_cap байт).
 * Возвращает полную длину кадра или 0 при нехватке места / слишком большом
 * payload. payload может быть NULL, если payload_len == 0. */
size_t vci_link_encode(uint8_t *out, size_t out_cap, uint8_t flags, uint16_t seq,
                       uint8_t msg_type, const void *payload, uint16_t payload_len);

/* ---------------------------------------------------------------------------
 * Декодирование (потоковый конечный автомат, устойчивый к мусору в канале)
 * ------------------------------------------------------------------------ */

typedef enum {
    VCI_DEC_SYNC0 = 0,
    VCI_DEC_SYNC1,
    VCI_DEC_FLAGS,
    VCI_DEC_SEQ0,
    VCI_DEC_SEQ1,
    VCI_DEC_TYPE,
    VCI_DEC_LEN0,
    VCI_DEC_LEN1,
    VCI_DEC_PAYLOAD,
    VCI_DEC_CRC0,
    VCI_DEC_CRC1,
} vci_decoder_state_t;

typedef struct {
    vci_decoder_state_t state;
    uint8_t flags;
    uint16_t seq;
    uint8_t msg_type;
    uint16_t payload_len;
    uint16_t payload_pos;
    uint16_t crc_calc;
    uint16_t crc_recv;
    uint8_t payload[VCI_LINK_MAX_PAYLOAD];

    /* Диагностика: доступна хосту через SELF_TEST/ANALYZER_QUERY. */
    uint32_t stat_frames_ok;
    uint32_t stat_crc_errors;
    uint32_t stat_len_errors;
    uint32_t stat_resyncs;
} vci_link_decoder_t;

void vci_link_decoder_init(vci_link_decoder_t *d);

/* Скармливает один байт. Возвращает true, когда кадр собран целиком;
 * в этом случае *out заполнен и действителен до следующего вызова. */
bool vci_link_decoder_feed(vci_link_decoder_t *d, uint8_t byte, vci_link_frame_t *out);

/* Скармливает блок. Для каждого собранного кадра вызывает cb.
 * Возвращает количество разобранных кадров. */
size_t vci_link_decoder_feed_buf(vci_link_decoder_t *d, const uint8_t *data, size_t len,
                                 void (*cb)(const vci_link_frame_t *, void *), void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* VCI_CORE_VCI_LINK_H */
