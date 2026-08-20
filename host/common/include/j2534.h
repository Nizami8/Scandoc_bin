/*
 * j2534.h -- SAE J2534-1 (v04.04) PassThru API + отдельные расширения J2534-2.
 *
 * Проект: VCI (STM32F105RCT6) -- host-side stack.
 *
 * ВАЖНО о типах.
 * -------------
 * Спецификация J2534 описывает все скалярные поля как `unsigned long`.
 * В Win32 и в Win64 (LLP64) `unsigned long` -- ровно 32 бита, поэтому
 * подстановка uint32_t даёт БИТ-В-БИТ совместимый ABI на Windows и
 * одновременно позволяет собрать ту же самую структуру на Linux (LP64),
 * где `unsigned long` был бы 64-битным и сломал бы раскладку.
 * Поэтому весь публичный API объявлен через uint32_t.
 *
 * Соглашение о вызовах: __stdcall на Windows (как требует J2534),
 * cdecl на остальных платформах (там ABI один).
 */
#ifndef VCI_J2534_H
#define VCI_J2534_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Соглашения о вызовах / экспорт                                      */
/* ------------------------------------------------------------------ */
#if defined(_WIN32) || defined(__CYGWIN__)
#  define J2534_API __stdcall
   /* На Windows имена экспортируются исключительно через .def-файл,
    * чтобы получить чистые undecorated-имена без @N суффикса. */
#  define J2534_EXPORT
#else
#  define J2534_API
#  define J2534_EXPORT __attribute__((visibility("default")))
#endif

#if defined(_WIN32)
/* Проверка предположения о размере unsigned long на Windows. */
typedef char j2534_ulong_size_assert[(sizeof(unsigned long) == 4) ? 1 : -1];
#endif

/* ------------------------------------------------------------------ */
/* Идентификаторы протоколов (J2534-1 v04.04, таблица Protocol ID)     */
/* ------------------------------------------------------------------ */
#define J1850VPW                        0x00000001u
#define J1850PWM                        0x00000002u
#define ISO9141                         0x00000003u
#define ISO14230                        0x00000004u
#define CAN                             0x00000005u
#define ISO15765                        0x00000006u
#define SCI_A_ENGINE                    0x00000007u
#define SCI_A_TRANS                     0x00000008u
#define SCI_B_ENGINE                    0x00000009u
#define SCI_B_TRANS                     0x0000000Au

/* --- J2534-2: pin-select варианты (_PS) ---------------------------- */
/* Подтверждено по J2534-2 (2020) и по нескольким независимым
 * реализациям заголовка. Наше устройство их НЕ поддерживает
 * (ERR_NOT_SUPPORTED), но идентификаторы объявлены, чтобы приложения
 * дилерского ПО могли их запрашивать и корректно получать отказ. */
#define J1850VPW_PS                     0x00008000u
#define J1850PWM_PS                     0x00008001u
#define ISO9141_PS                      0x00008002u
#define ISO14230_PS                     0x00008003u
#define CAN_PS                          0x00008004u
#define ISO15765_PS                     0x00008005u
#define J2610_PS                        0x00008006u
#define SW_ISO15765_PS                  0x00008007u
#define SW_CAN_PS                       0x00008008u
#define GM_UART_PS                      0x00008009u
#define UART_ECHO_BYTE_PS               0x0000800Au  /* НЕТОЧНО: см. docs/protocol/j2534_notes.md */
#define HONDA_DIAGH_PS                  0x0000800Bu  /* НЕТОЧНО */
#define J1939_PS                        0x0000800Cu  /* НЕТОЧНО */
#define J1708_PS                        0x0000800Du  /* НЕТОЧНО */
#define TP2_0_PS                        0x0000800Eu  /* НЕТОЧНО */
#define FT_CAN_PS                       0x0000800Fu  /* НЕТОЧНО */
#define FT_ISO15765_PS                  0x00008010u  /* НЕТОЧНО */

