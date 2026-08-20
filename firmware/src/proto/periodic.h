/*
 * periodic.h — очередь периодической передачи (PassThruStartPeriodicMsg).
 *
 * Дилерское ПО обычно держит tester-present (KWP 0x3E, UDS 0x3E, либо
 * специфичный CAN-кадр) в фоне, пока канал открыт. J2534-1 требует не
 * менее 10 одновременных периодических сообщений на канал; здесь —
 * VCI_MAX_PERIODIC_PER_CHANNEL (16, см. core/vci_types.h).
 *
 * Модуль сам не передаёт кадры: periodic_poll() возвращает индекс слота,
 * готового к отправке, а вызывающий код (task_protocol) решает, через какой
 * протокольный стек его отправить, и вызывает periodic_mark_sent().
 * Это разделение позволяет тестировать очередь на хосте без стеков CAN/K-line.
 */
#ifndef VCI_PROTO_PERIODIC_H
#define VCI_PROTO_PERIODIC_H

#include "core/j2534_defs.h"
#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Максимальный размер данных периодического сообщения. J2534 не ограничивает
 * его отдельно от PASSTHRU_MSG, но на практике tester-present и подобные
 * кадры укладываются в несколько десятков байт; ограничиваем ради ОЗУ. */
#ifndef VCI_PERIODIC_MAX_DATA
#define VCI_PERIODIC_MAX_DATA 64u
#endif

typedef struct {
    bool used;
    uint32_t id; /* идентификатор, отдаваемый хосту */
    uint32_t period_ms;
    vci_time_us_t next_due_us;

    uint8_t data[VCI_PERIODIC_MAX_DATA];
    uint32_t data_len;
    uint32_t tx_flags;

    uint32_t sent_count; /* статистика для анализатора/диагностики */
    vci_time_us_t last_sent_us;
} periodic_slot_t;

typedef struct {
    periodic_slot_t items[VCI_MAX_PERIODIC_PER_CHANNEL];
    uint32_t next_id;
} periodic_queue_t;

void periodic_queue_init(periodic_queue_t *q);

/* Добавляет периодическое сообщение. period_ms задаётся в миллисекундах
 * (как в J2534, минимум 5 мс — PassThruStartPeriodicMsg). Первая отправка
 * планируется через один период от now_us (не немедленно), как это делает
 * большинство J2534-адаптеров. */
j2534_status_t periodic_add(periodic_queue_t *q, const uint8_t *data, uint32_t data_len,
                            uint32_t tx_flags, uint32_t period_ms, vci_time_us_t now_us,
                            uint32_t *out_id);

j2534_status_t periodic_remove(periodic_queue_t *q, uint32_t id);
void periodic_clear(periodic_queue_t *q);
uint32_t periodic_count(const periodic_queue_t *q);

/* Возвращает указатель на очередной готовый к отправке слот либо NULL, если
 * ни один срок ещё не подошёл. Слот НЕ помечается отправленным автоматически —
 * это делает periodic_mark_sent() после реальной передачи в шину. */
periodic_slot_t *periodic_poll(periodic_queue_t *q, vci_time_us_t now_us);

void periodic_mark_sent(periodic_slot_t *slot, vci_time_us_t now_us);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_PERIODIC_H */
