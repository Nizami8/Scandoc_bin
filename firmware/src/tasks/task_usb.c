#include "tasks/task_usb.h"

#include <string.h>

#include "bsp/bsp_usb.h"
#include "tasks/app.h"

static void usb_send_frame(vci_app_t *app, const vci_link_msg_t *msg)
{
    (void)app;
    uint8_t wire[VCI_LINK_MAX_FRAME];
    const size_t len = vci_link_encode(wire, sizeof(wire), msg->flags, msg->seq, msg->msg_type,
                                       msg->payload, msg->payload_len);
    if (len == 0u) {
        return;
    }

    size_t pos = 0u;
    while (pos < len) {
        if (!bsp_usb_is_configured()) {
            break;
        }
        const uint32_t chunk =
            (len - pos > BSP_USB_CDC_MAX_CHUNK) ? BSP_USB_CDC_MAX_CHUNK : (uint32_t)(len - pos);
        while (!bsp_usb_cdc_tx_idle()) {
            os_task_yield();
        }
        if (!bsp_usb_cdc_write(&wire[pos], chunk)) {
            os_task_yield();
            continue;
        }
        pos += chunk;
    }
}

void task_usb_run(void *arg)
{
    vci_app_t *app = (vci_app_t *)arg;
    uint8_t rx[128];

    for (;;) {
        watchdog_heartbeat(&app->watchdog, app->wd_usb, os_time_us());

        const uint32_t n = bsp_usb_cdc_read(rx, sizeof(rx));
        for (uint32_t i = 0; i < n; ++i) {
            vci_link_frame_t frame;
            if (vci_link_decoder_feed(&app->usb_decoder, rx[i], &frame)) {
                vci_link_msg_t msg = {
                    .flags = frame.flags,
                    .seq = frame.seq,
                    .msg_type = frame.msg_type,
                    .payload_len = frame.payload_len,
                };
                if (frame.payload_len != 0u && frame.payload != NULL) {
                    memcpy(msg.payload, frame.payload, frame.payload_len);
                }
                (void)os_queue_put(app->q_usb_to_proto, &msg, OS_NO_WAIT);
            }
        }

        vci_link_msg_t out;
        while (os_queue_get(app->q_proto_to_usb, &out, OS_NO_WAIT) == OS_OK) {
            usb_send_frame(app, &out);
        }

        os_task_sleep_ms(1u);
    }
}

void task_usb_logger_sink(void *user, const uint8_t *data, size_t len)
{
    vci_app_t *app = (vci_app_t *)user;
    if (!app->log_usb_sink || !app->device_open) {
        return;
    }

    vci_link_msg_t msg = {
        .flags = VCI_LINK_FLAG_EVENT,
        .seq = app->event_seq++,
        .msg_type = (uint8_t)VCI_EVT_LOG_RECORD,
        .payload_len = (uint16_t)((len > VCI_LINK_MAX_PAYLOAD) ? VCI_LINK_MAX_PAYLOAD : len),
    };
    memcpy(msg.payload, data, msg.payload_len);
    (void)os_queue_put(app->q_proto_to_usb, &msg, OS_NO_WAIT);
}
