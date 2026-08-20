/*
 * shim_wrappers.c -- обёртки J2534 v04.04 + v05.00, каждая:
 *   1) shim_ensure_loaded() -- лениво грузит вендорскую DLL;
 *   2) полностью логирует вход: vci_call_begin, vci_call_arg_xxx, vci_call_in;
 *   3) вызывает настоящую функцию вендора (если она у него есть);
 *   4) логирует выход и возвращает РЕАЛЬНЫЙ код возврата вендора (шим
 *      никогда не подменяет семантику ответа настоящего адаптера).
 */
#include "shim_internal.h"
#include "vci_symbols.h"

#include <stdio.h>

#define ENSURE_OR_RETURN(call_ptr, api_id, fn_field)                              \
    do {                                                                          \
        char err[256]; err[0] = '\0';                                            \
        uint32_t erc = shim_ensure_loaded(err, sizeof(err));                     \
        (call_ptr)->tr = g_shim.trace;                                           \
        if (erc != STATUS_NOERROR || !g_shim.vendor.fn_field) {                  \
            uint32_t rc2 = (erc != STATUS_NOERROR) ? erc : ERR_NOT_SUPPORTED;     \
            vci_call_in(call_ptr);                                               \
            return vci_call_end(call_ptr, rc2);                                  \
        }                                                                        \
    } while (0)

