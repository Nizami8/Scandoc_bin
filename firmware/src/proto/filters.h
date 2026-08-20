/*
 * filters.h — фильтры сообщений J2534 (PASS / BLOCK / FLOW_CONTROL).
 *
 * Правила отбора соответствуют SAE J2534-1:
 *  - фильтр задаётся тройкой mask / pattern / flow_control (последний нужен
 *    только для FLOW_CONTROL);
 *  - сообщение совпадает, если для каждого байта i маски
 *    (msg[i] & mask[i]) == (pattern[i] & mask[i]);
 *  - сообщение короче маски не совпадает;
 *  - если на канале не заведено ни одного PASS/FLOW_CONTROL фильтра, наверх
 *    не отдаётся ничего (кроме каналов, где включён «сырой» режим);
 *  - BLOCK имеет приоритет над PASS.
 *
 * Модуль полностью переносимый и покрыт тестами tests/test_filters.c.
 */
#ifndef VCI_PROTO_FILTERS_H
#define VCI_PROTO_FILTERS_H

#include "core/j2534_defs.h"
#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Максимальная длина маски/шаблона. Для CAN достаточно 5 байт (4 байта ID +
 * байт расширенной адресации), для K-line дилерский софт использует до 12. */
#define VCI_FILTER_MAX_LEN 12u

typedef struct {
    bool used;
    uint32_t id; /* идентификатор, выдаваемый хосту (1..N) */
    j2534_filter_type_t type;
    uint32_t tx_flags; /* флаги из FLOW_CONTROL-сообщения (29 бит, padding) */

    uint8_t mask[VCI_FILTER_MAX_LEN];
    uint8_t mask_len;
    uint8_t pattern[VCI_FILTER_MAX_LEN];
    uint8_t pattern_len;
    uint8_t flow_control[VCI_FILTER_MAX_LEN];
    uint8_t flow_control_len;

    uint32_t hits; /* статистика для анализатора */
} vci_filter_t;

typedef struct {
    vci_filter_t items[VCI_MAX_FILTERS_PER_CHANNEL];
    uint32_t next_id;
} vci_filter_set_t;

typedef enum {
    VCI_FILTER_RESULT_NO_MATCH = 0, /* ни один фильтр не подошёл -> отбросить */
    VCI_FILTER_RESULT_PASS = 1,
    VCI_FILTER_RESULT_BLOCK = 2,
    VCI_FILTER_RESULT_FLOW_CONTROL = 3,
} vci_filter_result_t;

void vci_filter_set_init(vci_filter_set_t *set);

/* Добавляет фильтр. Возвращает код J2534 и пишет назначенный id.
 * flow_control обязателен и допустим только для типа FLOW_CONTROL. */
j2534_status_t vci_filter_add(vci_filter_set_t *set, j2534_filter_type_t type,
                              uint32_t tx_flags, const uint8_t *mask, uint8_t mask_len,
                              const uint8_t *pattern, uint8_t pattern_len,
                              const uint8_t *flow_control, uint8_t flow_control_len,
                              uint32_t *out_id);

j2534_status_t vci_filter_remove(vci_filter_set_t *set, uint32_t id);
void vci_filter_clear(vci_filter_set_t *set);
uint32_t vci_filter_count(const vci_filter_set_t *set);

/* Проверяет сообщение. Если найден FLOW_CONTROL-фильтр, в *out_filter
 * возвращается указатель на него (нужен, чтобы узнать ID для отправки FC). */
vci_filter_result_t vci_filter_match(vci_filter_set_t *set, const uint8_t *data, uint32_t len,
                                     const vci_filter_t **out_filter);

/* Ищет FLOW_CONTROL-фильтр, чей flow_control совпадает с началом data.
 * Используется при передаче: по адресу назначения находим, какой ID ждать
 * в ответ и какие флаги применять. */
const vci_filter_t *vci_filter_find_flow_control_for_tx(const vci_filter_set_t *set,
                                                        const uint8_t *data, uint32_t len);

/* Совпадение одного набора mask/pattern с данными (экспортировано для тестов). */
bool vci_filter_bytes_match(const uint8_t *mask, uint8_t mask_len, const uint8_t *pattern,
                            const uint8_t *data, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_FILTERS_H */
