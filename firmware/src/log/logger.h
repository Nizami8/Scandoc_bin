/*
 * logger.h — бинарный журнал устройства (см. docs/firmware/log_format.md).
 *
 * Архитектура:
 *   источники событий (протокольные стеки, VCI-Link, анализатор)
 *        │  logger_log_frame() / logger_log_event()
 *        ▼
 *   SPSC-кольцо в ОЗУ (vci_ring_t из core/ring.h), пишет producer (задачи
 *   протокола/USB, могут быть и из ISR через *_isr-варианты)
 *        │  logger_drain() — читает один потребитель (task_logger)
 *        ▼
 *   несколько «стоков» (sinks): поток по USB CDC как событие 0xE1 (основной,
 *   всегда включён), кольцевой буфер во внешней SPI NOR flash MX25L3233F
 *   (storage/flash_log_ring.h — на плате StarLine Sigma V2 S204, см.
 *   bsp/board_sigma_v2_s204.h), опциональное зеркало в UART2 (НЕ мост на
 *   ESP8266 — на этой плате его нет; поле оставлено под произвольный
 *   отладочный UART-выход, по умолчанию выключено). Стоки независимы:
 *   task_logger вызывает нужные при каждой записи.
 *
 * Формат записи — TLV с фиксированным префиксом (см. logger_record_hdr_t):
 * это позволяет разбирать журнал даже частично побитым (после сбоя питания
 * во flash-кольце) — можно искать следующий валидный заголовок по CRC16.
 */
#ifndef VCI_LOG_LOGGER_H
#define VCI_LOG_LOGGER_H

#include "core/ring.h"
#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Типы записей журнала (поле type в заголовке). */
typedef enum {
    LOG_REC_BUS_FRAME = 1,   /* кадр на диагностической шине (CAN/K-line/J1850) */
    LOG_REC_HOST_MSG = 2,    /* сообщение VCI-Link между хостом и устройством */
    LOG_REC_TEXT = 3,        /* произвольная текстовая заметка/ошибка */
    LOG_REC_ANALYZER = 4,    /* снимок параметров анализатора */
    LOG_REC_FAULT = 5,       /* дамп краш-лога (см. diag/fault.h) */
    LOG_REC_TIME_SYNC = 6,   /* маркер синхронизации времени с хостом */
} log_record_type_t;

/* Флаги шины в заголовке записи (bus_flags). */
#define LOG_BUS_FLAG_ERROR 0x01u    /* ошибка контрольной суммы/CRC/формата */
#define LOG_BUS_FLAG_RETRANSMIT 0x02u
#define LOG_BUS_FLAG_EXTENDED_ID 0x04u /* 29-битный CAN ID */
#define LOG_BUS_FLAG_RTR 0x08u

/* Заголовок TLV-записи журнала (little-endian), фиксированный размер.
 * За заголовком следует payload_len байт полезной нагрузки и 2 байта CRC16
 * (CRC считается по заголовку без magic/crc и по payload — см. logger.c).
 *
 *   u8  magic          — 0xLu, признак начала записи для поиска при разборе
 *   u8  type           — log_record_type_t
 *   u8  channel_id      — номер логического канала (0..VCI_MAX_CHANNELS-1)
 *   u8  direction       — vci_direction_t
 *   u8  bus_flags       — LOG_BUS_FLAG_*
 *   u8  reserved
 *   u16 seq             — монотонный номер записи (перекрытие 16 бит — ок,
 *                         компаньон на хосте сверяет с 32-битным seq в потоке)
 *   u64 timestamp_us    — метка времени, 1 мкс, монотонные часы устройства
 *   u16 payload_len
 */
#define LOG_RECORD_MAGIC 0xB5u
#define LOG_RECORD_HDR_LEN 18u
#define LOG_RECORD_CRC_LEN 2u
#define LOG_RECORD_OVERHEAD (LOG_RECORD_HDR_LEN + LOG_RECORD_CRC_LEN)

#ifndef VCI_LOG_MAX_PAYLOAD
#define VCI_LOG_MAX_PAYLOAD 256u
#endif

