/*
 * iso14230.h — обвязка ISO 14230-4 (KWP2000) поверх движка K-линии.
 *
 * Формат сообщения KWP2000:
 *   [Fmt] [Tgt] [Src] [Len] данные... [CS]
 * где в байте Fmt старшие два бита A1A0 задают наличие адресов:
 *   00 — без адресной информации,
 *   01 — режим CARB,
 *   10 — с адресами, физическая адресация,
 *   11 — с адресами, функциональная адресация;
 * младшие 6 бит — длина данных; если они равны нулю, длина вынесена в
 * отдельный байт Len после адресов.
 */
#ifndef VCI_PROTO_ISO14230_H
#define VCI_PROTO_ISO14230_H

#include "proto/kline.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Биты A1A0 байта формата. */
#define ISO14230_FMT_NO_ADDRESS 0x00u
#define ISO14230_FMT_CARB 0x40u
#define ISO14230_FMT_PHYSICAL 0x80u
#define ISO14230_FMT_FUNCTIONAL 0xC0u

/* Типовые адреса. */
#define ISO14230_ADDR_TESTER 0xF1u
#define ISO14230_ADDR_ECU_ENGINE 0x11u
#define ISO14230_ADDR_FUNCTIONAL 0x33u

/* SID StartCommunication и его положительный ответ. */
#define ISO14230_SID_START_COMM 0x81u
#define ISO14230_SID_START_COMM_RESP 0xC1u
#define ISO14230_SID_STOP_COMM 0x82u
#define ISO14230_SID_TESTER_PRESENT 0x3Eu

/* Отрицательный ответ и «занято, повторите позже». */
#define ISO14230_NEGATIVE_RESPONSE 0x7Fu
#define ISO14230_NRC_RESPONSE_PENDING 0x78u

typedef struct {
    uint8_t fmt;
    uint8_t target;
    uint8_t source;
    bool has_addresses;
    uint32_t data_offset; /* смещение данных от начала сообщения */
    uint32_t data_len;
    uint32_t total_len; /* включая контрольную сумму */
} iso14230_header_t;

void iso14230_cfg_defaults(kline_cfg_t *cfg);

/* Быстрая инициализация: Wake-up Pattern + StartCommunication.
 * target/source задают адреса; при has_addresses == false шлётся короткая
 * форма без адресных байт. */
j2534_status_t iso14230_fast_init(kline_ctx_t *ctx, uint8_t target, uint8_t source,
                                  bool functional, vci_time_us_t now_us);

/* Медленная инициализация 5 бод (адрес обычно 0x33). */
j2534_status_t iso14230_five_baud_init(kline_ctx_t *ctx, uint8_t addr, vci_time_us_t now_us);

/* Собирает сообщение с корректным байтом формата и, при необходимости,
 * отдельным байтом длины. Контрольная сумма НЕ добавляется — это делает
 * kline_send(). Возвращает длину или 0 при ошибке. */
uint32_t iso14230_build(uint8_t *out, uint32_t out_cap, uint8_t target, uint8_t source,
                        bool has_addresses, bool functional, const uint8_t *data,
                        uint32_t data_len);

/* Разбирает заголовок. Возвращает false, если байт данных недостаточно. */
bool iso14230_parse(const uint8_t *msg, uint32_t len, iso14230_header_t *out);

/* true, если сообщение — отрицательный ответ с NRC 0x78 (ждите ответ).
 * Такие ответы не завершают обмен: за ними придёт настоящий ответ. */
bool iso14230_is_response_pending(const uint8_t *msg, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_ISO14230_H */
