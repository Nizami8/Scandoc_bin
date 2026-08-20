/*
 * analyzer.h — статистический анализатор параметров связи на устройстве.
 *
 * Задача модуля — не мешая обмену, накапливать статистику, по которой
 * позже (см. docs/firmware/parameter_derivation.md) можно написать своё
 * диагностическое ПО без документации на протокол дилера:
 *   - реальный битрейт шины (из can_raw/kline, см. analyzer_feed_*);
 *   - параметры ISO-TP flow control (BS/STmin), которые реально использует
 *     ECU (не то, что запрошено, а то, что пришло в FC);
 *   - тайминги запрос-ответ (min/avg/max + гистограмма);
 *   - период tester-present (0x3E) от дилерского ПО;
 *   - карта встреченных CAN ID со счётчиками кадров;
 *   - карта встреченных UDS/KWP SID (+ DID, если распознан) со счётчиками
 *     положительных/отрицательных ответов и разбивкой по коду NRC.
 *
 * Модуль не привязан к конкретному протоколу: вызывающий код (task_protocol)
 * подаёт на вход уже собранные сообщения (после ISO-TP/K-line reassembly)
 * и сырые кадры шины — это позволяет использовать один анализатор для CAN,
 * K-line и (в будущем) J1850 и проверять его тестами на хосте без стеков.
 */
#ifndef VCI_DIAG_ANALYZER_H
#define VCI_DIAG_ANALYZER_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef ANALYZER_MAX_CAN_IDS
#define ANALYZER_MAX_CAN_IDS 64u
#endif
#ifndef ANALYZER_MAX_SID_ENTRIES
#define ANALYZER_MAX_SID_ENTRIES 32u
#endif
#define ANALYZER_LATENCY_BUCKETS 16u
/* Границы гистограммы латентности, мс (последний бакет — «и более»). */
#define ANALYZER_LATENCY_BUCKET0_MS 5u

/* Известные коды NRC (ISO 14229-1 / ISO 14230-3), под которые заведены
 * отдельные счётчики; всё остальное попадает в NRC_OTHER_INDEX. */
typedef enum {
    NRC_GENERAL_REJECT = 0x10,
    NRC_SERVICE_NOT_SUPPORTED = 0x11,
    NRC_SUBFUNCTION_NOT_SUPPORTED = 0x12,
    NRC_INCORRECT_LENGTH = 0x13,
    NRC_CONDITIONS_NOT_CORRECT = 0x22,
    NRC_REQUEST_SEQUENCE_ERROR = 0x24,
    NRC_REQUEST_OUT_OF_RANGE = 0x31,
    NRC_SECURITY_ACCESS_DENIED = 0x33,
    NRC_INVALID_KEY = 0x35,
    NRC_EXCEED_ATTEMPTS = 0x36,
    NRC_TIME_DELAY_NOT_EXPIRED = 0x37,
    NRC_RESPONSE_PENDING = 0x78,
    NRC_SUBFUNCTION_NOT_SUPPORTED_ACTIVE_SESSION = 0x7E,
    NRC_SERVICE_NOT_SUPPORTED_ACTIVE_SESSION = 0x7F,
} analyzer_known_nrc_t;

#define ANALYZER_NRC_TABLE_SIZE 14u /* число известных кодов выше */
#define ANALYZER_NRC_OTHER_INDEX (ANALYZER_NRC_TABLE_SIZE)
#define ANALYZER_NRC_SLOTS (ANALYZER_NRC_TABLE_SIZE + 1u)

typedef struct {
    uint32_t can_id;
    bool extended;
    uint32_t frame_count;
    vci_time_us_t last_seen_us;
} analyzer_can_id_entry_t;

typedef struct {
    uint8_t sid;         /* байт запроса (Service ID) */
    bool has_did;
    uint16_t did;         /* DID/PID, если распознан (ReadDataByIdentifier и т.п.) */
    uint32_t pos_count;
    uint32_t neg_count;
    uint32_t nrc_counts[ANALYZER_NRC_SLOTS];
} analyzer_sid_entry_t;

typedef struct {
    uint32_t min_us;
    uint32_t max_us;
    uint64_t sum_us;
    uint32_t count;
    uint32_t histogram[ANALYZER_LATENCY_BUCKETS];
} analyzer_latency_t;

typedef struct {
    /* Битрейт/К-линия — заполняется analyzer_feed_*() из статистики
     * соответствующего протокольного стека. */
    uint32_t detected_bus_baud;
    uint32_t detected_isotp_bs;
    uint32_t detected_isotp_stmin_us;
    bool isotp_fc_seen;

    analyzer_latency_t latency;

    /* Tester-present: интервал между запросами с SID 0x3E. */
    bool tester_present_seen;
    vci_time_us_t last_tester_present_us;
    uint32_t tester_present_period_ms;

    /* Ожидание ответа на последний запрос (для латентности). */
    bool request_pending;
    vci_time_us_t request_sent_us;
    uint8_t request_sid;

    analyzer_can_id_entry_t can_ids[ANALYZER_MAX_CAN_IDS];
    uint32_t can_id_count;

    analyzer_sid_entry_t sids[ANALYZER_MAX_SID_ENTRIES];
    uint32_t sid_count;

    uint32_t frames_total;
    uint32_t requests_total;
    uint32_t responses_total;
    uint32_t can_id_table_overflow; /* сколько уникальных ID не поместилось */
    uint32_t sid_table_overflow;
} analyzer_channel_t;

void analyzer_init(analyzer_channel_t *ch);
void analyzer_reset_stats(analyzer_channel_t *ch);

/* --------------------------------------------------------------------------
 * Приём сырых кадров шины (для карты CAN ID). Вызывать на каждый кадр,
 * независимо от того, прошёл ли он фильтры J2534.
 * ------------------------------------------------------------------------ */
void analyzer_on_can_frame(analyzer_channel_t *ch, uint32_t can_id, bool extended,
                           vci_time_us_t now_us);

/* --------------------------------------------------------------------------
 * Приём собранных прикладных сообщений (после ISO-TP/K-line reassembly).
 * is_request == true — сообщение от тестера (хоста) на шину;
 * is_request == false — ответ ECU.
 * Внутри разбирается SID/NRC для UDS (ISO 14229) и KWP2000 (ISO 14230-3),
 * которые совпадают по общей структуре позитивного/негативного ответа.
 * ------------------------------------------------------------------------ */
void analyzer_on_message(analyzer_channel_t *ch, bool is_request, const uint8_t *data,
                         uint32_t len, vci_time_us_t now_us);

/* --------------------------------------------------------------------------
 * Периодическая подкачка производных параметров из протокольных стеков.
 * Сигнатуры принимают только простые типы, чтобы analyzer.h не тянул
 * заголовки can_raw.h/isotp.h/kline.h (используется из task_analyzer.c,
 * где эти структуры уже доступны).
 * ------------------------------------------------------------------------ */
void analyzer_feed_bus_baud(analyzer_channel_t *ch, uint32_t baud);
void analyzer_feed_isotp_fc(analyzer_channel_t *ch, bool fc_seen, uint32_t bs,
                           uint32_t stmin_us);

/* Снимок для события 0xE3 (ANALYZER_UPDATE) / ответа ANALYZER_QUERY.
 * out_cap — размер буфера out. Возвращает число записанных байт или 0.
 * Формат см. docs/firmware/vci_link_v1.md, docs/firmware/parameter_derivation.md. */
size_t analyzer_serialize(const analyzer_channel_t *ch, uint8_t channel_id, uint8_t *out,
                          size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* VCI_DIAG_ANALYZER_H */
