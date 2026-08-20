/*
 * host_time.c — управляемые монотонные часы для юнит-тестов на x86 Linux.
 */
#include "os/os.h"

static vci_time_us_t s_now_us;

void host_time_reset(vci_time_us_t start_us)
{
    s_now_us = start_us;
}

void host_time_advance_us(vci_time_us_t delta_us)
{
    s_now_us += delta_us;
}

void host_time_advance_ms(uint32_t ms)
{
    s_now_us += (vci_time_us_t)ms * 1000u;
}

vci_time_us_t host_time_now(void)
{
    return s_now_us;
}

vci_time_us_t os_port_time_us(void)
{
    return s_now_us;
}
