/*
 * crc16.h — CRC-16/CCITT-FALSE.
 *
 * Параметры: poly=0x1021, init=0xFFFF, refin=false, refout=false, xorout=0x0000.
 * Контрольное значение для строки "123456789" = 0x29B1.
 *
 * Используется и в кадрах VCI-Link v1, и в записях бинарного журнала.
 */
#ifndef VCI_CORE_CRC16_H
#define VCI_CORE_CRC16_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CRC16_CCITT_FALSE_INIT 0xFFFFu

/* Обновляет CRC одним байтом. */
uint16_t crc16_ccitt_false_byte(uint16_t crc, uint8_t b);

/* Обновляет CRC блоком данных (для инкрементального счёта). */
uint16_t crc16_ccitt_false_update(uint16_t crc, const void *data, size_t len);

/* Считает CRC блока с нуля. */
uint16_t crc16_ccitt_false(const void *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_CORE_CRC16_H */
