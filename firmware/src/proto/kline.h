/*
 * kline.h — общий движок K-линии для ISO 9141-2 и ISO 14230-4 (KWP2000).
 *
 * Оба протокола физически одинаковы (одна полудуплексная линия K, обычно
 * 10400 бод, 8N1) и различаются форматом заголовка и процедурой
 * инициализации, поэтому реализованы одним конечным автоматом с полем
 * variant. Тонкие обёртки — iso9141.h и iso14230.h.
 *
 * Ключевые особенности реализации:
 *  - половинный дуплекс: собственные переданные байты возвращаются эхом и
 *    подавляются (счётчик ожидаемого эха + таймаут);
 *  - медленная инициализация 5 бод битбэнгом по линиям K/L (бит = 200 мс);
 *  - быстрая инициализация (Wake-up Pattern TiniL/Twup) + StartCommunication;
 *  - разбор входящего потока на сообщения: по полю длины (ISO 14230) либо по
 *    межбайтовой паузе P1max (ISO 9141);
 *  - контрольная сумма (сумма байт по модулю 256), которую можно отключить
 *    флагом ISO9141_NO_CHECKSUM;
 *  - выдержка P3min перед следующим запросом и P4 между байтами запроса.
 *
 * Время подаётся снаружи (now_us), обмен с железом идёт через колбэки, что
 * позволяет полностью проверить автомат на хосте (tests/test_kline.c).
 */
#ifndef VCI_PROTO_KLINE_H
#define VCI_PROTO_KLINE_H

#include "proto/kline_timing.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VCI_KLINE_MAX_MSG
#define VCI_KLINE_MAX_MSG 260u
#endif

typedef enum {
    KLINE_VARIANT_ISO9141 = 0,
    KLINE_VARIANT_ISO14230 = 1,
} kline_variant_t;

typedef struct {
    kline_variant_t variant;
    uint32_t baud;     /* обычно 10400 */
    uint8_t data_bits; /* 8 */
    uint8_t parity;    /* J2534_PARITY_* */
    bool no_checksum;  /* флаг CONNECT ISO9141_NO_CHECKSUM */
    bool k_line_only;  /* не использовать линию L при 5-бод init */
    kline_timing_t timing;
} kline_cfg_t;

typedef struct {
    /* Передать байт в UART. Возвращает 0 при успехе. */
    int (*write_byte)(void *user, uint8_t b);
    /* Прямое управление уровнями линий (битбэнг 5-бод init и Wake-up Pattern).
     * Значение true = рецессивный (высокий) уровень. */
    void (*set_lines)(void *user, bool k_high, bool l_high);
    /* Переключить UART между битбэнгом и нормальным режимом. */
    void (*set_uart_enabled)(void *user, bool enabled);
    void (*set_baud)(void *user, uint32_t baud, uint8_t data_bits, uint8_t parity);
    void (*flush_rx)(void *user);
    void *user;
} kline_io_t;

typedef struct {
    void (*on_rx_msg)(void *user, const uint8_t *data, uint32_t len, uint32_t rx_status);
    void (*on_tx_done)(void *user, j2534_status_t status);
    /* Итог инициализации; keybytes — принятые ключевые байты (0..2 шт.). */
    void (*on_init_done)(void *user, j2534_status_t status, const uint8_t *keybytes,
                         uint32_t keybyte_count);
    void *user;
} kline_ops_t;

typedef enum {
    KLINE_ST_IDLE = 0,        /* канал открыт, инициализация не выполнена */
    KLINE_ST_READY,           /* инициализация пройдена, обмен возможен */
    KLINE_ST_TX,              /* передаём байты запроса */
    KLINE_ST_RX,              /* собираем ответ */
    KLINE_ST_INIT_5B_W5,      /* ждём тишины W5 перед адресным байтом */
    KLINE_ST_INIT_5B_BITS,    /* битбэнг адресного байта на 5 бод */
    KLINE_ST_INIT_5B_SYNC,    /* ждём 0x55 (W1) */
    KLINE_ST_INIT_5B_KB1,     /* ждём KB1 (W2) */
    KLINE_ST_INIT_5B_KB2,     /* ждём KB2 (W3) */
    KLINE_ST_INIT_5B_W4,      /* выдерживаем W4 перед отправкой ~KB2 */
    KLINE_ST_INIT_5B_INVADDR, /* ждём инвертированный адрес от ECU */
    KLINE_ST_INIT_FAST_IDLE,  /* выдерживаем Tidle */
    KLINE_ST_INIT_FAST_LOW,   /* низкий уровень TiniL */
    KLINE_ST_INIT_FAST_HIGH,  /* высокий уровень до Twup */
} kline_state_t;

