/*
 * vci_types.h — базовые типы прошивки VCI.
 *
 * Заголовок намеренно не зависит ни от CMSIS, ни от FreeRTOS: он должен
 * компилироваться и на ARM-цели, и на хосте (x86 Linux) для юнит-тестов.
 */
#ifndef VCI_CORE_VCI_TYPES_H
#define VCI_CORE_VCI_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Монотонное время устройства, микросекунды с момента старта. */
typedef uint64_t vci_time_us_t;

/* Максимальный размер полезной нагрузки кадра VCI-Link v1. */
#define VCI_LINK_MAX_PAYLOAD 4096u

/* Максимальный размер данных одного сообщения PASSTHRU_MSG.
 * J2534-1 требует 4128 байт, но с учётом лимита кадра транспорт делит
 * такие сообщения на фрагменты (флаг more_fragments). */
#define VCI_MSG_MAX_DATA 4128u

/* Количество физических каналов, поддерживаемых железом.
 * CAN1, CAN2, K-line(USART), L-line/второй K-line, J1850. */
#ifndef VCI_MAX_CHANNELS
#define VCI_MAX_CHANNELS 5u
#endif

/* Лимиты, требуемые ТЗ (J2534 требует минимум 10). */
#define VCI_MAX_FILTERS_PER_CHANNEL 16u
#define VCI_MAX_PERIODIC_PER_CHANNEL 16u

/* Направление передачи для журнала и статистики. */
typedef enum {
    VCI_DIR_RX = 0, /* шина -> устройство */
    VCI_DIR_TX = 1, /* устройство -> шина */
    VCI_DIR_HOST_IN = 2,  /* ПК -> устройство */
    VCI_DIR_HOST_OUT = 3, /* устройство -> ПК */
} vci_direction_t;

/* Утилиты little-endian чтения/записи. Прошивка работает на LE-платформах,
 * но явные функции исключают проблемы выравнивания на Cortex-M. */
static inline void vci_wr_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static inline void vci_wr_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static inline void vci_wr_u64(uint8_t *p, uint64_t v)
{
    vci_wr_u32(p, (uint32_t)(v & 0xFFFFFFFFu));
    vci_wr_u32(p + 4, (uint32_t)(v >> 32));
}

static inline uint16_t vci_rd_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t vci_rd_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline uint64_t vci_rd_u64(const uint8_t *p)
{
    return (uint64_t)vci_rd_u32(p) | ((uint64_t)vci_rd_u32(p + 4) << 32);
}

#define VCI_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

#ifdef __cplusplus
}
#endif

#endif /* VCI_CORE_VCI_TYPES_H */
