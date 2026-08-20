/*
 * passthru_msg.h — представление PASSTHRU_MSG внутри прошивки и его
 * сериализация в формат VCI-Link v1.
 *
 * Формат на проводе (little-endian, 24 байта заголовка + данные):
 *   u32 protocol_id
 *   u32 rx_status
 *   u32 tx_flags
 *   u32 timestamp_us
 *   u32 data_size
 *   u32 extra_data_index
 *   u8  data[data_size]
 *
 * timestamp_us — младшие 32 бита микросекундных часов устройства (как в
 * J2534). Полное 64-битное значение доступно через TIME_SYNC и в журнале.
 */
#ifndef VCI_CORE_PASSTHRU_MSG_H
#define VCI_CORE_PASSTHRU_MSG_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VCI_PASSTHRU_MSG_HDR_LEN 24u

/* Внутреннее сообщение. data_size ограничен VCI_MSG_MAX_DATA; для экономии
 * ОЗУ очереди каналов используют vci_msg_small_t (см. proto/channel.h). */
typedef struct {
    uint32_t protocol_id;
    uint32_t rx_status;
    uint32_t tx_flags;
    uint32_t timestamp_us;
    uint32_t data_size;
    uint32_t extra_data_index;
    const uint8_t *data;
} vci_passthru_msg_t;

/* Сколько байт займёт сериализованное сообщение. */
static inline size_t vci_passthru_msg_wire_len(uint32_t data_size)
{
    return (size_t)VCI_PASSTHRU_MSG_HDR_LEN + data_size;
}

/* Сериализует сообщение в out. Возвращает число записанных байт или 0. */
size_t vci_passthru_msg_encode(uint8_t *out, size_t out_cap, const vci_passthru_msg_t *msg);

/* Разбирает сообщение из буфера in. msg->data будет указывать внутрь in.
 * Возвращает число потреблённых байт или 0 при ошибке. */
size_t vci_passthru_msg_decode(const uint8_t *in, size_t in_len, vci_passthru_msg_t *msg);

#ifdef __cplusplus
}
#endif

#endif /* VCI_CORE_PASSTHRU_MSG_H */
