/*
 * os_baremetal.c — собственный кооперативный round-robin планировщик.
 *
 * Порт по умолчанию: не требует внешних зависимостей, поэтому дерево
 * собирается и тестируется без сети и без FreeRTOS.
 *
 * Модель исполнения:
 *  - задача отдаёт управление явно (os_task_yield / os_task_sleep_* / любая
 *    блокирующая операция синхронизации), вытеснения по тику нет;
 *  - переключение всегда идёт через контекст планировщика: задача -> sched,
 *    sched выбирает следующую готовую задачу -> задача;
 *  - выбирается готовая задача с наибольшим приоритетом, среди равных —
 *    по кругу от текущей позиции (round-robin);
 *  - когда готовых задач нет, планировщик крутит холостой цикл, обслуживая
 *    программные таймеры и сторожевой таймер.
 *
 * Ограничение порта: задача, не отдающая управление, блокирует систему.
 * Для жёстких таймингов (K-line, J1850) используйте прерывания/таймеры MCU,
 * а не задачи; либо соберите прошивку с OS_PORT_FREERTOS.
 */
#include "os/os.h"

#if defined(OS_PORT_BAREMETAL)

#include <string.h>

#include "os/os_ctx.h"

#ifndef OS_MAX_TASKS
#define OS_MAX_TASKS 12u
#endif
#ifndef OS_MAX_QUEUES
#define OS_MAX_QUEUES 16u
#endif
#ifndef OS_MAX_MUTEXES
#define OS_MAX_MUTEXES 16u
#endif
#ifndef OS_MAX_SEMS
#define OS_MAX_SEMS 16u
#endif
#ifndef OS_MAX_TIMERS
#define OS_MAX_TIMERS 8u
#endif
#ifndef OS_ARENA_BYTES
#define OS_ARENA_BYTES 24576u
#endif

/* Запас стека задачи на вложенные прерывания: в этом порту ISR исполняются
 * на стеке текущей задачи. */
#define VCI_ISR_STACK_HEADROOM_WORDS 64u

#define OS_STACK_FILL 0xA5A5A5A5u

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_SLEEPING,
    TASK_DONE,
} task_state_t;

struct os_task {
    os_ctx_t ctx;
    const char *name;
    os_task_fn fn;
    void *arg;
    uint32_t *stack;
    uint32_t stack_words;
    os_priority_t priority;
    task_state_t state;
    vci_time_us_t wake_at_us;
};

struct os_queue {
    uint8_t *storage;
    uint32_t item_size;
    uint32_t capacity;
    uint32_t head;
    uint32_t tail;
    uint32_t count;
    bool used;
};

struct os_mutex {
    bool locked;
    bool used;
    os_task_t *owner;
};

struct os_sem {
    uint32_t count;
    uint32_t max_count;
    bool used;
};

struct os_timer {
    const char *name;
    os_timer_fn fn;
    void *arg;
    bool periodic;
    bool active;
    bool used;
    uint32_t period_ms;
    vci_time_us_t next_us;
};

static os_task_t g_tasks[OS_MAX_TASKS];
static os_queue_t g_queues[OS_MAX_QUEUES];
static os_mutex_t g_mutexes[OS_MAX_MUTEXES];
static os_sem_t g_sems[OS_MAX_SEMS];
static os_timer_t g_timers[OS_MAX_TIMERS];

static uint8_t g_arena[OS_ARENA_BYTES] __attribute__((aligned(8)));
static size_t g_arena_used;

static os_ctx_t g_sched_ctx;
static os_task_t *g_current;
static uint32_t g_next_index; /* позиция round-robin */
static bool g_running;
static uint32_t g_critical_nesting;

/* --------------------------------------------------------------------------
 * Служебное
 * ------------------------------------------------------------------------ */

static void *arena_alloc(size_t bytes)
{
    const size_t aligned = (bytes + 7u) & ~(size_t)7u;
    if (g_arena_used + aligned > sizeof(g_arena)) {
        return NULL;
    }
    void *p = &g_arena[g_arena_used];
    g_arena_used += aligned;
    return p;
}

static void timers_service(void)
{
    const vci_time_us_t now = os_time_us();
    for (uint32_t i = 0; i < OS_MAX_TIMERS; ++i) {
        os_timer_t *t = &g_timers[i];
        if (!t->used || !t->active) {
            continue;
        }
        if (now >= t->next_us) {
            if (t->periodic) {
                t->next_us = now + (vci_time_us_t)t->period_ms * 1000u;
            } else {
                t->active = false;
            }
            t->fn(t->arg);
        }
    }
}

