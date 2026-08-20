#ifndef VCI_TASKS_TASK_USB_H
#define VCI_TASKS_TASK_USB_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

void task_usb_run(void *arg);
void task_usb_logger_sink(void *user, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_TASKS_TASK_USB_H */
