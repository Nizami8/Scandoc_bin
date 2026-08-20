/*
 * dll_main.c -- точка входа модуля.
 *
 * На Windows нужен DllMain, чтобы host/common/src/vci_platform.c мог
 * узнать HMODULE самого себя (GetModuleFileNameA требует его для
 * определения каталога, где лежит DLL -- см. vci_module_dir()).
 * На POSIX аналог не нужен: там путь берётся через dladdr().
 */
#include "dll_internal.h"

#if defined(_WIN32)
#include <windows.h>

void *vci_self_module_handle = NULL;

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        vci_self_module_handle = (void *)hModule;
        dll_state_construct();
        break;
    case DLL_PROCESS_DETACH:
        dll_maybe_stop();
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
    dll_state_construct();
}

__attribute__((destructor))
static void on_unload(void)
{
    dll_maybe_stop();
}

#endif
