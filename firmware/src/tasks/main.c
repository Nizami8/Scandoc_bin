/*
 * main.c — точка входа прошивки VCI (STM32F105RCT6).
 */
#include "bsp/bsp.h"
#include "bsp/bsp_adc.h"
#include "bsp/bsp_timer.h"
#include "bsp/bsp_uart.h"
#include "bsp/bsp_usb.h"
#include "core/j2534_defs.h"
#include "diag/fault.h"
#include "os/os.h"
#include "tasks/app.h"
#include "tasks/task_analyzer.h"
#include "tasks/task_logger.h"
#include "tasks/task_protocol.h"
#include "tasks/task_supervisor.h"
#include "tasks/task_usb.h"

#ifndef VCI_LOG_RING_BYTES
#define VCI_LOG_RING_BYTES 8192u
#endif

static uint8_t s_log_ring[VCI_LOG_RING_BYTES];

int main(void)
{
    bsp_clock_init();
    bsp_pins_init();
    bsp_led_init();
    bsp_timer_init_clock_source();
    bsp_adc_init();
    bsp_uart_init(BSP_UART1, 10400u, 8u, J2534_PARITY_NONE);
    bsp_uart_init(BSP_UART2, 115200u, 8u, J2534_PARITY_NONE);
    bsp_usb_init();

    (void)fault_consume_pending_dump();

    vci_app_t *app = vci_app();
    vci_app_init(app);

    logger_sinks_t sinks = {
        .usb_cdc_write = task_usb_logger_sink,
        .user = app,
    };
    logger_init(&app->logger, s_log_ring, sizeof(s_log_ring), &sinks);

    task_supervisor_init_watchdog(app);

    os_init();

    const os_task_cfg_t tasks[] = {
        {.name = "supervisor",
         .fn = task_supervisor_run,
         .arg = app,
         .stack_words = 256u,
         .priority = OS_PRIO_REALTIME},
        {.name = "usb",
         .fn = task_usb_run,
         .arg = app,
         .stack_words = 512u,
         .priority = OS_PRIO_HIGH},
        {.name = "protocol",
         .fn = task_protocol_run,
         .arg = app,
         .stack_words = 768u,
         .priority = OS_PRIO_ABOVE_NORMAL},
        {.name = "logger",
         .fn = task_logger_run,
         .arg = app,
         .stack_words = 256u,
         .priority = OS_PRIO_NORMAL},
        {.name = "analyzer",
         .fn = task_analyzer_run,
         .arg = app,
         .stack_words = 384u,
         .priority = OS_PRIO_LOW},
    };

    for (uint32_t i = 0; i < sizeof(tasks) / sizeof(tasks[0]); ++i) {
        if (os_task_create(&tasks[i]) == NULL) {
            bsp_led_set(BSP_LED_FAULT, true);
            for (;;) {
            }
        }
    }

    os_start();
    return 0;
}
