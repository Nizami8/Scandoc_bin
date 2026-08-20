/*
 * bsp_time_port.c — связка os_port_time_us() с TIM2 на ARM-цели.
 */
#include "os/os.h"

#if defined(__arm__) || defined(__thumb__)

#include "bsp/bsp_timer.h"

vci_time_us_t os_port_time_us(void)
{
    return bsp_timer_now_us();
}

#endif
