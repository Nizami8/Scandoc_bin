/*
 * main.c — точка входа прошивки VCI (STM32F105RCT6, плата StarLine Sigma V2
 * S204 — см. bsp/board_sigma_v2_s204.h).
 */
#include "bsp/board_sigma_v2_s204.h"
#include "bsp/bsp.h"
#include "bsp/bsp_adc.h"
#include "bsp/bsp_spi.h"
#include "bsp/bsp_timer.h"
#include "bsp/bsp_uart.h"
#include "bsp/bsp_usb.h"
#include "core/j2534_defs.h"
#include "diag/fault.h"
#include "os/os.h"
#include "storage/mx25l3233f.h"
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
static mx25l3233f_ctx_t s_flash;

/* Инициализирует SPI и MX25L3233F, проверяет JEDEC ID (0xC2 0x20 0x16 —
 * первый шаг bring-up чек-листа, docs/boards/starline_sigma_v2_s204.md) и
 * поднимает flash-сток лога только если чип реально отозвался — иначе
 * пины/распиновка SPI (TODO(schematic) в board_sigma_v2_s204.h) ещё не
 * подтверждены на конкретном экземпляре платы, и лучше молча остаться без
 * flash-стока (USB-поток лога продолжает работать), чем писать в никуда. */
static bool board_flash_storage_init(vci_app_t *app)
{
    bsp_spi_init(BSP_SPI1);
    bsp_spi_flash_cs_init();
    mx25l3233f_init(&s_flash, bsp_spi_flash_ops());

    uint8_t jedec[3];
    mx25l3233f_read_jedec_id(&s_flash, jedec);
    if (!mx25l3233f_jedec_id_is_valid(jedec)) {
        return false;
    }

    if (!flash_log_ring_init(&app->flash_log, &s_flash, BOARD_FLASH_LOG_BASE_ADDR,
                             BOARD_FLASH_LOG_REGION_SIZE)) {
        return false;
    }
    return true;
}

int main(void)
{
    bsp_clock_init();
    bsp_pins_init();
    bsp_led_init();
    bsp_timer_init_clock_source();
    bsp_adc_init();
    bsp_uart_init(BSP_UART1, 10400u, 8u, J2534_PARITY_NONE);
    /* UART2 на этой плате НЕ мост к ESP8266 (см. bsp/bsp_uart.h) — просто
     * держим порт готовым как опциональный отладочный выход, по умолчанию
     * не подключённый ни к одному стоку логгера ниже. */
    bsp_uart_init(BSP_UART2, 115200u, 8u, J2534_PARITY_NONE);
    bsp_usb_init();

    (void)fault_consume_pending_dump();

    vci_app_t *app = vci_app();
    vci_app_init(app);

    app->flash_sink_ready = board_flash_storage_init(app);

    logger_sinks_t sinks = {
        .usb_cdc_write = task_usb_logger_sink,
        /* .uart_bridge_write осознанно не подключён: на Sigma V2 S204 нет
         * ESP8266, основной хост-канал — USB (см. board_sigma_v2_s204.h). */
        .flash_write = app->flash_sink_ready ? task_logger_flash_sink : NULL,
        .user = app,
    };
    logger_init(&app->logger, s_log_ring, sizeof(s_log_ring), &sinks);
    logger_set_sink_enabled(&app->logger, true, false, app->flash_sink_ready);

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
