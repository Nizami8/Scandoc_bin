/*
 * vci_link.h -- кодек кадров протокола "VCI-Link v1".
 *
 * Кадр:
 *   0x55 0xAA | u8 flags | u16 seq (LE) | u8 msg_type | u16 payload_len (LE)
 *   | payload[payload_len] | u16 crc16_ccitt_false (LE)
 *
 * CRC считается по байтам flags..payload включительно (т.е. без
 * стартовых 0x55 0xAA и без самого CRC).
 *
 * Полное описание -- docs/protocol/vci_link_v1.md.
 */
#ifndef VCI_LINK_H
#define VCI_LINK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VCI_SYNC0                 0x55u
#define VCI_SYNC1                 0xAAu
#define VCI_FRAME_HEADER_SIZE     8u    /* sync(2)+flags(1)+seq(2)+type(1)+len(2) */
#define VCI_FRAME_CRC_SIZE        2u
#define VCI_FRAME_OVERHEAD        (VCI_FRAME_HEADER_SIZE + VCI_FRAME_CRC_SIZE)
#define VCI_MAX_PAYLOAD           4096u
#define VCI_MAX_FRAME             (VCI_MAX_PAYLOAD + VCI_FRAME_OVERHEAD)

/* flags */
#define VCI_FLAG_IS_RESPONSE      0x01u
#define VCI_FLAG_IS_EVENT         0x02u
#define VCI_FLAG_MORE_FRAGMENTS   0x04u

/* msg_type: запросы */
#define VCI_MSG_OPEN              0x01u
#define VCI_MSG_CLOSE             0x02u
#define VCI_MSG_CONNECT           0x03u
#define VCI_MSG_DISCONNECT        0x04u
#define VCI_MSG_READ_MSGS_CFG     0x05u
#define VCI_MSG_WRITE_MSGS        0x06u
#define VCI_MSG_START_PERIODIC    0x07u
#define VCI_MSG_STOP_PERIODIC     0x08u
#define VCI_MSG_START_FILTER      0x09u
#define VCI_MSG_STOP_FILTER       0x0Au
#define VCI_MSG_SET_PROG_VOLTAGE  0x0Bu
#define VCI_MSG_READ_VERSION      0x0Cu
#define VCI_MSG_IOCTL             0x0Du
#define VCI_MSG_GET_LAST_ERROR    0x0Eu
#define VCI_MSG_TIME_SYNC         0x0Fu
#define VCI_MSG_LOG_CONTROL       0x10u
#define VCI_MSG_ANALYZER_QUERY    0x11u
#define VCI_MSG_SELF_TEST         0x12u
#define VCI_MSG_ENTER_BOOTLOADER  0x13u

/* msg_type: события (flags.is_event) */
#define VCI_EVT_MSG_RX            0xE0u
#define VCI_EVT_LOG_RECORD        0xE1u
#define VCI_EVT_STATUS            0xE2u
#define VCI_EVT_ANALYZER_UPDATE   0xE3u

/* "магия" для ENTER_BOOTLOADER, защита от случайного вызова */
#define VCI_BOOTLOADER_MAGIC      0xB00710ADu

/* Размер заголовка сериализованного сообщения (6 x u32). */
#define VCI_MSG_HDR_SIZE          24u

/* ------------------------------------------------------------------ */
/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, без реверсов, xorout 0 */
/* ------------------------------------------------------------------ */
uint16_t vci_crc16_ccitt_false(const uint8_t *data, size_t len);
uint16_t vci_crc16_update(uint16_t crc, const uint8_t *data, size_t len);

/* ------------------------------------------------------------------ */
/* Little-endian помощники                                             */
/* ------------------------------------------------------------------ */
void     vci_put_u8 (uint8_t *p, uint8_t v);
void     vci_put_u16(uint8_t *p, uint16_t v);
void     vci_put_u32(uint8_t *p, uint32_t v);
void     vci_put_u64(uint8_t *p, uint64_t v);
uint8_t  vci_get_u8 (const uint8_t *p);
uint16_t vci_get_u16(const uint8_t *p);
uint32_t vci_get_u32(const uint8_t *p);
uint64_t vci_get_u64(const uint8_t *p);

/* ------------------------------------------------------------------ */
/* Сборка кадра                                                        */
/* ------------------------------------------------------------------ */
/* Пишет полный кадр в out (нужно >= payload_len + VCI_FRAME_OVERHEAD).
 * Возвращает длину кадра или 0 при ошибке. */
