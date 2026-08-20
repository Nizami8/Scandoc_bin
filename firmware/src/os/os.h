/*
 * os.h — тонкий слой абстракции ядра ОС.
 *
 * Весь код прошивки обращается только к этому API, поэтому ядро можно
 * заменить, не трогая прикладные модули. Доступны три порта:
 *
 *   OS_PORT_FREERTOS  — FreeRTOS (подтягивается через CMake FetchContent
 *                       либо `make deps`, в репозиторий не вендорится);
 *   OS_PORT_BAREMETAL — собственный кооперативный round-robin планировщик
 *                       (os_baremetal.c), не требует внешних зависимостей;
 *   OS_PORT_HOST      — POSIX-порт для юнит-тестов на x86 Linux.
 *
 * Порт выбирается макросом на этапе компиляции; по умолчанию BAREMETAL,
 * чтобы дерево собиралось без сети.
 */
#ifndef VCI_OS_OS_H
#define VCI_OS_OS_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(OS_PORT_FREERTOS) && !defined(OS_PORT_BAREMETAL) && !defined(OS_PORT_HOST)
#define OS_PORT_BAREMETAL 1
#endif

#define OS_WAIT_FOREVER 0xFFFFFFFFu
#define OS_NO_WAIT 0u

typedef enum {
    OS_OK = 0,
    OS_ERR_PARAM = -1,
    OS_ERR_NOMEM = -2,
    OS_ERR_TIMEOUT = -3,
    OS_ERR_RESOURCE = -4,
} os_status_t;

/* Приоритеты задач. Численно больше = важнее (как в CMSIS-RTOS v2).
 * Полная таблица задач — docs/firmware/tasks.md. */
typedef enum {
    OS_PRIO_IDLE = 0,
    OS_PRIO_LOW = 8,
    OS_PRIO_NORMAL = 16,
    OS_PRIO_ABOVE_NORMAL = 24,
    OS_PRIO_HIGH = 32,
    OS_PRIO_REALTIME = 40,
} os_priority_t;

typedef struct os_task os_task_t;
typedef struct os_queue os_queue_t;
typedef struct os_mutex os_mutex_t;
typedef struct os_sem os_sem_t;
typedef struct os_timer os_timer_t;

typedef void (*os_task_fn)(void *arg);
typedef void (*os_timer_fn)(void *arg);

/* --------------------------------------------------------------------------
 * Жизненный цикл ядра
 * ------------------------------------------------------------------------ */
os_status_t os_init(void);

/* Запускает планировщик. Для FREERTOS/BAREMETAL не возвращает управление. */
void os_start(void);

/* --------------------------------------------------------------------------
 * Задачи
 * ------------------------------------------------------------------------ */
typedef struct {
    const char *name;
    os_task_fn fn;
    void *arg;
    uint32_t stack_words; /* размер стека в словах (4 байта) */
    os_priority_t priority;
} os_task_cfg_t;

os_task_t *os_task_create(const os_task_cfg_t *cfg);
void os_task_yield(void);
void os_task_sleep_ms(uint32_t ms);
void os_task_sleep_us(uint32_t us);
const char *os_task_name(const os_task_t *t);

/* Наименьший зафиксированный остаток стека в словах; 0 если порт не умеет. */
uint32_t os_task_stack_watermark(const os_task_t *t);

/* --------------------------------------------------------------------------
 * Очереди (копирующие, фиксированный размер элемента)
 * ------------------------------------------------------------------------ */
os_queue_t *os_queue_create(uint32_t item_size, uint32_t capacity);
os_status_t os_queue_put(os_queue_t *q, const void *item, uint32_t timeout_ms);
os_status_t os_queue_get(os_queue_t *q, void *item, uint32_t timeout_ms);

/* Варианты для вызова из обработчика прерывания. */
os_status_t os_queue_put_isr(os_queue_t *q, const void *item);
os_status_t os_queue_get_isr(os_queue_t *q, void *item);

uint32_t os_queue_count(const os_queue_t *q);
void os_queue_reset(os_queue_t *q);

/* --------------------------------------------------------------------------
 * Мьютексы и семафоры
 * ------------------------------------------------------------------------ */
os_mutex_t *os_mutex_create(void);
os_status_t os_mutex_lock(os_mutex_t *m, uint32_t timeout_ms);
os_status_t os_mutex_unlock(os_mutex_t *m);

os_sem_t *os_sem_create(uint32_t max_count, uint32_t initial_count);
os_status_t os_sem_wait(os_sem_t *s, uint32_t timeout_ms);
os_status_t os_sem_post(os_sem_t *s);
os_status_t os_sem_post_isr(os_sem_t *s);

/* --------------------------------------------------------------------------
 * Программные таймеры
 * ------------------------------------------------------------------------ */
os_timer_t *os_timer_create(const char *name, os_timer_fn fn, void *arg, bool periodic);
os_status_t os_timer_start(os_timer_t *t, uint32_t period_ms);
os_status_t os_timer_stop(os_timer_t *t);

/* --------------------------------------------------------------------------
 * Часы
 * ------------------------------------------------------------------------ */

/* Микросекундные монотонные часы (64 бита). Основа всех меток времени в
 * журнале и в поле timestamp_us сообщений J2534. */
vci_time_us_t os_time_us(void);
uint32_t os_time_ms(void);

/* Активное ожидание без переключения контекста (для драйверов K-line). */
void os_delay_us_busy(uint32_t us);

/* --------------------------------------------------------------------------
 * Критические секции
 * ------------------------------------------------------------------------ */
void os_critical_enter(void);
void os_critical_exit(void);

/* true, если код исполняется в контексте прерывания. */
bool os_in_isr(void);

/* --------------------------------------------------------------------------
 * Крючки, реализуемые портом времени (см. mcu/systick.c и tests/host_time.c)
 * ------------------------------------------------------------------------ */

/* Порт обязан предоставить эту функцию: источник микросекунд.
 * На цели — TIM2 в режиме 1 МГц + счётчик переполнений, на хосте —
 * CLOCK_MONOTONIC или управляемое тестом виртуальное время. */
vci_time_us_t os_port_time_us(void);

#ifdef __cplusplus
}
#endif

#endif /* VCI_OS_OS_H */
