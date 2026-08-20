#ifndef VCI_TASKS_TASK_LOGGER_H
#define VCI_TASKS_TASK_LOGGER_H

#include "core/vci_types.h"
#include "tasks/app.h"

#ifdef __cplusplus
extern "C" {
#endif

void task_logger_run(void *arg);
bool task_logger_log(vci_app_t *app, uint8_t type, uint8_t channel_id, uint8_t direction,
                     uint8_t bus_flags, vci_time_us_t ts, const void *payload, uint16_t len);

/* Сток лога в SPI NOR (storage/flash_log_ring.h) — обёртка под сигнатуру
 * logger_sinks_t.flash_write, user = vci_app_t* (см. main.c). На плате
 * Sigma V2 S204 это единственный энергонезависимый сток (в отличие от
 * прежнего проекта, где предполагался ESP8266-мост, которого на этой плате
 * нет — см. bsp/board_sigma_v2_s204.h). */
void task_logger_flash_sink(void *user, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_TASKS_TASK_LOGGER_H */
