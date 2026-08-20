/*
 * shim_internal.h -- внутреннее состояние host/j2534shim.
 *
 * Шим -- это J2534 DLL, которая сама грузит НАСТОЯЩУЮ вендорскую J2534
 * DLL (путь -- vci_shim.ini / VCI_VENDOR_DLL) и прозрачно перенаправляет
 * все вызовы в неё, полностью логируя вход/выход через тот же
 * host/common/vci_trace, что и host/j2534dll (source = VCI_LOG_SOURCE_SHIM).
 * См. docs/protocol/capture_workflow.md.
 */
#ifndef VCI_J2534SHIM_INTERNAL_H
#define VCI_J2534SHIM_INTERNAL_H

#include "j2534.h"
#include "j2534_ext.h"
#include "vci_config.h"
#include "vci_platform.h"
#include "vci_trace.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t (J2534_API *fn_open_t)(const void *, uint32_t *);
typedef uint32_t (J2534_API *fn_close_t)(uint32_t);
typedef uint32_t (J2534_API *fn_connect_t)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t *);
typedef uint32_t (J2534_API *fn_disconnect_t)(uint32_t);
typedef uint32_t (J2534_API *fn_readmsgs_t)(uint32_t, PASSTHRU_MSG *, uint32_t *, uint32_t);
typedef uint32_t (J2534_API *fn_writemsgs_t)(uint32_t, const PASSTHRU_MSG *, uint32_t *, uint32_t);
typedef uint32_t (J2534_API *fn_startperiodic_t)(uint32_t, const PASSTHRU_MSG *, uint32_t *, uint32_t);
typedef uint32_t (J2534_API *fn_stopperiodic_t)(uint32_t, uint32_t);
typedef uint32_t (J2534_API *fn_startfilter_t)(uint32_t, uint32_t, const PASSTHRU_MSG *,
                                               const PASSTHRU_MSG *, const PASSTHRU_MSG *, uint32_t *);
typedef uint32_t (J2534_API *fn_stopfilter_t)(uint32_t, uint32_t);
typedef uint32_t (J2534_API *fn_setprogvolt_t)(uint32_t, uint32_t, uint32_t);
typedef uint32_t (J2534_API *fn_readversion_t)(uint32_t, char *, char *, char *);
typedef uint32_t (J2534_API *fn_getlasterror_t)(char *);
typedef uint32_t (J2534_API *fn_ioctl_t)(uint32_t, uint32_t, const void *, void *);

typedef uint32_t (J2534_API *fn_scanfordevices_t)(uint32_t *);
typedef uint32_t (J2534_API *fn_getnextdevice_t)(SDEVICE *);
typedef uint32_t (J2534_API *fn_logicalconnect_t)(uint32_t, uint32_t, uint32_t, const void *, uint32_t *);
typedef uint32_t (J2534_API *fn_logicaldisconnect_t)(uint32_t);
typedef uint32_t (J2534_API *fn_select_t)(SCHANNELSET *, uint32_t, uint32_t);
typedef uint32_t (J2534_API *fn_queuemsgs_t)(uint32_t, const PASSTHRU_MSG *, uint32_t *);

typedef struct {
    vci_dynlib *lib;
    int         loaded;      /* dlopen успешен                                */
    int         load_failed; /* пробовали и не смогли -- не повторяем на каждый вызов */
    char        load_error[256];

    fn_open_t               Open;
    fn_close_t              Close;
    fn_connect_t             Connect;
    fn_disconnect_t          Disconnect;
    fn_readmsgs_t             ReadMsgs;
    fn_writemsgs_t            WriteMsgs;
    fn_startperiodic_t        StartPeriodicMsg;
    fn_stopperiodic_t         StopPeriodicMsg;
    fn_startfilter_t          StartMsgFilter;
    fn_stopfilter_t           StopMsgFilter;
    fn_setprogvolt_t          SetProgrammingVoltage;
    fn_readversion_t          ReadVersion;
    fn_getlasterror_t         GetLastError;
    fn_ioctl_t                Ioctl;

    fn_scanfordevices_t       ScanForDevices;
    fn_getnextdevice_t        GetNextDevice;
    fn_logicalconnect_t       LogicalConnect;
    fn_logicaldisconnect_t    LogicalDisconnect;
    fn_select_t               Select;
    fn_queuemsgs_t            QueueMsgs;
} shim_vendor_t;

typedef struct {
    vci_mutex   *mutex;
    vci_config   cfg;
    vci_trace   *trace;
    shim_vendor_t vendor;
} shim_state_t;

extern shim_state_t g_shim;

void shim_state_construct(void);
/* Гарантирует, что вендорская DLL загружена (идемпотентно). Возвращает 0 при
 * успехе; при неудаче -- код ошибки J2534 и текст в err. */
uint32_t shim_ensure_loaded(char *err, size_t err_size);

#ifdef __cplusplus
}
#endif

#endif /* VCI_J2534SHIM_INTERNAL_H */
