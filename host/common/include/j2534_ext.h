/*
 * j2534_ext.h -- расширения SAE J2534 v05.00.
 *
 * Реализованы КАК ЗАГЛУШКИ (ERR_NOT_SUPPORTED). Смысл: современное
 * дилерское ПО при загрузке DLL нередко резолвит эти символы через
 * GetProcAddress и отказывается работать, если их нет. Наличие
 * заглушек делает библиотеку загружаемой такими приложениями, при
 * этом честно сообщая, что v05.00-функциональность не поддержана.
 *
 * Числовые значения SelectType и константы медиа-подключения
 * помечены как НЕТОЧНО: спецификация v05.00 платная, значения взяты
 * из открытых реализаций и требуют перепроверки.
 */
#ifndef VCI_J2534_EXT_H
#define VCI_J2534_EXT_H

#include "j2534.h"

#ifdef __cplusplus
extern "C" {
#endif

/* SelectType для PassThruSelect */
#define READABLE_TYPE                   1u  /* НЕТОЧНО */
#define WRITABLE_TYPE                   2u  /* НЕТОЧНО */

/* DeviceConnectMedia (SDEVICE) */
#define MEDIA_SERIAL                    1u  /* НЕТОЧНО */
#define MEDIA_USB                       2u  /* НЕТОЧНО */
#define MEDIA_ETHERNET                  3u  /* НЕТОЧНО */
#define MEDIA_WIFI                      4u  /* НЕТОЧНО */
#define MEDIA_BLUETOOTH                 5u  /* НЕТОЧНО */

typedef struct {
    uint32_t  ChannelCount;      /* размер ChannelList */
    uint32_t  ChannelThreshold;  /* сколько каналов должно быть готово */
    uint32_t *ChannelList;
} SCHANNELSET;

typedef struct {
    uint32_t  Connector;
    uint32_t  NumOfResources;
    uint32_t *ResourceListPtr;
} RESOURCE_STRUCT;

/* Дескриптор логического канала ISO15765 (v05.00) */
typedef struct {
    uint32_t LocalTxFlags;
    uint32_t RemoteTxFlags;
    uint8_t  LocalAddress[5];
    uint8_t  RemoteAddress[5];
} ISO15765_CHANNEL_DESCRIPTOR;

J2534_EXPORT uint32_t J2534_API PassThruScanForDevices(uint32_t *pDeviceCount);

J2534_EXPORT uint32_t J2534_API PassThruGetNextDevice(SDEVICE *psDevice);

J2534_EXPORT uint32_t J2534_API PassThruLogicalConnect(uint32_t PhysicalChannelID,
                                                       uint32_t ProtocolID,
                                                       uint32_t Flags,
                                                       const void *pChannelDescriptor,
                                                       uint32_t *pChannelID);

J2534_EXPORT uint32_t J2534_API PassThruLogicalDisconnect(uint32_t ChannelID);

J2534_EXPORT uint32_t J2534_API PassThruSelect(SCHANNELSET *ChannelSetPtr,
                                               uint32_t SelectType,
                                               uint32_t Timeout);

J2534_EXPORT uint32_t J2534_API PassThruQueueMsgs(uint32_t ChannelID,
                                                  const PASSTHRU_MSG *pMsg,
                                                  uint32_t *pNumMsgs);

#ifdef __cplusplus
}
#endif

#endif /* VCI_J2534_EXT_H */
