/*
 * channel.h — логический канал J2534 и очередь входящих сообщений.
 *
 * Историческое имя из ТЗ; один канал соответствует одному PassThruConnect.
 */
#ifndef VCI_PROTO_CHANNEL_H
#define VCI_PROTO_CHANNEL_H

#include "core/j2534_defs.h"
#include "core/vci_types.h"
#include "proto/can_raw.h"
#include "proto/filters.h"
#include "proto/isotp.h"
#include "proto/kline.h"
#include "proto/kline_timing.h"
#include "proto/periodic.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VCI_CHANNEL_RX_DEPTH
#define VCI_CHANNEL_RX_DEPTH 16u
#endif

#ifndef VCI_CHANNEL_RX_DATA_MAX
#define VCI_CHANNEL_RX_DATA_MAX 256u
#endif

/* Компактное сообщение для кольцевой очереди канала (EVT_MSG_RX / READ_MSGS). */
typedef struct {
    uint32_t protocol_id;
    uint32_t rx_status;
    uint32_t tx_flags;
    uint32_t timestamp_us;
    uint32_t data_size;
    uint8_t data[VCI_CHANNEL_RX_DATA_MAX];
} vci_msg_small_t;

typedef struct {
    bool used;
    bool connected;
    uint32_t channel_id;
    uint32_t protocol_id;
    uint32_t connect_flags;
    uint32_t baudrate;

    vci_filter_set_t filters;
    periodic_queue_t periodic;

    vci_msg_small_t rx_queue[VCI_CHANNEL_RX_DEPTH];
    uint32_t rx_head;
    uint32_t rx_tail;
    uint32_t rx_dropped;

    can_raw_ctx_t can;
    isotp_ctx_t isotp;
    kline_ctx_t kline;
    kline_timing_t kline_timing;

    uint8_t hw_can; /* 0=CAN1, 1=CAN2 (см. bsp_can_id_t) */
} vci_channel_t;

void vci_channel_init(vci_channel_t *ch, uint32_t channel_id);

j2534_status_t vci_channel_connect(vci_channel_t *ch, uint32_t protocol_id, uint32_t flags,
                                   uint32_t baudrate);

void vci_channel_disconnect(vci_channel_t *ch);

vci_channel_t *vci_channel_find(vci_channel_t *channels, uint32_t count, uint32_t channel_id);

/* Кладёт сообщение в очередь канала. Возвращает false при переполнении. */
bool vci_channel_rx_push(vci_channel_t *ch, const vci_msg_small_t *msg);

bool vci_channel_rx_pop(vci_channel_t *ch, vci_msg_small_t *out);

uint32_t vci_channel_rx_depth(const vci_channel_t *ch);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_CHANNEL_H */
