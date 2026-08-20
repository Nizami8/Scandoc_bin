/*
 * iso9141.h — обвязка ISO 9141-2 поверх общего движка K-линии.
 *
 * ISO 9141-2 отличается от KWP2000 тем, что:
 *  - используется только медленная инициализация 5 бод адресом 0x33;
 *  - заголовок фиксированный трёхбайтовый (fmt, target, source), поля длины
 *    нет, поэтому сообщение закрывается по межбайтовой паузе P1max;
 *  - контрольная сумма — сумма байт по модулю 256.
 */
#ifndef VCI_PROTO_ISO9141_H
#define VCI_PROTO_ISO9141_H

#include "proto/kline.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Стандартный адрес запроса диагностики. */
#define ISO9141_INIT_ADDRESS 0x33u

/* Ожидаемые ключевые байты режима ISO 9141-2. */
#define ISO9141_KEYBYTE1 0x08u
#define ISO9141_KEYBYTE2 0x08u

void iso9141_cfg_defaults(kline_cfg_t *cfg);

/* Медленная инициализация стандартным адресом 0x33. */
j2534_status_t iso9141_five_baud_init(kline_ctx_t *ctx, vci_time_us_t now_us);

/* Собирает трёхбайтовый заголовок ISO 9141-2.
 * fmt обычно 0x68 (физический запрос), target 0x6A, source 0xF1. */
uint32_t iso9141_build_header(uint8_t *out, uint8_t fmt, uint8_t target, uint8_t source);

/* true, если ключевые байты соответствуют режиму ISO 9141-2 (0x08 0x08). */
bool iso9141_keybytes_valid(const uint8_t *kb, uint32_t count);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_ISO9141_H */
