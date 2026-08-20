#include "tasks/task_protocol.h"

#include <string.h>

#include "core/passthru_msg.h"
#include "tasks/app.h"
#include "tasks/task_logger.h"

static void queue_tx(vci_app_t *app, const vci_link_msg_t *msg)
{
    (void)os_queue_put(app->q_proto_to_usb, msg, OS_WAIT_FOREVER);
}

static void send_response(vci_app_t *app, uint8_t msg_type, uint16_t seq, j2534_status_t status,
                          const uint8_t *body, uint16_t body_len)
{
    uint8_t payload[VCI_LINK_MAX_PAYLOAD];
    vci_wr_u32(payload, (uint32_t)status);
    if (body_len != 0u && body != NULL) {
        if ((uint32_t)body_len + 4u > VCI_LINK_MAX_PAYLOAD) {
            body_len = (uint16_t)(VCI_LINK_MAX_PAYLOAD - 4u);
        }
        memcpy(payload + 4u, body, body_len);
    }
    vci_link_msg_t msg = {
        .flags = VCI_LINK_FLAG_RESPONSE,
        .seq = seq,
        .msg_type = msg_type,
        .payload_len = (uint16_t)(4u + body_len),
    };
    memcpy(msg.payload, payload, msg.payload_len);
    queue_tx(app, &msg);
}

static void send_event_msg_rx(vci_app_t *app, uint32_t channel_id, const vci_msg_small_t *sm)
{
    uint8_t body[VCI_LINK_MAX_PAYLOAD];
    vci_wr_u32(body, channel_id);
    vci_passthru_msg_t pm = {
        .protocol_id = sm->protocol_id,
        .rx_status = sm->rx_status,
        .tx_flags = sm->tx_flags,
        .timestamp_us = sm->timestamp_us,
        .data_size = sm->data_size,
        .extra_data_index = 0u,
        .data = sm->data,
    };
    const size_t wlen = vci_passthru_msg_encode(body + 4u, sizeof(body) - 4u, &pm);
    if (wlen == 0u) {
        return;
    }
    vci_link_msg_t msg = {
        .flags = VCI_LINK_FLAG_EVENT,
        .seq = app->event_seq++,
        .msg_type = (uint8_t)VCI_EVT_MSG_RX,
        .payload_len = (uint16_t)(4u + wlen),
    };
    memcpy(msg.payload, body, msg.payload_len);
    queue_tx(app, &msg);
}

static bool read_u32(const uint8_t *p, uint16_t len, uint32_t *off, uint32_t *out)
{
    if (*off + 4u > len) {
        return false;
    }
    *out = vci_rd_u32(p + *off);
    *off += 4u;
    return true;
}

static bool read_str(const uint8_t *p, uint16_t len, uint32_t *off, char *out, size_t out_cap)
{
    if (*off + 2u > len) {
        return false;
    }
    const uint16_t slen = vci_rd_u16(p + *off);
    *off += 2u;
    if (*off + slen > len) {
        return false;
    }
    size_t n = slen;
    if (n >= out_cap) {
        n = out_cap - 1u;
    }
    memcpy(out, p + *off, n);
    out[n] = '\0';
    *off += slen;
    return true;
}

static void handle_open(vci_app_t *app, const vci_link_msg_t *req)
{
    uint32_t off = 0u;
    char name[64];
    if (!read_str(req->payload, req->payload_len, &off, name, sizeof(name))) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_MSG, NULL, 0u);
        return;
    }
    (void)name;
    app->device_open = true;
    app->device_id = 1u;
    app->event_seq = 0u;

    uint8_t body[128];
    vci_wr_u32(body, app->device_id);
    const char *ver = VCI_FIRMWARE_VERSION;
    const uint16_t vlen = (uint16_t)strlen(ver);
    vci_wr_u16(body + 4u, vlen);
    memcpy(body + 6u, ver, vlen);
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, body,
                  (uint16_t)(6u + vlen));
}

