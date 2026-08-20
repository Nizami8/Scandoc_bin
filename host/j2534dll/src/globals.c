/*
 * globals.c -- глобальное состояние host/j2534dll и его жизненный цикл.
 */
#include "dll_internal.h"

#include <string.h>

dll_state_t g_dll;

/* Вызывается из конструктора модуля (dll_main.c) ДО того, как загрузчик
 * может отдать управление какому-либо потоку приложения, поэтому создание
 * мьютекса здесь не имеет проблемы "курица и яйцо" с самим мьютексом. */
void dll_state_construct(void)
{
    memset(&g_dll, 0, sizeof(g_dll));
    g_dll.mutex = vci_mutex_create();
    g_dll.next_device_id = 1;
}

int dll_ensure_started(char *err, size_t err_size)
{
    vci_mutex_lock(g_dll.mutex);
    if (g_dll.rpc) {
        vci_mutex_unlock(g_dll.mutex);
        return 0; /* уже запущено */
    }
    vci_config_load(&g_dll.cfg);
    g_dll.trace = vci_trace_create(&g_dll.cfg, "j2534dll", VCI_LOG_SOURCE_DLL);
    g_dll.rpc = rpc_open(&g_dll.cfg, g_dll.trace, err, err_size);
    if (!g_dll.rpc) {
        vci_trace_destroy(g_dll.trace);
        g_dll.trace = NULL;
        vci_mutex_unlock(g_dll.mutex);
        return -1;
    }
    vci_mutex_unlock(g_dll.mutex);
    return 0;
}

void dll_maybe_stop(void)
{
    vci_mutex_lock(g_dll.mutex);
    if (g_dll.open_count <= 0 && g_dll.rpc) {
        rpc_close(g_dll.rpc);
        g_dll.rpc = NULL;
        vci_trace_destroy(g_dll.trace);
        g_dll.trace = NULL;
    }
    vci_mutex_unlock(g_dll.mutex);
}

channel_slot_t *dll_find_channel(uint32_t channel_id)
{
    uint32_t i;
    for (i = 0; i < RPC_MAX_CHANNELS; i++) {
        if (g_dll.channels[i].used && g_dll.channels[i].channel_id == channel_id) {
            return &g_dll.channels[i];
        }
    }
    return NULL;
}

device_slot_t *dll_find_device(uint32_t device_id)
{
    uint32_t i;
    for (i = 0; i < RPC_MAX_DEVICES; i++) {
        if (g_dll.devices[i].used && g_dll.devices[i].device_id == device_id) {
            return &g_dll.devices[i];
        }
    }
    return NULL;
}
