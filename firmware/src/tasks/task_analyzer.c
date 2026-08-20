#include "tasks/task_analyzer.h"

#include <string.h>

#include "bsp/bsp_adc.h"
#include "tasks/app.h"

static void send_analyzer_event(vci_app_t *app, uint32_t channel_id)
{
    uint8_t tlv[512];
    const size_t tlv_len =
        analyzer_serialize(&app->analyzer[channel_id - 1u], (uint8_t)channel_id, tlv, sizeof(tlv));
    if (tlv_len == 0u) {
        return;
    }

    uint8_t body[520];
    vci_wr_u32(body, channel_id);
    vci_wr_u32(body + 4u, (uint32_t)tlv_len);
    memcpy(body + 8u, tlv, tlv_len);

    vci_link_msg_t msg = {
        .flags = VCI_LINK_FLAG_EVENT,
        .seq = app->event_seq++,
        .msg_type = (uint8_t)VCI_EVT_ANALYZER_UPDATE,
        .payload_len = (uint16_t)(8u + tlv_len),
    };
    memcpy(msg.payload, body, msg.payload_len);
    (void)os_queue_put(app->q_proto_to_usb, &msg, OS_NO_WAIT);
}

static void send_status_event(vci_app_t *app)
{
    uint8_t body[12];
    vci_wr_u32(body, (uint32_t)(os_time_us() / 1000000u));
    vci_wr_u32(body + 4u, vbatt_get_mv(&app->vbatt));
    vci_wr_u32(body + 8u, 0u);

    vci_link_msg_t msg = {
        .flags = VCI_LINK_FLAG_EVENT,
        .seq = app->event_seq++,
        .msg_type = (uint8_t)VCI_EVT_STATUS,
        .payload_len = 12u,
    };
    memcpy(msg.payload, body, sizeof(body));
    (void)os_queue_put(app->q_proto_to_usb, &msg, OS_NO_WAIT);
}

void task_analyzer_run(void *arg)
{
    vci_app_t *app = (vci_app_t *)arg;
    uint32_t tick = 0u;

    for (;;) {
        watchdog_heartbeat(&app->watchdog, app->wd_analyzer, os_time_us());

        /* TODO(hardware-validation): реальный отсчёт АЦП Vbatt через bsp_adc. */
        vbatt_on_sample(&app->vbatt, 2048u);

        for (uint32_t i = 0; i < VCI_MAX_CHANNELS; ++i) {
            if (!app->channels[i].connected) {
                continue;
            }
            analyzer_feed_bus_baud(&app->analyzer[i], app->channels[i].baudrate);
            analyzer_feed_isotp_fc(&app->analyzer[i], app->channels[i].isotp.stats.fc_seen,
                                   app->channels[i].isotp.stats.last_fc_bs,
                                   app->channels[i].isotp.stats.last_fc_stmin_us);
        }

        if ((tick % 10u) == 0u) {
            send_status_event(app);
        }
        if ((tick % 20u) == 0u) {
            for (uint32_t c = 1u; c <= VCI_MAX_CHANNELS; ++c) {
                if (app->channels[c - 1u].connected) {
                    send_analyzer_event(app, c);
                }
            }
        }
        tick++;

        os_task_sleep_ms(100u);
    }
}