typedef struct {
    uint8_t type;
    uint8_t channel_id;
    uint8_t direction;
    uint8_t bus_flags;
    uint16_t seq;
    vci_time_us_t timestamp_us;
    uint16_t payload_len;
} log_record_hdr_t;

/* Сериализует запись в out (>= payload_len + LOG_RECORD_OVERHEAD байт).
 * Возвращает длину или 0 при ошибке. */
size_t log_record_encode(uint8_t *out, size_t out_cap, const log_record_hdr_t *hdr,
                         const void *payload);

/* Пытается разобрать одну запись из буфера. Возвращает число потреблённых
 * байт (== hdr.payload_len + overhead) при успехе, либо 0, если данных
 * недостаточно или запись повреждена (crc/magic не совпали — тогда следует
 * попробовать со смещения +1, что и делает log_reader_resync()). */
size_t log_record_decode(const uint8_t *in, size_t in_len, log_record_hdr_t *out_hdr,
                         const uint8_t **out_payload);

/* --------------------------------------------------------------------------
 * SPSC-логгер: один producer (может быть несколько источников, но каждый
 * вызывает logger_log_* из своего контекста, запись в кольцо атомарна на
 * уровне продвижения индекса — см. core/ring.h) и один consumer (task_logger).
 * ------------------------------------------------------------------------ */

typedef struct {
    void (*usb_cdc_write)(void *user, const uint8_t *data, size_t len); /* событие 0xE1 */
    /* Опциональный отладочный UART-мост. На плате Sigma V2 S204 НЕ
     * подключён (ESP8266 в её архитектуре нет, см. bsp/board_sigma_v2_s204.h) —
     * поле оставлено на будущее (например, другой сервисный UART-выход). */
    void (*uart_bridge_write)(void *user, const uint8_t *data, size_t len);
    /* Кольцо во внешней SPI NOR flash MX25L3233F, см. storage/flash_log_ring.h. */
    void (*flash_write)(void *user, const uint8_t *data, size_t len);
    void *user;
} logger_sinks_t;

typedef struct {
    vci_ring_t ring;
    uint8_t *storage;
    uint32_t storage_cap;

    uint16_t next_seq;
    logger_sinks_t sinks;

    /* Статистика. */
    uint32_t records_written;
    uint32_t records_dropped; /* кольцо переполнено */
    uint32_t records_drained;
    uint32_t decode_errors;   /* при попытке ретрансляции — CRC не сошёлся */

    bool sink_usb_enabled;
    bool sink_uart_enabled;
    bool sink_flash_enabled;
} logger_t;

/* storage/storage_cap — буфер кольца (степень двойки, например 8 КиБ). */
bool logger_init(logger_t *lg, uint8_t *storage, uint32_t storage_cap,
                 const logger_sinks_t *sinks);

void logger_set_sink_enabled(logger_t *lg, bool usb, bool uart, bool flash);

/* Кладёт запись в кольцо. Может вызываться из задачи или ISR (без разницы —
 * ring.h спроектирован под один producer суммарно; при нескольких
 * источниках вызывающий код обязан сериализовать вызовы, например мьютексом
 * задачи-обёртки в task_logger.c). Возвращает false при переполнении. */
bool logger_log(logger_t *lg, uint8_t type, uint8_t channel_id, uint8_t direction,
                uint8_t bus_flags, vci_time_us_t timestamp_us, const void *payload,
                uint16_t payload_len);

/* Удобные обёртки. */
bool logger_log_bus_frame(logger_t *lg, uint8_t channel_id, uint8_t direction,
                          uint8_t bus_flags, vci_time_us_t timestamp_us, const void *data,
                          uint16_t len);
bool logger_log_text(logger_t *lg, vci_time_us_t timestamp_us, const char *text);

/* Читает одну запись из кольца и раздаёт её включённым стокам. Возвращает
 * true, если запись была (и обработана), false — кольцо пусто. */
bool logger_drain_one(logger_t *lg);

/* Осушает кольцо целиком (до max_records или до опустошения). Возвращает
 * число обработанных записей. */
uint32_t logger_drain(logger_t *lg, uint32_t max_records);

uint32_t logger_pending_bytes(const logger_t *lg);

#ifdef __cplusplus
}
#endif

#endif /* VCI_LOG_LOGGER_H */
