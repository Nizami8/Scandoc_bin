#include "tasks/task_logger.h"

#include "tasks/app.h"
#include "tasks/task_usb.h"

void task_logger_run(void *arg)
{
    vci_app_t *app = (vci_app_t *)arg;

    for (;;) {
        watchdog_heartbeat(&app->watchdog, app->wd_logger, os_time_us());

        os_mutex_lock(app->logger_mutex, OS_WAIT_FOREVER);
        (void)logger_drain(&app->logger, 16u);
        os_mutex_unlock(app->logger_mutex);

        os_task_sleep_ms(5u);
    }
}

bool task_logger_log(vci_app_t *app, uint8_t type, uint8_t channel_id, uint8_t direction,
                     uint8_t bus_flags, vci_time_us_t ts, const void *payload, uint16_t len)
{
    bool ok;
    os_mutex_lock(app->logger_mutex, OS_WAIT_FOREVER);
    ok = logger_log(&app->logger, type, channel_id, direction, bus_flags, ts, payload, len);
    os_mutex_unlock(app->logger_mutex);
    return ok;
}

void task_logger_flash_sink(void *user, const uint8_t *data, size_t len)
{
    vci_app_t *app = (vci_app_t *)user;
    if (!app->flash_sink_ready) {
        return;
    }
    flash_log_ring_write(&app->flash_log, data, len);
}