static void handle_close(vci_app_t *app, const vci_link_msg_t *req)
{
    uint32_t off = 0u;
    uint32_t dev_id = 0u;
    if (!read_u32(req->payload, req->payload_len, &off, &dev_id)) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_MSG, NULL, 0u);
        return;
    }
    if (dev_id != app->device_id) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_DEVICE_ID, NULL, 0u);
        return;
    }
    app->device_open = false;
    for (uint32_t i = 0; i < VCI_MAX_CHANNELS; ++i) {
        vci_channel_disconnect(&app->channels[i]);
    }
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, NULL, 0u);
}

static void handle_connect(vci_app_t *app, const vci_link_msg_t *req)
{
    uint32_t off = 0u;
    uint32_t dev_id, proto, flags, baud;
    if (!read_u32(req->payload, req->payload_len, &off, &dev_id) ||
        !read_u32(req->payload, req->payload_len, &off, &proto) ||
        !read_u32(req->payload, req->payload_len, &off, &flags) ||
        !read_u32(req->payload, req->payload_len, &off, &baud)) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_MSG, NULL, 0u);
        return;
    }
    if (!app->device_open || dev_id != app->device_id) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_DEVICE_NOT_CONNECTED, NULL, 0u);
        return;
    }

    for (uint32_t i = 0; i < VCI_MAX_CHANNELS; ++i) {
        vci_channel_t *ch = &app->channels[i];
        if (ch->connected) {
            continue;
        }
        const j2534_status_t st = vci_channel_connect(ch, proto, flags, baud);
        if (st == J2534_STATUS_NOERROR) {
            ch->connected = true;
            uint8_t body[8];
            vci_wr_u32(body, ch->channel_id);
            send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, body, 4u);
            return;
        }
        if (st != J2534_ERR_CHANNEL_IN_USE) {
            send_response(app, req->msg_type, req->seq, st, NULL, 0u);
            return;
        }
    }
    send_response(app, req->msg_type, req->seq, J2534_ERR_EXCEEDED_LIMIT, NULL, 0u);
}

static void handle_read_version(vci_app_t *app, const vci_link_msg_t *req)
{
    const char *ver = VCI_FIRMWARE_VERSION;
    const uint16_t vlen = (uint16_t)strlen(ver);
    uint8_t body[64];
    vci_wr_u16(body, vlen);
    memcpy(body + 2u, ver, vlen);
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, body, (uint16_t)(2u + vlen));
    (void)app;
}

static void handle_time_sync(vci_app_t *app, const vci_link_msg_t *req)
{
    if (req->payload_len < 8u) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_MSG, NULL, 0u);
        return;
    }
    const vci_time_us_t rx_us = os_time_us();
    uint8_t body[16];
    vci_wr_u64(body, rx_us);
    vci_wr_u64(body + 8u, os_time_us());
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, body, 16u);
    (void)req;
}

static void handle_self_test(vci_app_t *app, const vci_link_msg_t *req)
{
    uint8_t body[32];
    vci_wr_u32(body, (uint32_t)(os_time_us() / 1000u));
    vci_wr_u32(body + 4u, 0u); /* free_ram — TODO(hardware-validation) */
    vci_wr_u32(body + 8u, app->usb_decoder.stat_frames_ok);
    vci_wr_u32(body + 12u, app->usb_decoder.stat_crc_errors);
    vci_wr_u32(body + 16u, app->usb_decoder.stat_len_errors);
    vci_wr_u32(body + 20u, app->usb_decoder.stat_resyncs);
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, body, 24u);
}

static void handle_log_control(vci_app_t *app, const vci_link_msg_t *req)
{
    if (req->payload_len < 5u) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_MSG, NULL, 0u);
        return;
    }
    app->log_usb_sink = req->payload[0] != 0u;
    logger_set_sink_enabled(&app->logger, app->log_usb_sink, false, true);
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, NULL, 0u);
}

static void handle_analyzer_query(vci_app_t *app, const vci_link_msg_t *req)
{
    uint32_t off = 0u;
    uint32_t channel_id = 0u;
    if (!read_u32(req->payload, req->payload_len, &off, &channel_id)) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_MSG, NULL, 0u);
        return;
    }
    if (channel_id == 0u || channel_id > VCI_MAX_CHANNELS) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_CHANNEL_ID, NULL, 0u);
        return;
    }

    uint8_t tlv[512];
    const size_t tlv_len =
        analyzer_serialize(&app->analyzer[channel_id - 1u], (uint8_t)channel_id, tlv, sizeof(tlv));
    if (tlv_len == 0u) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_FAILED, NULL, 0u);
        return;
    }
    uint8_t body[520];
    vci_wr_u32(body, (uint32_t)tlv_len);
    memcpy(body + 4u, tlv, tlv_len);
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, body, (uint16_t)(4u + tlv_len));
}