/* --- J2534-2: дополнительные каналы (_CHx), базовые значения ------- */
#define CAN_CH1                         0x00009000u
#define J1850VPW_CH1                    0x00009080u
#define J1850PWM_CH1                    0x00009160u
#define ISO9141_CH1                     0x00009240u
#define ISO14230_CH1                    0x00009320u
#define ISO15765_CH1                    0x00009400u
#define SW_CAN_CAN_CH1                  0x00009480u
#define SW_CAN_ISO15765_CH1             0x00009560u
#define J2610_CH1                       0x00009640u
#define ANALOG_IN_CH1                   0x0000C000u

/* ------------------------------------------------------------------ */
/* Коды ошибок (J2534-1 v04.04)                                        */
/* ------------------------------------------------------------------ */
#define STATUS_NOERROR                  0x00u
#define ERR_NOT_SUPPORTED               0x01u
#define ERR_INVALID_CHANNEL_ID          0x02u
#define ERR_INVALID_PROTOCOL_ID         0x03u
#define ERR_NULL_PARAMETER              0x04u
#define ERR_INVALID_IOCTL_VALUE         0x05u
#define ERR_INVALID_FLAGS               0x06u
#define ERR_FAILED                      0x07u
#define ERR_DEVICE_NOT_CONNECTED        0x08u
#define ERR_TIMEOUT                     0x09u
#define ERR_INVALID_MSG                 0x0Au
#define ERR_INVALID_TIME_INTERVAL       0x0Bu
#define ERR_EXCEEDED_LIMIT              0x0Cu
#define ERR_INVALID_MSG_ID              0x0Du
#define ERR_DEVICE_IN_USE               0x0Eu
#define ERR_INVALID_IOCTL_ID            0x0Fu
#define ERR_BUFFER_EMPTY                0x10u
#define ERR_BUFFER_FULL                 0x11u
#define ERR_BUFFER_OVERFLOW             0x12u
#define ERR_PIN_INVALID                 0x13u
#define ERR_CHANNEL_IN_USE              0x14u
#define ERR_MSG_PROTOCOL_ID             0x15u
#define ERR_INVALID_FILTER_ID           0x16u
#define ERR_NO_FLOW_CONTROL             0x17u
#define ERR_NOT_UNIQUE                  0x18u
#define ERR_INVALID_BAUDRATE            0x19u
#define ERR_INVALID_DEVICE_ID           0x1Au

/* J2534-2 / v05.00 дополнения */
#define ERR_INVALID_DEVICE_ID_2         0x1Au  /* синоним, для читаемости */
#define ERR_DEVICE_NOT_OPEN             0x1Bu  /* НЕТОЧНО (v05.00) */
#define ERR_RESOURCE_CONFLICT           0x1Cu  /* НЕТОЧНО (v05.00) */
#define ERR_MSG_NOT_ALLOWED             0x1Du  /* НЕТОЧНО (v05.00) */

/* ------------------------------------------------------------------ */
/* Флаги PassThruConnect (ConnectFlags)                                */
/* ------------------------------------------------------------------ */
#define CAN_29BIT_ID                    0x00000100u
#define ISO9141_NO_CHECKSUM             0x00000200u
#define CAN_ID_BOTH                     0x00000800u
#define ISO9141_K_LINE_ONLY             0x00001000u
#define SNIFF_MODE                      0x10000000u  /* J2534-2 */

