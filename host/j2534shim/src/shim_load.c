/*
 * shim_load.c -- поиск и загрузка настоящей вендорской J2534 DLL.
 *
 * Путь берётся из vci_shim.ini ([shim] vendor_dll=...) или переменной
 * среды VCI_VENDOR_DLL (уже поддержана в vci_config_load()). Логирование
 * шима использует ТОТ ЖЕ формат/код, что и j2534dll (host/common/vci_trace),
 * только source = VCI_LOG_SOURCE_SHIM и component = "j2534shim" -- поэтому
 * логи шима разбираются theми же инструментами (host/tools/vci_log.py).
 */
#include "shim_internal.h"

#include <stdio.h>
#include <string.h>

shim_state_t g_shim;

void shim_state_construct(void)
{
    memset(&g_shim, 0, sizeof(g_shim));
    g_shim.mutex = vci_mutex_create();
}

static void *req_sym(vci_dynlib *lib, const char *name)
{
    return vci_dynlib_sym(lib, name);
}

uint32_t shim_ensure_loaded(char *err, size_t err_size)
{
    vci_mutex_lock(g_shim.mutex);

    if (g_shim.vendor.loaded) {
        vci_mutex_unlock(g_shim.mutex);
        return STATUS_NOERROR;
    }
    if (g_shim.vendor.load_failed) {
        if (err) snprintf(err, err_size, "%s", g_shim.vendor.load_error);
        vci_mutex_unlock(g_shim.mutex);
        return ERR_DEVICE_NOT_CONNECTED;
    }

    vci_config_load(&g_shim.cfg);
    g_shim.trace = vci_trace_create(&g_shim.cfg, "j2534shim", VCI_LOG_SOURCE_SHIM);

    if (!g_shim.cfg.vendor_dll[0]) {
        snprintf(g_shim.vendor.load_error, sizeof(g_shim.vendor.load_error),
                "vci_shim.ini: [shim] vendor_dll не задан (или VCI_VENDOR_DLL)");
        g_shim.vendor.load_failed = 1;
        if (err) snprintf(err, err_size, "%s", g_shim.vendor.load_error);
        vci_trace_error(g_shim.trace, ERR_DEVICE_NOT_CONNECTED, g_shim.vendor.load_error);
        vci_mutex_unlock(g_shim.mutex);
        return ERR_DEVICE_NOT_CONNECTED;
    }

    g_shim.vendor.lib = vci_dynlib_open(g_shim.cfg.vendor_dll, g_shim.vendor.load_error,
                                       sizeof(g_shim.vendor.load_error));
    if (!g_shim.vendor.lib) {
        g_shim.vendor.load_failed = 1;
        if (err) snprintf(err, err_size, "%s", g_shim.vendor.load_error);
        vci_trace_error(g_shim.trace, ERR_DEVICE_NOT_CONNECTED, g_shim.vendor.load_error);
        vci_mutex_unlock(g_shim.mutex);
        return ERR_DEVICE_NOT_CONNECTED;
    }

    g_shim.vendor.Open                   = (fn_open_t)req_sym(g_shim.vendor.lib, "PassThruOpen");
    g_shim.vendor.Close                  = (fn_close_t)req_sym(g_shim.vendor.lib, "PassThruClose");
    g_shim.vendor.Connect                = (fn_connect_t)req_sym(g_shim.vendor.lib, "PassThruConnect");
    g_shim.vendor.Disconnect             = (fn_disconnect_t)req_sym(g_shim.vendor.lib, "PassThruDisconnect");
    g_shim.vendor.ReadMsgs                = (fn_readmsgs_t)req_sym(g_shim.vendor.lib, "PassThruReadMsgs");
    g_shim.vendor.WriteMsgs                = (fn_writemsgs_t)req_sym(g_shim.vendor.lib, "PassThruWriteMsgs");
    g_shim.vendor.StartPeriodicMsg          = (fn_startperiodic_t)req_sym(g_shim.vendor.lib, "PassThruStartPeriodicMsg");
    g_shim.vendor.StopPeriodicMsg           = (fn_stopperiodic_t)req_sym(g_shim.vendor.lib, "PassThruStopPeriodicMsg");
    g_shim.vendor.StartMsgFilter            = (fn_startfilter_t)req_sym(g_shim.vendor.lib, "PassThruStartMsgFilter");
    g_shim.vendor.StopMsgFilter             = (fn_stopfilter_t)req_sym(g_shim.vendor.lib, "PassThruStopMsgFilter");
    g_shim.vendor.SetProgrammingVoltage     = (fn_setprogvolt_t)req_sym(g_shim.vendor.lib, "PassThruSetProgrammingVoltage");
    g_shim.vendor.ReadVersion               = (fn_readversion_t)req_sym(g_shim.vendor.lib, "PassThruReadVersion");
    g_shim.vendor.GetLastError              = (fn_getlasterror_t)req_sym(g_shim.vendor.lib, "PassThruGetLastError");
    g_shim.vendor.Ioctl                     = (fn_ioctl_t)req_sym(g_shim.vendor.lib, "PassThruIoctl");

    g_shim.vendor.ScanForDevices      = (fn_scanfordevices_t)req_sym(g_shim.vendor.lib, "PassThruScanForDevices");
    g_shim.vendor.GetNextDevice       = (fn_getnextdevice_t)req_sym(g_shim.vendor.lib, "PassThruGetNextDevice");
    g_shim.vendor.LogicalConnect      = (fn_logicalconnect_t)req_sym(g_shim.vendor.lib, "PassThruLogicalConnect");
    g_shim.vendor.LogicalDisconnect   = (fn_logicaldisconnect_t)req_sym(g_shim.vendor.lib, "PassThruLogicalDisconnect");
    g_shim.vendor.Select              = (fn_select_t)req_sym(g_shim.vendor.lib, "PassThruSelect");
    g_shim.vendor.QueueMsgs           = (fn_queuemsgs_t)req_sym(g_shim.vendor.lib, "PassThruQueueMsgs");

    if (!g_shim.vendor.Open || !g_shim.vendor.Close || !g_shim.vendor.Connect ||
        !g_shim.vendor.ReadMsgs || !g_shim.vendor.WriteMsgs) {
        snprintf(g_shim.vendor.load_error, sizeof(g_shim.vendor.load_error),
                "'%s' не экспортирует обязательные символы J2534 v04.04",
                g_shim.cfg.vendor_dll);
        g_shim.vendor.load_failed = 1;
        vci_dynlib_close(g_shim.vendor.lib);
        g_shim.vendor.lib = NULL;
        if (err) snprintf(err, err_size, "%s", g_shim.vendor.load_error);
        vci_trace_error(g_shim.trace, ERR_DEVICE_NOT_CONNECTED, g_shim.vendor.load_error);
        vci_mutex_unlock(g_shim.mutex);
        return ERR_DEVICE_NOT_CONNECTED;
    }

    g_shim.vendor.loaded = 1;
    vci_trace_textf(g_shim.trace, VCI_LOG_INFO, "vendor_dll загружен: %s", g_shim.cfg.vendor_dll);
    vci_mutex_unlock(g_shim.mutex);
    return STATUS_NOERROR;
}