static void handle_read_msgs_cfg(vci_app_t *app, const vci_link_msg_t *req)
{
    uint32_t off = 0u;
    uint32_t channel_id = 0u;
    uint32_t max_flush = 0u;
    if (!read_u32(req->payload, req->payload_len, &off, &channel_id) ||
        !read_u32(req->payload, req->payload_len, &off, &max_flush)) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_MSG, NULL, 0u);
        return;
    }
    vci_channel_t *ch = vci_channel_find(app->channels, VCI_MAX_CHANNELS, channel_id);
    if (ch == NULL || !ch->connected) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_INVALID_CHANNEL_ID, NULL, 0u);
        return;
    }

    vci_msg_small_t sm;
    uint32_t flushed = 0u;
    while (flushed < max_flush && vci_channel_rx_pop(ch, &sm)) {
        send_event_msg_rx(app, channel_id, &sm);
        flushed++;
    }

    uint8_t body[12];
    vci_wr_u32(body, vci_channel_rx_depth(ch));
    vci_wr_u32(body + 4u, ch->rx_dropped);
    send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, body, 8u);
}

static void dispatch(vci_app_t *app, const vci_link_msg_t *req)
{
    if ((req->flags & VCI_LINK_FLAG_RESPONSE) != 0u || (req->flags & VCI_LINK_FLAG_EVENT) != 0u) {
        return;
    }
    if (!app->device_open && req->msg_type != VCI_MSG_OPEN) {
        send_response(app, req->msg_type, req->seq, J2534_ERR_DEVICE_NOT_CONNECTED, NULL, 0u);
        return;
    }

    switch ((vci_msg_type_t)req->msg_type) {
    case VCI_MSG_OPEN:
        handle_open(app, req);
        break;
    case VCI_MSG_CLOSE:
        handle_close(app, req);
        break;
    case VCI_MSG_CONNECT:
        handle_connect(app, req);
        break;
    case VCI_MSG_DISCONNECT:
        /* TODO(hardware-validation): полное отключение стека шины */
        send_response(app, req->msg_type, req->seq, J2534_STATUS_NOERROR, NULL, 0u);
        break;
    case VCI_MSG_READ_MSGS_CFG:
        handle_read_msgs_cfg(app, req);
        break;
    case VCI_MSG_READ_VERSION:
        handle_read_version(app, req);
        break;
    case VCI_MSG_TIME_SYNC:
        handle_time_sync(app, req);
        break;
    case VCI_MSG_SELF_TEST:
        handle_self_test(app, req);
        break;
    case VCI_MSG_LOG_CONTROL:
        handle_log_control(app, req);
        break;
    case VCI_MSG_ANALYZER_QUERY:
        handle_analyzer_query(app, req);
        break;
    case VCI_MSG_WRITE_MSGS:
    case VCI_MSG_START_PERIODIC:
    case VCI_MSG_STOP_PERIODIC:
    case VCI_MSG_START_FILTER:
    case VCI_MSG_STOP_FILTER:
    case VCI_MSG_IOCTL:
        /* TODO(hardware-validation): полная реализация протокольного насоса */
        send_response(app, req->msg_type, req->seq, J2534_ERR_NOT_SUPPORTED, NULL, 0u);
        break;
    default:
        send_response(app, req->msg_type, req->seq, J2534_ERR_NOT_SUPPORTED, NULL, 0u);
        break;
    }
}

void task_protocol_run(void *arg)
{
    vci_app_t *app = (vci_app_t *)arg;
    vci_link_msg_t req;

    for (;;) {
        watchdog_heartbeat(&app->watchdog, app->wd_protocol, os_time_us());

        if (os_queue_get(app->q_usb_to_proto, &req, 10u) == OS_OK) {
            dispatch(app, &req);
        }

        /* TODO(hardware-validation): can_raw_poll / isotp_poll / kline_poll по каналам */
        os_task_yield();
    }
}
