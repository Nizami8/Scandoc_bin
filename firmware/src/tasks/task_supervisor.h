#ifndef VCI_TASKS_TASK_SUPERVISOR_H
#define VCI_TASKS_TASK_SUPERVISOR_H

#include "tasks/app.h"

#ifdef __cplusplus
extern "C" {
#endif

void task_supervisor_run(void *arg);
void task_supervisor_init_watchdog(vci_app_t *app);

#ifdef __cplusplus
}
#endif

#endif /* VCI_TASKS_TASK_SUPERVISOR_H */