/* Будит задачи, у которых истёк сон. */
static void wake_sleepers(void)
{
    const vci_time_us_t now = os_time_us();
    for (uint32_t i = 0; i < OS_MAX_TASKS; ++i) {
        if (g_tasks[i].state == TASK_SLEEPING && now >= g_tasks[i].wake_at_us) {
            g_tasks[i].state = TASK_READY;
        }
    }
}

static os_task_t *pick_next(void)
{
    os_task_t *best = NULL;
    uint32_t best_idx = 0u;
    int best_prio = -1;

    for (uint32_t k = 0; k < OS_MAX_TASKS; ++k) {
        const uint32_t i = (g_next_index + k) % OS_MAX_TASKS;
        os_task_t *t = &g_tasks[i];
        if (t->state != TASK_READY) {
            continue;
        }
        if ((int)t->priority > best_prio) {
            best_prio = (int)t->priority;
            best = t;
            best_idx = i;
        }
    }
    if (best != NULL) {
        g_next_index = (best_idx + 1u) % OS_MAX_TASKS;
    }
    return best;
}

/* Точка входа задачи из трамплина контекста. */
static void task_entry(void *arg)
{
    os_task_t *t = (os_task_t *)arg;
    t->fn(t->arg);
    t->state = TASK_DONE;
    for (;;) {
        os_task_yield();
    }
}

void os_ctx_task_exit(void)
{
    if (g_current != NULL) {
        g_current->state = TASK_DONE;
    }
    for (;;) {
        os_task_yield();
    }
}

/* --------------------------------------------------------------------------
 * Жизненный цикл
 * ------------------------------------------------------------------------ */

os_status_t os_init(void)
{
    memset(g_tasks, 0, sizeof(g_tasks));
    memset(g_queues, 0, sizeof(g_queues));
    memset(g_mutexes, 0, sizeof(g_mutexes));
    memset(g_sems, 0, sizeof(g_sems));
    memset(g_timers, 0, sizeof(g_timers));
    g_arena_used = 0u;
    g_current = NULL;
    g_next_index = 0u;
    g_running = false;
    g_critical_nesting = 0u;
    return OS_OK;
}

void os_start(void)
{
    os_ctx_init_current(&g_sched_ctx);
    g_running = true;

    for (;;) {
        wake_sleepers();
        timers_service();

        os_task_t *next = pick_next();
        if (next == NULL) {
            continue; /* холостой ход: все задачи спят или завершены */
        }
        g_current = next;
        os_ctx_switch(&g_sched_ctx, &next->ctx);
        g_current = NULL;
    }
}

/* --------------------------------------------------------------------------
 * Задачи
 * ------------------------------------------------------------------------ */

os_task_t *os_task_create(const os_task_cfg_t *cfg)
{
    if (cfg == NULL || cfg->fn == NULL || cfg->stack_words == 0u) {
        return NULL;
    }
    for (uint32_t i = 0; i < OS_MAX_TASKS; ++i) {
        os_task_t *t = &g_tasks[i];
        if (t->state != TASK_UNUSED) {
            continue;
        }
        const uint32_t words = cfg->stack_words + VCI_ISR_STACK_HEADROOM_WORDS;
        uint32_t *stack = (uint32_t *)arena_alloc((size_t)words * sizeof(uint32_t));
        if (stack == NULL) {
            return NULL;
        }
        for (uint32_t w = 0; w < words; ++w) {
            stack[w] = OS_STACK_FILL;
        }

        t->name = (cfg->name != NULL) ? cfg->name : "task";
        t->fn = cfg->fn;
        t->arg = cfg->arg;
        t->stack = stack;
        t->stack_words = words;
        t->priority = cfg->priority;
        t->state = TASK_READY;
        t->wake_at_us = 0u;
        os_ctx_init(&t->ctx, stack, (size_t)words * sizeof(uint32_t), task_entry, t);
        return t;
    }
    return NULL;
}

void os_task_yield(void)
{
    if (!g_running || g_current == NULL) {
        return;
    }
    os_task_t *t = g_current;
    os_ctx_switch(&t->ctx, &g_sched_ctx);
}

void os_task_sleep_us(uint32_t us)
{
    if (!g_running || g_current == NULL) {
        os_delay_us_busy(us);
        return;
    }
    g_current->wake_at_us = os_time_us() + us;
    g_current->state = TASK_SLEEPING;
    os_task_yield();
}

void os_task_sleep_ms(uint32_t ms)
{
    os_task_sleep_us(ms * 1000u);
}

const char *os_task_name(const os_task_t *t)
{
    return (t != NULL) ? t->name : "";
}

uint32_t os_task_stack_watermark(const os_task_t *t)
{
    if (t == NULL || t->stack == NULL) {
        return 0u;
    }
    uint32_t free_words = 0u;
    while (free_words < t->stack_words && t->stack[free_words] == OS_STACK_FILL) {
        free_words++;
    }
    return free_words;
}