/* ------------------------------------------------------------------ */
/* RxStatus                                                            */
/* ------------------------------------------------------------------ */
#define TX_MSG_TYPE                     0x00000001u  /* 1 = loopback/echo TX */
#define START_OF_MESSAGE                0x00000002u  /* ISO15765: FirstFrame indication */
#define RX_BREAK                        0x00000004u
#define TX_INDICATION                   0x00000008u  /* он же TX_DONE */
#define TX_DONE                         0x00000008u
#define ISO15765_PADDING_ERROR          0x00000010u
#define ISO15765_ADDR_TYPE              0x00000080u  /* extended addressing */
#define ISO15765_EXT_ADDR               0x00000080u
/* CAN_29BIT_ID (0x100) используется и в RxStatus */
/* J2534-2 */
#define SW_CAN_HV_RX                    0x00010000u
#define SW_CAN_HS_RX                    0x00020000u
#define SW_CAN_NS_RX                    0x00040000u
#define ANALOG_OVERFLOW                 0x00010000u  /* только аналоговые каналы */

/* ------------------------------------------------------------------ */
/* TxFlags                                                             */
/* ------------------------------------------------------------------ */
#define TX_NORMAL_TRANSMIT              0x00000000u
#define ISO15765_FRAME_PAD              0x00000040u
/* ISO15765_ADDR_TYPE (0x80), CAN_29BIT_ID (0x100) -- см. выше */
#define WAIT_P3_MIN_ONLY                0x00000200u
#define SW_CAN_HV_TX                    0x00000400u  /* J2534-2 */
#define SCI_MODE                        0x00400000u
#define SCI_TX_VOLTAGE                  0x00800000u

/* ------------------------------------------------------------------ */
/* Ioctl ID                                                            */
/* ------------------------------------------------------------------ */
#define GET_CONFIG                      0x01u
#define SET_CONFIG                      0x02u
#define READ_VBATT                      0x03u
#define FIVE_BAUD_INIT                  0x04u
#define FAST_INIT                       0x05u
/* 0x06 -- не назначен в v04.04 */
#define CLEAR_TX_BUFFER                 0x07u
#define CLEAR_RX_BUFFER                 0x08u
#define CLEAR_PERIODIC_MSGS             0x09u
#define CLEAR_MSG_FILTERS               0x0Au
#define CLEAR_FUNCT_MSG_LOOKUP_TABLE    0x0Bu
#define ADD_TO_FUNCT_MSG_LOOKUP_TABLE   0x0Cu
#define DELETE_FROM_FUNCT_MSG_LOOKUP_TABLE 0x0Du
#define READ_PROG_VOLTAGE               0x0Eu
/* J2534-2 */
#define SW_CAN_HS                       0x00008000u  /* НЕТОЧНО */
#define SW_CAN_NS                       0x00008001u  /* НЕТОЧНО */
#define SET_POLL_RESPONSE               0x00008002u  /* НЕТОЧНО */
#define BECOME_MASTER                   0x00008003u  /* НЕТОЧНО */

/* ------------------------------------------------------------------ */
/* Идентификаторы параметров конфигурации (SCONFIG.Parameter)          */
/* Значения сверены с J2534-1 v04.04 и с тремя независимыми            */
/* реализациями заголовка. Обратите внимание на "разрывы" нумерации:   */
/* W0 == 0x19 (а не 0x0E), T3_MAX == 0x24 (вне блока T1..T5).          */
/* ------------------------------------------------------------------ */
#define DATA_RATE                       0x01u
/* 0x02 -- не назначен */
#define LOOPBACK                        0x03u
#define NODE_ADDRESS                    0x04u
#define NETWORK_LINE                    0x05u
#define P1_MIN                          0x06u  /* не используется интерфейсом */
#define P1_MAX                          0x07u
#define P2_MIN                          0x08u  /* не используется интерфейсом */
#define P2_MAX                          0x09u  /* не используется интерфейсом */
#define P3_MIN                          0x0Au
#define P3_MAX                          0x0Bu  /* не используется интерфейсом */
#define P4_MIN                          0x0Cu
#define P4_MAX                          0x0Du  /* не используется интерфейсом */
#define W1                              0x0Eu
#define W2                              0x0Fu
#define W3                              0x10u
#define W4                              0x11u
#define W5                              0x12u
#define TIDLE                           0x13u
#define TINIL                           0x14u
#define TWUP                            0x15u
#define PARITY                          0x16u
#define BIT_SAMPLE_POINT                0x17u
#define SYNC_JUMP_WIDTH                 0x18u
#define W0                              0x19u
#define T1_MAX                          0x1Au
#define T2_MAX                          0x1Bu
#define T4_MAX                          0x1Cu
#define T5_MAX                          0x1Du
#define ISO15765_BS                     0x1Eu
#define ISO15765_STMIN                  0x1Fu
#define DATA_BITS                       0x20u
#define FIVE_BAUD_MOD                   0x21u
#define BS_TX                           0x22u
#define STMIN_TX                        0x23u
#define T3_MAX                          0x24u
#define ISO15765_WFT_MAX                0x25u
/* Синонимы, встречающиеся в вендорских заголовках */
#define ISO15765_BS_TX                  BS_TX
#define ISO15765_STMIN_TX               STMIN_TX

