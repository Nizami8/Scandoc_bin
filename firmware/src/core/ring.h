/*
 * ring.h — байтовый кольцевой буфер SPSC (один писатель, один читатель),
 * работающий без блокировок.
 *
 * Корректность держится на трёх свойствах:
 *  1) head пишет только продюсер, tail — только консьюмер;
 *  2) индексы 32-битные и выровнены, значит их чтение/запись на Cortex-M3
 *     атомарны на уровне шины;
 *  3) барьеры памяти (vci_ring_barrier) не дают компилятору/ядру переставить
 *     запись данных и последующее обновление индекса.
 *
 * Ёмкость обязана быть степенью двойки — маскирование дешевле деления.
 */
#ifndef VCI_CORE_RING_H
#define VCI_CORE_RING_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)
#define vci_ring_barrier() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#else
#define vci_ring_barrier() do { } while (0)
#endif

typedef struct {
    uint8_t *buf;
    uint32_t capacity; /* степень двойки */
    uint32_t mask;
    volatile uint32_t head; /* индекс записи, монотонно растёт */
    volatile uint32_t tail; /* индекс чтения, монотонно растёт */
    volatile uint32_t drops; /* счётчик отброшенных байт/записей */
} vci_ring_t;

/* Инициализация. capacity должна быть степенью двойки, иначе вернёт false. */
bool vci_ring_init(vci_ring_t *r, uint8_t *storage, uint32_t capacity);

void vci_ring_reset(vci_ring_t *r);

static inline uint32_t vci_ring_used(const vci_ring_t *r)
{
    return r->head - r->tail;
}

static inline uint32_t vci_ring_free(const vci_ring_t *r)
{
    return r->capacity - (r->head - r->tail);
}

static inline bool vci_ring_empty(const vci_ring_t *r)
{
    return r->head == r->tail;
}

/* Пишет len байт целиком либо ничего (атомарно с точки зрения читателя).
 * При нехватке места увеличивает drops и возвращает false. */
bool vci_ring_write(vci_ring_t *r, const void *data, uint32_t len);

/* Читает до len байт. Возвращает фактически прочитанное количество. */
uint32_t vci_ring_read(vci_ring_t *r, void *dst, uint32_t len);

/* Читает, не сдвигая tail (используется для «подсмотреть заголовок записи»). */
uint32_t vci_ring_peek(const vci_ring_t *r, void *dst, uint32_t len);

/* Отбрасывает len байт из головы очереди чтения. */
uint32_t vci_ring_skip(vci_ring_t *r, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* VCI_CORE_RING_H */