/* Измеренные характеристики линии — сырьё для анализатора. */
typedef struct {
    uint32_t msgs_rx;
    uint32_t msgs_tx;
    uint32_t bytes_rx;
    uint32_t bytes_tx;
    uint32_t checksum_errors;
    uint32_t init_attempts;
    uint32_t init_failures;

    /* Реально измеренные тайминги последнего обмена, микросекунды. */
    uint32_t last_p2_us;      /* конец запроса -> первый байт ответа */
    uint32_t last_p3_us;      /* конец ответа -> начало следующего запроса */
    uint32_t last_p1_max_us;  /* наибольшая межбайтовая пауза в ответе */
    uint32_t last_p4_us;      /* межбайтовая пауза в нашем запросе */
    uint32_t last_w1_us;      /* адресный байт -> 0x55 */
    uint32_t last_w2_us;      /* 0x55 -> KB1 */
    uint32_t last_w3_us;      /* KB1 -> KB2 */
    uint32_t last_w4_us;      /* KB2 -> ~KB2 */

    /* Длительность байта 0x55, измеренная захватом таймера (если доступно).
     * По ней вычисляется фактическая скорость линии. */
    uint32_t sync_byte_us;
    uint32_t detected_baud;

    uint8_t keybytes[2];
    uint8_t keybyte_count;
} kline_stats_t;

typedef struct {
    kline_cfg_t cfg;
    kline_io_t io;
    kline_ops_t ops;
    kline_state_t state;

    /* Передача */
    uint8_t tx_buf[VCI_KLINE_MAX_MSG];
    uint32_t tx_len;
    uint32_t tx_pos;
    vci_time_us_t tx_next_byte_at;
    vci_time_us_t tx_last_byte_us;
    vci_time_us_t tx_end_us; /* когда ушёл последний байт запроса */
    uint32_t echo_pending;   /* сколько байт эха ещё ожидаем */
    vci_time_us_t echo_deadline;

    /* Приём */
    uint8_t rx_buf[VCI_KLINE_MAX_MSG];
    uint32_t rx_len;
    vci_time_us_t rx_last_byte_us;
    vci_time_us_t rx_first_byte_us;
    uint32_t rx_expected_len; /* 0 = длина неизвестна, режем по паузе */

    /* Инициализация */
    uint8_t init_addr;
    uint8_t init_bit_index; /* 0 = старт-бит, 1..8 данные, 9 = стоп-бит */
    vci_time_us_t next_event_at;
    vci_time_us_t init_phase_start_us;
    uint8_t init_keybytes[2];
    uint8_t init_keybyte_count;
    uint8_t fast_init_msg[VCI_KLINE_MAX_MSG];
    uint32_t fast_init_len;

    /* Соблюдение P3min */
    vci_time_us_t last_rx_end_us;

    kline_stats_t stats;
} kline_ctx_t;

void kline_cfg_defaults(kline_cfg_t *cfg, kline_variant_t variant);

void kline_init(kline_ctx_t *ctx, const kline_cfg_t *cfg, const kline_io_t *io,
                const kline_ops_t *ops);

/* Применяет новую конфигурацию (SET_CONFIG) без сброса статистики. */
void kline_apply_cfg(kline_ctx_t *ctx, const kline_cfg_t *cfg);

/* Медленная инициализация 5 бод адресным байтом addr (0x33 для ISO 9141-2). */
j2534_status_t kline_start_five_baud_init(kline_ctx_t *ctx, uint8_t addr, vci_time_us_t now_us);

/* Быстрая инициализация: Wake-up Pattern + переданное сообщение
 * StartCommunication (обычно C1 33 F1 81 + CS). */
j2534_status_t kline_start_fast_init(kline_ctx_t *ctx, const uint8_t *msg, uint32_t len,
                                     vci_time_us_t now_us);

/* Ставит сообщение в передачу. Контрольная сумма добавляется автоматически,
 * если не выставлен no_checksum. */
j2534_status_t kline_send(kline_ctx_t *ctx, const uint8_t *data, uint32_t len,
                          vci_time_us_t now_us);

/* Принятый из UART байт. */
void kline_on_rx_byte(kline_ctx_t *ctx, uint8_t b, vci_time_us_t now_us);

/* Периодическая обработка: выдержка пауз, таймауты, шаги инициализации. */
void kline_poll(kline_ctx_t *ctx, vci_time_us_t now_us);

/* Сообщить измеренную аппаратно длительность байта синхронизации 0x55
 * (10 бит). Из неё вычисляется фактическая скорость линии. */
void kline_report_sync_byte_us(kline_ctx_t *ctx, uint32_t duration_us);

bool kline_busy(const kline_ctx_t *ctx);

/* Контрольная сумма KWP/ISO9141: сумма байт по модулю 256. */
uint8_t kline_checksum(const uint8_t *data, uint32_t len);

/* Длина сообщения ISO 14230 по заголовку. Возвращает 0, если по имеющимся
 * байтам длину определить пока нельзя. */
uint32_t kline_iso14230_expected_len(const uint8_t *data, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_KLINE_H */