/* J2534-2 параметры (подмножество) */
#define CAN_MIXED_FORMAT                0x00008000u
#define J1962_PINS                      0x00008001u
#define SW_CAN_HS_DATA_RATE             0x00008010u
#define SW_CAN_SPEEDCHANGE_ENABLE       0x00008011u
#define SW_CAN_RES_SWITCH               0x00008012u
#define ACTIVE_CHANNELS                 0x00008020u
#define SAMPLE_RATE                     0x00008021u
#define SAMPLES_PER_READING             0x00008022u
#define READINGS_PER_MSG                0x00008023u
#define AVERAGING_METHOD                0x00008024u
#define SAMPLE_RESOLUTION               0x00008025u
#define INPUT_RANGE_LOW                 0x00008026u
#define INPUT_RANGE_HIGH                0x00008027u

/* Значения для PARITY */
#define NO_PARITY                       0u
#define ODD_PARITY                      1u
#define EVEN_PARITY                     2u

/* Значения для NETWORK_LINE */
#define BUS_NORMAL                      0u
#define BUS_PLUS                        1u
#define BUS_MINUS                       2u

/* Значения для DATA_BITS */
#define DATA_BITS_8                     0u
#define DATA_BITS_7                     1u

/* Значения для CAN_MIXED_FORMAT (J2534-2) */
#define CAN_MIXED_FORMAT_OFF            0u
#define CAN_MIXED_FORMAT_ON             1u
#define CAN_MIXED_FORMAT_ALL_FRAMES     2u

/* Методы усреднения (J2534-2, аналоговые каналы) */
#define SIMPLE_AVERAGE                  0x00000000u
#define MAX_LIMIT_AVERAGE               0x00000001u
#define MIN_LIMIT_AVERAGE               0x00000002u
#define MEDIAN_AVERAGE                  0x00000003u

/* ------------------------------------------------------------------ */
/* Типы фильтров                                                       */
/* ------------------------------------------------------------------ */
#define PASS_FILTER                     0x00000001u
#define BLOCK_FILTER                    0x00000002u
#define FLOW_CONTROL_FILTER             0x00000003u

/* ------------------------------------------------------------------ */
/* Программируемое напряжение                                          */
/* ------------------------------------------------------------------ */
#define SHORT_TO_GROUND                 0xFFFFFFFEu
#define VOLTAGE_OFF                     0xFFFFFFFFu

/* ------------------------------------------------------------------ */
/* Структуры                                                           */
/* ------------------------------------------------------------------ */

/* Максимальный размер данных одного сообщения (J2534-1: 4128). */
#define J2534_MAX_MSG_DATA              4128u

typedef struct {
    uint32_t ProtocolID;      /* см. Protocol ID */
    uint32_t RxStatus;        /* битовая маска RxStatus */
    uint32_t TxFlags;         /* битовая маска TxFlags */
    uint32_t Timestamp;       /* микросекунды, монотонно */
    uint32_t DataSize;        /* число значащих байт в Data */
    uint32_t ExtraDataIndex;  /* индекс "дополнительных" данных */
    uint8_t  Data[J2534_MAX_MSG_DATA];
} PASSTHRU_MSG;