/* --------------------------------------------------------------------------
 * Ожидание с таймаутом в кооперативной модели
 * ------------------------------------------------------------------------ */

/* Возвращает true, пока ждать ещё можно. */
static bool wait_tick(uint32_t timeout_ms, vci_time_us_t deadline)
{
    if (timeout_ms == OS_NO_WAIT) {
        return false;
    }
    if (timeout_ms != OS_WAIT_FOREVER && os_time_us() >= deadline) {
        return false;
    }
    os_task_yield();
    return true;
}

static vci_time_us_t deadline_of(uint32_t timeout_ms)
{
    return (timeout_ms == OS_WAIT_FOREVER) ? UINT64_MAX
                                           : os_time_us() + (vci_time_us_t)timeout_ms * 1000u;
}

/* --------------------------------------------------------------------------
 * Очереди
 * ------------------------------------------------------------------------ */

os_queue_t *os_queue_create(uint32_t item_size, uint32_t capacity)
{
    if (item_size == 0u || capacity == 0u) {
        return NULL;
    }
    for (uint32_t i = 0; i < OS_MAX_QUEUES; ++i) {
        os_queue_t *q = &g_queues[i];
        if (q->used) {
            continue;
        }
        q->storage = (uint8_t *)arena_alloc((size_t)item_size * capacity);
        if (q->storage == NULL) {
            return NULL;
        }
        q->item_size = item_size;
        q->capacity = capacity;
        q->head = 0u;
        q->tail = 0u;
        q->count = 0u;
        q->used = true;
        return q;
    }
    return NULL;
}

os_status_t os_queue_put_isr(os_queue_t *q, const void *item)
{
    if (q == NULL || item == NULL) {
        return OS_ERR_PARAM;
    }
    os_critical_enter();
    if (q->count >= q->capacity) {
        os_critical_exit();
        return OS_ERR_RESOURCE;
    }
    memcpy(&q->storage[(size_t)q->head * q->item_size], item, q->item_size);
    q->head = (q->head + 1u) % q->capacity;
    q->count++;
    os_critical_exit();
    return OS_OK;
}

os_status_t os_queue_get_isr(os_queue_t *q, void *item)
{
    if (q == NULL || item == NULL) {
        return OS_ERR_PARAM;
    }
    os_critical_enter();
    if (q->count == 0u) {
        os_critical_exit();
        return OS_ERR_RESOURCE;
    }
    memcpy(item, &q->storage[(size_t)q->tail * q->item_size], q->item_size);
    q->tail = (q->tail + 1u) % q->capacity;
    q->count--;
    os_critical_exit();
    return OS_OK;
}

os_status_t os_queue_put(os_queue_t *q, const void *item, uint32_t timeout_ms)
{
    const vci_time_us_t deadline = deadline_of(timeout_ms);
    for (;;) {
        if (os_queue_put_isr(q, item) == OS_OK) {
            return OS_OK;
        }
        if (!wait_tick(timeout_ms, deadline)) {
            return OS_ERR_TIMEOUT;
        }
    }
}

os_status_t os_queue_get(os_queue_t *q, void *item, uint32_t timeout_ms)
{
    const vci_time_us_t deadline = deadline_of(timeout_ms);
    for (;;) {
        if (os_queue_get_isr(q, item) == OS_OK) {
            return OS_OK;
        }
        if (!wait_tick(timeout_ms, deadline)) {
            return OS_ERR_TIMEOUT;
        }
    }
}

uint32_t os_queue_count(const os_queue_t *q)
{
    return (q != NULL) ? q->count : 0u;
}

void os_queue_reset(os_queue_t *q)
{
    if (q == NULL) {
        return;
    }
    os_critical_enter();
    q->head = 0u;
    q->tail = 0u;
    q->count = 0u;
    os_critical_exit();
}

/* --------------------------------------------------------------------------
 * Мьютексы
 * ------------------------------------------------------------------------ */

os_mutex_t *os_mutex_create(void)
{
    for (uint32_t i = 0; i < OS_MAX_MUTEXES; ++i) {
        if (!g_mutexes[i].used) {
            g_mutexes[i].used = true;
            g_mutexes[i].locked = false;
            g_mutexes[i].owner = NULL;
            return &g_mutexes[i];
        }
    }
    return NULL;
}