size_t vci_frame_build(uint8_t *out, size_t out_size,
                       uint8_t flags, uint16_t seq, uint8_t msg_type,
                       const uint8_t *payload, size_t payload_len);

/* ------------------------------------------------------------------ */
/* Инкрементальный разбор потока                                       */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t  flags;
    uint16_t seq;
    uint8_t  msg_type;
    uint16_t payload_len;
    const uint8_t *payload;   /* указывает внутрь буфера парсера */
} vci_frame;

typedef enum {
    VCI_PARSE_NEED_MORE = 0,  /* данных недостаточно                     */
    VCI_PARSE_FRAME     = 1,  /* кадр готов в out_frame                   */
    VCI_PARSE_BAD_CRC   = 2,  /* CRC не сошёлся, кадр отброшен            */
    VCI_PARSE_BAD_LEN   = 3   /* payload_len > VCI_MAX_PAYLOAD, отброшено */
} vci_parse_result;

typedef struct {
    uint8_t buf[VCI_MAX_FRAME * 2];
    size_t  len;
    /* Полезная нагрузка последнего разобранного кадра копируется сюда,
     * чтобы указатель оставался валидным после сдвига потокового буфера. */
    uint8_t payload[VCI_MAX_PAYLOAD];
    /* Диагностика */
    uint32_t stat_frames;
    uint32_t stat_crc_errors;
    uint32_t stat_resync_bytes;
} vci_parser;

void vci_parser_init(vci_parser *p);

/* Дописывает данные в парсер. Возвращает 0 при успехе, -1 если буфер
 * переполнен (в этом случае буфер сбрасывается: поток рассинхронизован). */
int vci_parser_push(vci_parser *p, const uint8_t *data, size_t len);

/* Пытается извлечь очередной кадр. Вызывать в цикле, пока результат
 * != VCI_PARSE_NEED_MORE. Указатель out_frame->payload действителен
 * до следующего вызова push/next. */
vci_parse_result vci_parser_next(vci_parser *p, vci_frame *out_frame);

/* ------------------------------------------------------------------ */
/* Сериализация сообщения шины                                         */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t protocol_id;
    uint32_t rx_status;
    uint32_t tx_flags;
    uint32_t timestamp_us;
    uint32_t data_size;
    uint32_t extra_data_index;
    const uint8_t *data;   /* data_size байт */
} vci_wire_msg;

/* Пишет сериализованное сообщение. Возвращает число записанных байт
 * или 0 при недостатке места. */
size_t vci_msg_serialize(uint8_t *out, size_t out_size, const vci_wire_msg *m);

/* Читает сериализованное сообщение из in. Возвращает число прочитанных
 * байт или 0 при ошибке. out->data указывает внутрь in. */
size_t vci_msg_parse(const uint8_t *in, size_t in_size, vci_wire_msg *out);

/* ------------------------------------------------------------------ */
/* Помощник для последовательной записи payload                         */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t *buf;
    size_t   size;
    size_t   pos;
    int      overflow;
} vci_writer;

void vci_writer_init(vci_writer *w, uint8_t *buf, size_t size);
void vci_writer_u8 (vci_writer *w, uint8_t v);
void vci_writer_u16(vci_writer *w, uint16_t v);
void vci_writer_u32(vci_writer *w, uint32_t v);
void vci_writer_u64(vci_writer *w, uint64_t v);
void vci_writer_bytes(vci_writer *w, const void *data, size_t len);
/* Строка как u16 len + байты (без завершающего нуля). */
void vci_writer_str(vci_writer *w, const char *s);

typedef struct {
    const uint8_t *buf;
    size_t         size;
    size_t         pos;
    int            underflow;
} vci_reader;

void     vci_reader_init(vci_reader *r, const uint8_t *buf, size_t size);
uint8_t  vci_reader_u8 (vci_reader *r);
uint16_t vci_reader_u16(vci_reader *r);
uint32_t vci_reader_u32(vci_reader *r);
uint64_t vci_reader_u64(vci_reader *r);
/* Возвращает указатель внутрь буфера и продвигает позицию. */
const uint8_t *vci_reader_bytes(vci_reader *r, size_t len);
size_t   vci_reader_remaining(const vci_reader *r);

#ifdef __cplusplus
}
#endif

#endif /* VCI_LINK_H */
