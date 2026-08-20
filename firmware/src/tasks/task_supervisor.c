#include "tasks/task_supervisor.h"

#include <string.h>

#include "bsp/bsp.h"
#include "bsp/bsp_usb.h"
#include "diag/fault.h"
#include "tasks/app.h"
#include "tasks/task_logger.h"

static void watchdog_on_starvation(void *user, const char *task_name)
{
    vci_app_t *app = (vci_app_t *)user;
    task_logger_log(app, LOG_REC_TEXT, 0xFFu, 0u, 0u, os_time_us(), task_name,
                    (uint16_t)strlen(task_name));
}

static void watchdog_hw_refresh(void *user)
{
    (void)user;
    /* TODO(hardware-validation): IWDG->KR = 0xAAAA в bsp */
}

static void watchdog_hw_init(void *user, uint32_t period_ms)
{
    (void)user;
    (void)period_ms;
}

void task_supervisor_run(void *arg)
{
    vci_app_t *app = (vci_app_t *)arg;
    uint32_t blink = 0u;

    for (;;) {
        watchdog_heartbeat(&app->watchdog, app->wd_supervisor, os_time_us());
        watchdog_poll(&app->watchdog, os_time_us());

        bsp_led_toggle(BSP_LED_STATUS);
        if (bsp_usb_is_configured()) {
            bsp_led_set(BSP_LED_USB, true);
        } else {
            bsp_led_set(BSP_LED_USB, false);
        }

        if (watchdog_any_starving(&app->watchdog, os_time_us())) {
            bsp_led_set(BSP_LED_FAULT, true);
        } else {
            bsp_led_set(BSP_LED_FAULT, false);
        }

        blink++;
        (void)blink;
        os_task_sleep_ms(250u);
    }
}

void task_supervisor_init_watchdog(vci_app_t *app)
{
    watchdog_ops_t ops = {
        .hw_refresh = watchdog_hw_refresh,
        .hw_init = watchdog_hw_init,
        .on_starvation = watchdog_on_starvation,
        .user = app,
    };
    watchdog_init(&app->watchdog, &ops);
    watchdog_start(&app->watchdog, 8000u);

    app->wd_usb = watchdog_register_task(&app->watchdog, "usb", 2000u);
    app->wd_protocol = watchdog_register_task(&app->watchdog, "protocol", 2000u);
    app->wd_logger = watchdog_register_task(&app->watchdog, "logger", 5000u);
    app->wd_analyzer = watchdog_register_task(&app->watchdog, "analyzer", 5000u);
    app->wd_supervisor = watchdog_register_task(&app->watchdog, "supervisor", 5000u);
}
