#include "tasks/app.h"

#include <string.h>

static vci_app_t s_app;

vci_app_t *vci_app(void)
{
    return &s_app;
}

void vci_app_init(vci_app_t *app)
{
    memset(app, 0, sizeof(*app));
    vci_link_decoder_init(&app->usb_decoder);

    for (uint32_t i = 0; i < VCI_MAX_CHANNELS; ++i) {
        vci_channel_init(&app->channels[i], i + 1u);
        analyzer_init(&app->analyzer[i]);
    }

    app->q_usb_to_proto = os_queue_create(sizeof(vci_link_msg_t), 8u);
    app->q_proto_to_usb = os_queue_create(sizeof(vci_link_msg_t), 8u);
    app->logger_mutex = os_mutex_create();

    vbatt_cfg_t vbatt_cfg;
    vbatt_cfg_defaults(&vbatt_cfg);
    vbatt_init(&app->vbatt, &vbatt_cfg);

    app->log_usb_sink = true;
    app->boot_time_us = os_time_us();
}
