#include "proto/channel.h"

#include <string.h>

#include "proto/iso9141.h"
#include "proto/iso14230.h"

#if defined(__arm__) || defined(__thumb__)
#include "bsp/bsp_can.h"
#endif

void vci_channel_init(vci_channel_t *ch, uint32_t channel_id)
{
    if (ch == NULL) {
        return;
    }
    memset(ch, 0, sizeof(*ch));
    ch->channel_id = channel_id;
    ch->used = true;
    vci_filter_set_init(&ch->filters);
    periodic_queue_init(&ch->periodic);
    kline_timing_defaults_iso9141(&ch->kline_timing);
    ch->hw_can = 0u;
}

static j2534_status_t setup_can_stack(vci_channel_t *ch, uint32_t baud, bool loopback)
{
#if defined(__arm__) || defined(__thumb__)
    const can_raw_ops_t *ops = bsp_can_get_ops((bsp_can_id_t)ch->hw_can);
    can_raw_init(&ch->can, ops);
    const j2534_status_t st = can_raw_configure(&ch->can, baud, loopback);
    if (st != J2534_STATUS_NOERROR) {
        return st;
    }
#else
    (void)loopback;
#endif

    isotp_cfg_t icfg;
    isotp_cfg_defaults(&icfg);
    icfg.tx_id = 0x7E0u;
    icfg.rx_id = 0x7E8u;
    icfg.extended_can_id = (ch->connect_flags & J2534_CONNECT_CAN_29BIT_ID) != 0u;
    icfg.padding = true;
    isotp_ops_t iops = {0};
    isotp_init(&ch->isotp, &icfg, &iops);

    ch->connected = true;
    (void)baud;
    return J2534_STATUS_NOERROR;
}

static j2534_status_t setup_kline_stack(vci_channel_t *ch, kline_variant_t variant, uint32_t baud,
                                       uint32_t flags)
{
    kline_cfg_t cfg;
    if (variant == KLINE_VARIANT_ISO14230) {
        kline_cfg_defaults(&cfg, KLINE_VARIANT_ISO14230);
    } else {
        iso9141_cfg_defaults(&cfg);
    }
    cfg.baud = baud != 0u ? baud : 10400u;
    cfg.no_checksum = (flags & J2534_CONNECT_ISO9141_NO_CHECKSUM) != 0u;
    cfg.k_line_only = (flags & J2534_CONNECT_ISO9141_K_LINE_ONLY) != 0u;

    kline_io_t io = {0};
    kline_ops_t ops = {0};
    kline_init(&ch->kline, &cfg, &io, &ops);
    ch->connected = true;
    return J2534_STATUS_NOERROR;
}

j2534_status_t vci_channel_connect(vci_channel_t *ch, uint32_t protocol_id, uint32_t flags,
                                   uint32_t baudrate)
{
    if (ch == NULL || !ch->used) {
        return J2534_ERR_INVALID_CHANNEL_ID;
    }
    if (ch->connected) {
        return J2534_ERR_CHANNEL_IN_USE;
    }

    ch->protocol_id = protocol_id;
    ch->connect_flags = flags;
    ch->baudrate = baudrate;

    switch (protocol_id) {
    case J2534_PROTO_CAN:
        return setup_can_stack(ch, baudrate != 0u ? baudrate : 500000u,
                               (flags & J2534_CONNECT_CAN_ID_BOTH) != 0u);
    case J2534_PROTO_ISO15765:
        return setup_can_stack(ch, baudrate != 0u ? baudrate : 500000u, false);
    case J2534_PROTO_ISO9141:
        return setup_kline_stack(ch, KLINE_VARIANT_ISO9141, baudrate, flags);
    case J2534_PROTO_ISO14230:
        return setup_kline_stack(ch, KLINE_VARIANT_ISO14230, baudrate, flags);
    case J2534_PROTO_J1850VPW:
    case J2534_PROTO_J1850PWM:
        /* TODO(hardware-validation): инициализация J1850 через TIM4/bsp_timer. */
        return J2534_ERR_NOT_SUPPORTED;
    default:
        return J2534_ERR_INVALID_PROTOCOL_ID;
    }
}

void vci_channel_disconnect(vci_channel_t *ch)
{
    if (ch == NULL) {
        return;
    }
    ch->connected = false;
    ch->rx_head = 0u;
    ch->rx_tail = 0u;
    vci_filter_clear(&ch->filters);
    periodic_clear(&ch->periodic);
    isotp_reset(&ch->isotp);
}

vci_channel_t *vci_channel_find(vci_channel_t *channels, uint32_t count, uint32_t channel_id)
{
    for (uint32_t i = 0; i < count; ++i) {
        if (channels[i].used && channels[i].channel_id == channel_id) {
            return &channels[i];
        }
    }
    return NULL;
}

bool vci_channel_rx_push(vci_channel_t *ch, const vci_msg_small_t *msg)
{
    if (ch == NULL || msg == NULL) {
        return false;
    }
    const uint32_t next = (ch->rx_head + 1u) % VCI_CHANNEL_RX_DEPTH;
    if (next == ch->rx_tail) {
        ch->rx_dropped++;
        return false;
    }
    ch->rx_queue[ch->rx_head] = *msg;
    if (msg->data_size > VCI_CHANNEL_RX_DATA_MAX) {
        ch->rx_queue[ch->rx_head].data_size = VCI_CHANNEL_RX_DATA_MAX;
    }
    ch->rx_head = next;
    return true;
}

bool vci_channel_rx_pop(vci_channel_t *ch, vci_msg_small_t *out)
{
    if (ch == NULL || out == NULL || ch->rx_head == ch->rx_tail) {
        return false;
    }
    *out = ch->rx_queue[ch->rx_tail];
    ch->rx_tail = (ch->rx_tail + 1u) % VCI_CHANNEL_RX_DEPTH;
    return true;
}

uint32_t vci_channel_rx_depth(const vci_channel_t *ch)
{
    if (ch == NULL) {
        return 0u;
    }
    return (ch->rx_head + VCI_CHANNEL_RX_DEPTH - ch->rx_tail) % VCI_CHANNEL_RX_DEPTH;
}
