/*
 * j2534_ext_stub.c -- заглушки J2534-2 (v05.00), см. j2534_ext.h и
 * docs/protocol/j2534_notes.md §4.3/§1. Наше устройство не реализует
 * функциональность v05.00, но экспортирует эти символы, чтобы дилерское
 * ПО, зондирующее их через GetProcAddress, получало корректный отказ
 * вместо сбоя при загрузке.
 */
#include "dll_internal.h"
#include "j2534_ext.h"
#include "vci_symbols.h"

static uint32_t ext_stub(uint32_t api_id, const char *name)
{
    vci_call call;
    vci_call_begin(g_dll.trace, &call, api_id);
    vci_call_in(&call);
    last_error_set(name, ERR_NOT_SUPPORTED, "функциональность J2534-2 не реализована устройством");
    return vci_call_end(&call, ERR_NOT_SUPPORTED);
}

J2534_EXPORT uint32_t J2534_API PassThruScanForDevices(uint32_t *pDeviceCount)
{
    (void)pDeviceCount;
    return ext_stub(VCI_API_PASSTHRU_SCAN_FOR_DEVICES, "PassThruScanForDevices");
}

J2534_EXPORT uint32_t J2534_API PassThruGetNextDevice(SDEVICE *psDevice)
{
    (void)psDevice;
    return ext_stub(VCI_API_PASSTHRU_GET_NEXT_DEVICE, "PassThruGetNextDevice");
}

J2534_EXPORT uint32_t J2534_API PassThruLogicalConnect(uint32_t PhysicalChannelID,
                                                       uint32_t ProtocolID, uint32_t Flags,
                                                       const void *pChannelDescriptor,
                                                       uint32_t *pChannelID)
{
    (void)PhysicalChannelID; (void)ProtocolID; (void)Flags;
    (void)pChannelDescriptor; (void)pChannelID;
    return ext_stub(VCI_API_PASSTHRU_LOGICAL_CONNECT, "PassThruLogicalConnect");
}

J2534_EXPORT uint32_t J2534_API PassThruLogicalDisconnect(uint32_t ChannelID)
{
    (void)ChannelID;
    return ext_stub(VCI_API_PASSTHRU_LOGICAL_DISCONNECT, "PassThruLogicalDisconnect");
}

J2534_EXPORT uint32_t J2534_API PassThruSelect(SCHANNELSET *ChannelSetPtr, uint32_t SelectType,
                                               uint32_t Timeout)
{
    (void)ChannelSetPtr; (void)SelectType; (void)Timeout;
    return ext_stub(VCI_API_PASSTHRU_SELECT, "PassThruSelect");
}

J2534_EXPORT uint32_t J2534_API PassThruQueueMsgs(uint32_t ChannelID, const PASSTHRU_MSG *pMsg,
                                                  uint32_t *pNumMsgs)
{
    (void)ChannelID; (void)pMsg; (void)pNumMsgs;
    return ext_stub(VCI_API_PASSTHRU_QUEUE_MSGS, "PassThruQueueMsgs");
}