J2534_EXPORT uint32_t J2534_API PassThruOpen(const void *pName, uint32_t *pDeviceID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(NULL, &call, VCI_API_PASSTHRU_OPEN); /* трейс ещё не создан */
    vci_call_arg_ptr(&call, "pName", pName);
    vci_call_arg_ptr(&call, "pDeviceID", pDeviceID);

    {
        char err[256]; err[0] = '\0';
        uint32_t erc = shim_ensure_loaded(err, sizeof(err));
        call.tr = g_shim.trace; /* трейс уже создан внутри shim_ensure_loaded() */
        if (erc != STATUS_NOERROR || !g_shim.vendor.Open) {
            vci_call_in(&call);
            return vci_call_end(&call, (erc != STATUS_NOERROR) ? erc : ERR_NOT_SUPPORTED);
        }
    }
    vci_call_in(&call);
    rc = g_shim.vendor.Open(pName, pDeviceID);
    if (rc == STATUS_NOERROR && pDeviceID) vci_call_arg_u32(&call, "*pDeviceID", *pDeviceID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruClose(uint32_t DeviceID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_CLOSE);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_CLOSE, Close);
    vci_call_in(&call);
    rc = g_shim.vendor.Close(DeviceID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruConnect(uint32_t DeviceID, uint32_t ProtocolID,
                                                uint32_t Flags, uint32_t BaudRate,
                                                uint32_t *pChannelID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_CONNECT);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    vci_call_arg_protocol(&call, "ProtocolID", ProtocolID);
    vci_call_arg_connect_flags(&call, "Flags", Flags);
    vci_call_arg_u32(&call, "BaudRate", BaudRate);
    vci_call_arg_ptr(&call, "pChannelID", pChannelID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_CONNECT, Connect);
    vci_call_in(&call);
    rc = g_shim.vendor.Connect(DeviceID, ProtocolID, Flags, BaudRate, pChannelID);
    if (rc == STATUS_NOERROR && pChannelID) vci_call_arg_u32(&call, "*pChannelID", *pChannelID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruDisconnect(uint32_t ChannelID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_DISCONNECT);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_DISCONNECT, Disconnect);
    vci_call_in(&call);
    rc = g_shim.vendor.Disconnect(ChannelID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruReadMsgs(uint32_t ChannelID, PASSTHRU_MSG *pMsg,
                                                 uint32_t *pNumMsgs, uint32_t Timeout)
{
    vci_call call;
    uint32_t rc;
    uint32_t requested = pNumMsgs ? *pNumMsgs : 0;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_READ_MSGS);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_ptr(&call, "pMsg", pMsg);
    vci_call_arg_ptr(&call, "pNumMsgs", pNumMsgs);
    vci_call_arg_timeout(&call, "Timeout", Timeout);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_READ_MSGS, ReadMsgs);
    vci_call_in(&call);
    rc = g_shim.vendor.ReadMsgs(ChannelID, pMsg, pNumMsgs, Timeout);
    if (pNumMsgs) {
        uint32_t got = *pNumMsgs;
        if (got > requested) got = requested;
        if (got > 0 && pMsg) vci_call_arg_msg_array(&call, "*pMsg", pMsg, got);
        vci_call_arg_num_msgs(&call, "*pNumMsgs", *pNumMsgs);
        if (got > 0 && pMsg) {
            uint32_t i;
            for (i = 0; i < got; i++) {
                vci_wire_msg wm;
                wm.protocol_id = pMsg[i].ProtocolID;
                wm.rx_status = pMsg[i].RxStatus;
                wm.tx_flags = pMsg[i].TxFlags;
                wm.timestamp_us = pMsg[i].Timestamp;
                wm.data_size = pMsg[i].DataSize;
                wm.extra_data_index = pMsg[i].ExtraDataIndex;
                wm.data = pMsg[i].Data;
                vci_trace_bus_msg(g_shim.trace, 0, ChannelID, &wm);
            }
        }
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruWriteMsgs(uint32_t ChannelID, const PASSTHRU_MSG *pMsg,
                                                  uint32_t *pNumMsgs, uint32_t Timeout)
{
    vci_call call;
    uint32_t rc;
    uint32_t count = pNumMsgs ? *pNumMsgs : 0;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_WRITE_MSGS);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_msg_array(&call, "pMsg", pMsg, count);
    vci_call_arg_ptr(&call, "pNumMsgs", pNumMsgs);
    vci_call_arg_timeout(&call, "Timeout", Timeout);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_WRITE_MSGS, WriteMsgs);
    vci_call_in(&call);
    rc = g_shim.vendor.WriteMsgs(ChannelID, pMsg, pNumMsgs, Timeout);
    if (pNumMsgs) {
        uint32_t sent = *pNumMsgs;
        uint32_t i;
        vci_call_arg_num_msgs(&call, "*pNumMsgs", sent);
        for (i = 0; i < sent && i < count && pMsg; i++) {
            vci_wire_msg wm;
            wm.protocol_id = pMsg[i].ProtocolID;
            wm.rx_status = pMsg[i].RxStatus;
            wm.tx_flags = pMsg[i].TxFlags;
            wm.timestamp_us = pMsg[i].Timestamp;
            wm.data_size = pMsg[i].DataSize;
            wm.extra_data_index = pMsg[i].ExtraDataIndex;
            wm.data = pMsg[i].Data;
            vci_trace_bus_msg(g_shim.trace, 1, ChannelID, &wm);
        }
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruStartPeriodicMsg(uint32_t ChannelID,
                                                         const PASSTHRU_MSG *pMsg,
                                                         uint32_t *pMsgID, uint32_t TimeInterval)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_START_PERIODIC_MSG);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_msg(&call, "pMsg", pMsg);
    vci_call_arg_ptr(&call, "pMsgID", pMsgID);
    vci_call_arg_u32(&call, "TimeInterval", TimeInterval);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_START_PERIODIC_MSG, StartPeriodicMsg);
    vci_call_in(&call);
    rc = g_shim.vendor.StartPeriodicMsg(ChannelID, pMsg, pMsgID, TimeInterval);
    if (rc == STATUS_NOERROR && pMsgID) vci_call_arg_u32(&call, "*pMsgID", *pMsgID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruStopPeriodicMsg(uint32_t ChannelID, uint32_t MsgID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_STOP_PERIODIC_MSG);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_u32(&call, "MsgID", MsgID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_STOP_PERIODIC_MSG, StopPeriodicMsg);
    vci_call_in(&call);
    rc = g_shim.vendor.StopPeriodicMsg(ChannelID, MsgID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruStartMsgFilter(uint32_t ChannelID, uint32_t FilterType,
                                                       const PASSTHRU_MSG *pMaskMsg,
                                                       const PASSTHRU_MSG *pPatternMsg,
                                                       const PASSTHRU_MSG *pFlowControlMsg,
                                                       uint32_t *pFilterID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_START_MSG_FILTER);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_filter_type(&call, "FilterType", FilterType);
    vci_call_arg_msg(&call, "pMaskMsg", pMaskMsg);
    vci_call_arg_msg(&call, "pPatternMsg", pPatternMsg);
    vci_call_arg_msg(&call, "pFlowControlMsg", pFlowControlMsg);
    vci_call_arg_ptr(&call, "pFilterID", pFilterID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_START_MSG_FILTER, StartMsgFilter);
    vci_call_in(&call);
    rc = g_shim.vendor.StartMsgFilter(ChannelID, FilterType, pMaskMsg, pPatternMsg,
                                      pFlowControlMsg, pFilterID);
    if (rc == STATUS_NOERROR && pFilterID) vci_call_arg_u32(&call, "*pFilterID", *pFilterID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruStopMsgFilter(uint32_t ChannelID, uint32_t FilterID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_STOP_MSG_FILTER);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_u32(&call, "FilterID", FilterID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_STOP_MSG_FILTER, StopMsgFilter);
    vci_call_in(&call);
    rc = g_shim.vendor.StopMsgFilter(ChannelID, FilterID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruSetProgrammingVoltage(uint32_t DeviceID,
                                                              uint32_t PinNumber,
                                                              uint32_t Voltage)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_SET_PROG_VOLTAGE);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    vci_call_arg_u32(&call, "PinNumber", PinNumber);
    vci_call_arg_voltage(&call, "Voltage", Voltage);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_SET_PROG_VOLTAGE, SetProgrammingVoltage);
    vci_call_in(&call);
    rc = g_shim.vendor.SetProgrammingVoltage(DeviceID, PinNumber, Voltage);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruReadVersion(uint32_t DeviceID, char *pFirmwareVersion,
                                                    char *pDllVersion, char *pApiVersion)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_READ_VERSION);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    vci_call_arg_ptr(&call, "pFirmwareVersion", pFirmwareVersion);
    vci_call_arg_ptr(&call, "pDllVersion", pDllVersion);
    vci_call_arg_ptr(&call, "pApiVersion", pApiVersion);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_READ_VERSION, ReadVersion);
    vci_call_in(&call);
    rc = g_shim.vendor.ReadVersion(DeviceID, pFirmwareVersion, pDllVersion, pApiVersion);
    if (rc == STATUS_NOERROR) {
        if (pFirmwareVersion) vci_call_arg_str(&call, "*pFirmwareVersion", pFirmwareVersion);
        if (pDllVersion) vci_call_arg_str(&call, "*pDllVersion", pDllVersion);
        if (pApiVersion) vci_call_arg_str(&call, "*pApiVersion", pApiVersion);
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruGetLastError(char *pErrorDescription)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_GET_LAST_ERROR);
    vci_call_arg_ptr(&call, "pErrorDescription", pErrorDescription);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_GET_LAST_ERROR, GetLastError);
    vci_call_in(&call);
    rc = g_shim.vendor.GetLastError(pErrorDescription);
    if (rc == STATUS_NOERROR && pErrorDescription) {
        vci_call_arg_str(&call, "*pErrorDescription", pErrorDescription);
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruIoctl(uint32_t ChannelID, uint32_t IoctlID,
                                              const void *pInput, void *pOutput)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_IOCTL);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_ioctl(&call, "IoctlID", IoctlID);
    if (IoctlID == GET_CONFIG || IoctlID == SET_CONFIG) {
        vci_call_arg_sconfig_list(&call, "pInput", (const SCONFIG_LIST *)pInput);
    } else {
        vci_call_arg_ptr(&call, "pInput", pInput);
    }
    vci_call_arg_ptr(&call, "pOutput", pOutput);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_IOCTL, Ioctl);
    vci_call_in(&call);
    rc = g_shim.vendor.Ioctl(ChannelID, IoctlID, pInput, pOutput);
    if (rc == STATUS_NOERROR && IoctlID == GET_CONFIG && pOutput == NULL && pInput) {
        /* GET_CONFIG пишет результат обратно в тот же SCONFIG_LIST, на который
         * указывает pInput -- логируем уже обновлённые значения. */
        vci_call_arg_sconfig_list(&call, "pInput(after)", (const SCONFIG_LIST *)pInput);
    }
    if (rc == STATUS_NOERROR && (IoctlID == READ_VBATT || IoctlID == READ_PROG_VOLTAGE) && pOutput) {
        vci_call_arg_u32(&call, "*pOutput", *(const uint32_t *)pOutput);
    }
    return vci_call_end(&call, rc);
}

