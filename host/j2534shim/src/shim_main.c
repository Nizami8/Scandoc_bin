/*
 * shim_main.c -- точка входа модуля host/j2534shim (см. dll_main.c в
 * host/j2534dll -- та же роль: сообщить host/common/vci_platform.c
 * HMODULE самого себя на Windows).
 */
#include "shim_internal.h"

#if defined(_WIN32)
#include <windows.h>

void *vci_self_module_handle = NULL;

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        vci_self_module_handle = (void *)hModule;
        shim_state_construct();
        break;
    case DLL_PROCESS_DETACH:
        if (g_shim.vendor.lib) vci_dynlib_close(g_shim.vendor.lib);
        vci_trace_destroy(g_shim.trace);
        break;
    default:
        break;
    }
    return TRUE;
}

#else

__attribute__((constructor))
static void on_load(void)
{
    shim_state_construct();
}

__attribute__((destructor))
static void on_unload(void)
{
    if (g_shim.vendor.lib) vci_dynlib_close(g_shim.vendor.lib);
    vci_trace_destroy(g_shim.trace);
}

#endif