typedef struct {
    uint32_t Parameter;
    uint32_t Value;
} SCONFIG;

typedef struct {
    uint32_t  NumOfParams;
    SCONFIG  *ConfigPtr;
} SCONFIG_LIST;

typedef struct {
    uint32_t  NumOfBytes;
    uint8_t  *BytePtr;
} SBYTE_ARRAY;

/* v05.00: описание устройства для ScanForDevices/GetNextDevice.
 * Объявлено для совместимости; наши реализации возвращают
 * ERR_NOT_SUPPORTED (см. j2534_ext.h). */
typedef struct {
    char     DeviceName[80];
    uint32_t DeviceAvailable;
    uint32_t DeviceDLLFWStatus;
    uint32_t DeviceConnectMedia;
    uint32_t DeviceConnectSpeed;
    uint32_t DeviceSignalQuality;
    uint32_t DeviceSignalStrength;
} SDEVICE;

/* ------------------------------------------------------------------ */
/* Экспортируемые функции J2534-1 v04.04                               */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruOpen(const void *pName, uint32_t *pDeviceID);

J2534_EXPORT uint32_t J2534_API PassThruClose(uint32_t DeviceID);

J2534_EXPORT uint32_t J2534_API PassThruConnect(uint32_t DeviceID,
                                                uint32_t ProtocolID,
                                                uint32_t Flags,
                                                uint32_t BaudRate,
                                                uint32_t *pChannelID);

J2534_EXPORT uint32_t J2534_API PassThruDisconnect(uint32_t ChannelID);

J2534_EXPORT uint32_t J2534_API PassThruReadMsgs(uint32_t ChannelID,
                                                 PASSTHRU_MSG *pMsg,
                                                 uint32_t *pNumMsgs,
                                                 uint32_t Timeout);

J2534_EXPORT uint32_t J2534_API PassThruWriteMsgs(uint32_t ChannelID,
                                                  const PASSTHRU_MSG *pMsg,
                                                  uint32_t *pNumMsgs,
                                                  uint32_t Timeout);

J2534_EXPORT uint32_t J2534_API PassThruStartPeriodicMsg(uint32_t ChannelID,
                                                         const PASSTHRU_MSG *pMsg,
                                                         uint32_t *pMsgID,
                                                         uint32_t TimeInterval);

J2534_EXPORT uint32_t J2534_API PassThruStopPeriodicMsg(uint32_t ChannelID, uint32_t MsgID);

J2534_EXPORT uint32_t J2534_API PassThruStartMsgFilter(uint32_t ChannelID,
                                                       uint32_t FilterType,
                                                       const PASSTHRU_MSG *pMaskMsg,
                                                       const PASSTHRU_MSG *pPatternMsg,
                                                       const PASSTHRU_MSG *pFlowControlMsg,
                                                       uint32_t *pFilterID);

J2534_EXPORT uint32_t J2534_API PassThruStopMsgFilter(uint32_t ChannelID, uint32_t FilterID);

J2534_EXPORT uint32_t J2534_API PassThruSetProgrammingVoltage(uint32_t DeviceID,
                                                              uint32_t PinNumber,
                                                              uint32_t Voltage);

J2534_EXPORT uint32_t J2534_API PassThruReadVersion(uint32_t DeviceID,
                                                    char *pFirmwareVersion,
                                                    char *pDllVersion,
                                                    char *pApiVersion);

J2534_EXPORT uint32_t J2534_API PassThruGetLastError(char *pErrorDescription);

J2534_EXPORT uint32_t J2534_API PassThruIoctl(uint32_t ChannelID,
                                              uint32_t IoctlID,
                                              const void *pInput,
                                              void *pOutput);

#ifdef __cplusplus
}
#endif

#endif /* VCI_J2534_H */