/* ------------------------------------------------------------------ */
/* J2534-2 (v05.00) -- пробрасываются, только если вендор их экспортирует */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruScanForDevices(uint32_t *pDeviceCount)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_SCAN_FOR_DEVICES);
    vci_call_arg_ptr(&call, "pDeviceCount", pDeviceCount);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_SCAN_FOR_DEVICES, ScanForDevices);
    vci_call_in(&call);
    rc = g_shim.vendor.ScanForDevices(pDeviceCount);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruGetNextDevice(SDEVICE *psDevice)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_GET_NEXT_DEVICE);
    vci_call_arg_ptr(&call, "psDevice", psDevice);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_GET_NEXT_DEVICE, GetNextDevice);
    vci_call_in(&call);
    rc = g_shim.vendor.GetNextDevice(psDevice);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruLogicalConnect(uint32_t PhysicalChannelID,
                                                       uint32_t ProtocolID, uint32_t Flags,
                                                       const void *pChannelDescriptor,
                                                       uint32_t *pChannelID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_LOGICAL_CONNECT);
    vci_call_arg_u32(&call, "PhysicalChannelID", PhysicalChannelID);
    vci_call_arg_protocol(&call, "ProtocolID", ProtocolID);
    vci_call_arg_hex32(&call, "Flags", Flags);
    vci_call_arg_ptr(&call, "pChannelDescriptor", pChannelDescriptor);
    vci_call_arg_ptr(&call, "pChannelID", pChannelID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_LOGICAL_CONNECT, LogicalConnect);
    vci_call_in(&call);
    rc = g_shim.vendor.LogicalConnect(PhysicalChannelID, ProtocolID, Flags, pChannelDescriptor,
                                      pChannelID);
    if (rc == STATUS_NOERROR && pChannelID) vci_call_arg_u32(&call, "*pChannelID", *pChannelID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruLogicalDisconnect(uint32_t ChannelID)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_LOGICAL_DISCONNECT);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_LOGICAL_DISCONNECT, LogicalDisconnect);
    vci_call_in(&call);
    rc = g_shim.vendor.LogicalDisconnect(ChannelID);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruSelect(SCHANNELSET *ChannelSetPtr, uint32_t SelectType,
                                               uint32_t Timeout)
{
    vci_call call;
    uint32_t rc;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_SELECT);
    vci_call_arg_ptr(&call, "ChannelSetPtr", ChannelSetPtr);
    vci_call_arg_u32(&call, "SelectType", SelectType);
    vci_call_arg_timeout(&call, "Timeout", Timeout);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_SELECT, Select);
    vci_call_in(&call);
    rc = g_shim.vendor.Select(ChannelSetPtr, SelectType, Timeout);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruQueueMsgs(uint32_t ChannelID, const PASSTHRU_MSG *pMsg,
                                                  uint32_t *pNumMsgs)
{
    vci_call call;
    uint32_t rc;
    uint32_t count = pNumMsgs ? *pNumMsgs : 0;
    vci_call_begin(g_shim.trace, &call, VCI_API_PASSTHRU_QUEUE_MSGS);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_msg_array(&call, "pMsg", pMsg, count);
    vci_call_arg_ptr(&call, "pNumMsgs", pNumMsgs);
    ENSURE_OR_RETURN(&call, VCI_API_PASSTHRU_QUEUE_MSGS, QueueMsgs);
    vci_call_in(&call);
    rc = g_shim.vendor.QueueMsgs(ChannelID, pMsg, pNumMsgs);
    if (pNumMsgs) vci_call_arg_num_msgs(&call, "*pNumMsgs", *pNumMsgs);
    return vci_call_end(&call, rc);
}