os_status_t os_mutex_lock(os_mutex_t *m, uint32_t timeout_ms)
{
    if (m == NULL) {
        return OS_ERR_PARAM;
    }
    const vci_time_us_t deadline = deadline_of(timeout_ms);
    for (;;) {
        os_critical_enter();
        if (!m->locked) {
            m->locked = true;
            m->owner = g_current;
            os_critical_exit();
            return OS_OK;
        }
        os_critical_exit();
        if (!wait_tick(timeout_ms, deadline)) {
            return OS_ERR_TIMEOUT;
        }
    }
}

os_status_t os_mutex_unlock(os_mutex_t *m)
{
    if (m == NULL) {
        return OS_ERR_PARAM;
    }
    m->locked = false;
    m->owner = NULL;
    return OS_OK;
}

/* --------------------------------------------------------------------------
 * Семафоры
 * ------------------------------------------------------------------------ */

os_sem_t *os_sem_create(uint32_t max_count, uint32_t initial_count)
{
    if (max_count == 0u || initial_count > max_count) {
        return NULL;
    }
    for (uint32_t i = 0; i < OS_MAX_SEMS; ++i) {
        if (!g_sems[i].used) {
            g_sems[i].used = true;
            g_sems[i].max_count = max_count;
            g_sems[i].count = initial_count;
            return &g_sems[i];
        }
    }
    return NULL;
}

os_status_t os_sem_post_isr(os_sem_t *s)
{
    if (s == NULL) {
        return OS_ERR_PARAM;
    }
    os_critical_enter();
    if (s->count >= s->max_count) {
        os_critical_exit();
        return OS_ERR_RESOURCE;
    }
    s->count++;
    os_critical_exit();
    return OS_OK;
}

os_status_t os_sem_post(os_sem_t *s)
{
    return os_sem_post_isr(s);
}

os_status_t os_sem_wait(os_sem_t *s, uint32_t timeout_ms)
{
    if (s == NULL) {
        return OS_ERR_PARAM;
    }
    const vci_time_us_t deadline = deadline_of(timeout_ms);
    for (;;) {
        os_critical_enter();
        if (s->count > 0u) {
            s->count--;
            os_critical_exit();
            return OS_OK;
        }
        os_critical_exit();
        if (!wait_tick(timeout_ms, deadline)) {
            return OS_ERR_TIMEOUT;
        }
    }
}

/* --------------------------------------------------------------------------
 * Программные таймеры
 * ------------------------------------------------------------------------ */

os_timer_t *os_timer_create(const char *name, os_timer_fn fn, void *arg, bool periodic)
{
    if (fn == NULL) {
        return NULL;
    }
    for (uint32_t i = 0; i < OS_MAX_TIMERS; ++i) {
        os_timer_t *t = &g_timers[i];
        if (t->used) {
            continue;
        }
        t->used = true;
        t->name = (name != NULL) ? name : "timer";
        t->fn = fn;
        t->arg = arg;
        t->periodic = periodic;
        t->active = false;
        t->period_ms = 0u;
        t->next_us = 0u;
        return t;
    }
    return NULL;
}

os_status_t os_timer_start(os_timer_t *t, uint32_t period_ms)
{
    if (t == NULL || period_ms == 0u) {
        return OS_ERR_PARAM;
    }
    t->period_ms = period_ms;
    t->next_us = os_time_us() + (vci_time_us_t)period_ms * 1000u;
    t->active = true;
    return OS_OK;
}

os_status_t os_timer_stop(os_timer_t *t)
{
    if (t == NULL) {
        return OS_ERR_PARAM;
    }
    t->active = false;
    return OS_OK;
}

/* --------------------------------------------------------------------------
 * Часы и критические секции
 * ------------------------------------------------------------------------ */

vci_time_us_t os_time_us(void)
{
    return os_port_time_us();
}

uint32_t os_time_ms(void)
{
    return (uint32_t)(os_port_time_us() / 1000u);
}

void os_delay_us_busy(uint32_t us)
{
    const vci_time_us_t end = os_port_time_us() + us;
    while (os_port_time_us() < end) {
        /* активное ожидание */
    }
}

#if defined(__arm__) || defined(__thumb__)

void os_critical_enter(void)
{
    __asm volatile("cpsid i" ::: "memory");
    g_critical_nesting++;
}

void os_critical_exit(void)
{
    if (g_critical_nesting > 0u) {
        g_critical_nesting--;
    }
    if (g_critical_nesting == 0u) {
        __asm volatile("cpsie i" ::: "memory");
    }
}

bool os_in_isr(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0u;
}

#else /* сборка планировщика на хосте: прерываний нет */

void os_critical_enter(void)
{
    g_critical_nesting++;
}

void os_critical_exit(void)
{
    if (g_critical_nesting > 0u) {
        g_critical_nesting--;
    }
}

bool os_in_isr(void)
{
    return false;
}

#endif

#endif /* OS_PORT_BAREMETAL */
