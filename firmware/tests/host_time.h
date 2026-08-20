#ifndef VCI_TEST_HOST_TIME_H
#define VCI_TEST_HOST_TIME_H

#include "core/vci_types.h"

void host_time_reset(vci_time_us_t start_us);
void host_time_advance_us(vci_time_us_t delta_us);
void host_time_advance_ms(uint32_t ms);
vci_time_us_t host_time_now(void);

#endif /* VCI_TEST_HOST_TIME_H */
