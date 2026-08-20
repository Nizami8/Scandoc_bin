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

#ifdef __cplusplus
}
#endif

#endif /* VCI_TASKS_TASK_LOGGER_H */
