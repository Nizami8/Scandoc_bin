/*
 * kline_timing.h — временные параметры K-линии (ISO 9141-2 и ISO 14230-2).
 *
 * Все значения хранятся в микросекундах, хотя J2534 задаёт их в
 * миллисекундах: микросекундное разрешение нужно анализатору, который
 * измеряет реальные интервалы дилерского софта и сравнивает их с настройками.
 *
 * Смысл параметров (ISO 14230-2, таблица 5):
 *   P1 — межбайтовый интервал ВНУТРИ ответа ECU;
 *   P2 — от конца запроса тестера до начала ответа ECU;
 *   P3 — от конца ответа ECU до начала следующего запроса тестера;
 *   P4 — межбайтовый интервал ВНУТРИ запроса тестера;
 *   W0 — пауза перед началом медленной инициализации;
 *   W1 — от конца адресного байта (5 бод) до байта синхронизации 0x55;
 *   W2 — от 0x55 до первого ключевого байта KB1;
 *   W3 — от KB1 до KB2;
 *   W4 — от KB2 до инвертированного KB2, отправляемого тестером;
 *   W5 — минимальная пауза на «тихой» шине перед адресным байтом;
 *   Tidle — сколько линия должна быть свободна перед быстрой инициализацией;
 *   TiniL — длительность низкого уровня в Wake-up Pattern;
 *   Twup  — полный период Wake-up Pattern.
 */
#ifndef VCI_PROTO_KLINE_TIMING_H
#define VCI_PROTO_KLINE_TIMING_H

#include "core/j2534_defs.h"
#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t p1_min_us, p1_max_us;
    uint32_t p2_min_us, p2_max_us;
    uint32_t p3_min_us, p3_max_us;
    uint32_t p4_min_us, p4_max_us;

    uint32_t w0_us;
    uint32_t w1_us;
    uint32_t w2_us;
    uint32_t w3_us;
    uint32_t w4_us;
    uint32_t w5_us;

    uint32_t tidle_us;
    uint32_t tinil_us;
    uint32_t twup_us;
} kline_timing_t;

/* Значения по умолчанию из J2534-1 для ISO9141 (10400 бод, 5-бод init). */
void kline_timing_defaults_iso9141(kline_timing_t *t);

/* Значения по умолчанию из J2534-1 для ISO14230 (KWP2000). */
void kline_timing_defaults_iso14230(kline_timing_t *t);

/* Применяет один параметр SET_CONFIG (значение в миллисекундах, как в J2534).
 * Возвращает J2534_ERR_INVALID_IOCTL_ID, если параметр не относится к K-линии. */
j2534_status_t kline_timing_set_param(kline_timing_t *t, uint32_t param, uint32_t value_ms);

/* Читает параметр обратно в миллисекундах для GET_CONFIG. */
j2534_status_t kline_timing_get_param(const kline_timing_t *t, uint32_t param,
                                      uint32_t *value_ms);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_KLINE_TIMING_H */
