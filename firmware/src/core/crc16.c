#include "core/crc16.h"

/* Побитовая реализация: на 72 МГц Cortex-M3 обработка кадра 4 КиБ занимает
 * ~0.5 мс, что приемлемо, а таблица на 512 байт не расходуется. */
uint16_t crc16_ccitt_false_byte(uint16_t crc, uint8_t b)
{
    crc ^= (uint16_t)((uint16_t)b << 8);
    for (int i = 0; i < 8; ++i) {
        if (crc & 0x8000u) {
            crc = (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u);
        } else {
            crc = (uint16_t)(crc << 1);
        }
    }
    return crc;
}

uint16_t crc16_ccitt_false_update(uint16_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; ++i) {
        crc = crc16_ccitt_false_byte(crc, p[i]);
    }
    return crc;
}

uint16_t crc16_ccitt_false(const void *data, size_t len)
{
    return crc16_ccitt_false_update(CRC16_CCITT_FALSE_INIT, data, len);
}
