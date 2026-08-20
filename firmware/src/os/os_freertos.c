/*
 * os_freertos.c — реализация слоя os/ поверх FreeRTOS.
 *
 * Файл компилируется только при -DOS_PORT_FREERTOS=1. Исходники FreeRTOS в
 * репозиторий НЕ вендорятся: их подтягивает CMake FetchContent (цель
 * `VCI_OS_PORT=freertos`) либо `make deps` (см. docs/firmware/build_flash.md).
 *
 * Соответствие приоритетов: os_priority_t делится на 8, что даёт диапазон
 * 0..5 при configMAX_PRIORITIES = 8 в firmware/config/FreeRTOSConfig.h.
 */
#include "os/os.h"

#if defined(OS_PORT_FREERTOS)

#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"
#include "timers.h"

#ifndef OS_MAX_TASKS
#define OS_MAX_TASKS 12u
#endif
#ifndef OS_MAX_TIMERS
#define OS_MAX_TIMERS 8u
#endif

struct os_task {
    TaskHandle_t handle;
    const char *name;
    bool used;
};

struct os_timer {
    TimerHandle_t handle;
    os_timer_fn fn;
    void *arg;
    bool used;
};

static os_task_t g_tasks[OS_MAX_TASKS];
static os_timer_t g_timers[OS_MAX_TIMERS];

static UBaseType_t map_priority(os_priority_t p)
{
    UBaseType_t rtos_prio = (UBaseType_t)((uint32_t)p / 8u);
    if (rtos_prio >= (UBaseType_t)configMAX_PRIORITIES) {
        rtos_prio = (UBaseType_t)configMAX_PRIORITIES - 1u;
    }
    return rtos_prio;
}

static TickType_t map_timeout(uint32_t timeout_ms)
{
    if (timeout_ms == OS_WAIT_FOREVER) {
        return portMAX_DELAY;
    }
    if (timeout_ms == OS_NO_WAIT) {
        return 0;
    }
    return pdMS_TO_TICKS(timeout_ms);
}

os_status_t os_init(void)
{
    memset(g_tasks, 0, sizeof(g_tasks));
    memset(g_timers, 0, sizeof(g_timers));
    return OS_OK;
}

void os_start(void)
{
    vTaskStartScheduler();
}

os_task_t *os_task_create(const os_task_cfg_t *cfg)
{
    if (cfg == NULL || cfg->fn == NULL) {
        return NULL;
    }
    for (uint32_t i = 0; i < OS_MAX_TASKS; ++i) {
        if (g_tasks[i].used) {
            continue;
        }
        TaskHandle_t h = NULL;
        const BaseType_t ok =
            xTaskCreate((TaskFunction_t)cfg->fn, (cfg->name != NULL) ? cfg->name : "task",
                        (configSTACK_DEPTH_TYPE)cfg->stack_words, cfg->arg,
                        map_priority(cfg->priority), &h);
        if (ok != pdPASS) {
            return NULL;
        }
        g_tasks[i].handle = h;
        g_tasks[i].name = (cfg->name != NULL) ? cfg->name : "task";
        g_tasks[i].used = true;
        return &g_tasks[i];
    }
    return NULL;
}

void os_task_yield(void)
{
    taskYIELD();
}

void os_task_sleep_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

void os_task_sleep_us(uint32_t us)
{
    /* Тик FreeRTOS настроен на 1 мс, поэтому суб-миллисекундные паузы
     * выдерживаются активным ожиданием по микросекундному таймеру. */
    if (us >= 1000u) {
        vTaskDelay(pdMS_TO_TICKS(us / 1000u));
        us %= 1000u;
    }
    if (us != 0u) {
        os_delay_us_busy(us);
    }
}

const char *os_task_name(const os_task_t *t)
{
    return (t != NULL) ? t->name : "";
}

uint32_t os_task_stack_watermark(const os_task_t *t)
{
    if (t == NULL || t->handle == NULL) {
        return 0u;
    }
    return (uint32_t)uxTaskGetStackHighWaterMark(t->handle);
}

os_queue_t *os_queue_create(uint32_t item_size, uint32_t capacity)
{
    return (os_queue_t *)xQueueCreate(capacity, item_size);
}

os_status_t os_queue_put(os_queue_t *q, const void *item, uint32_t timeout_ms)
{
    if (q == NULL || item == NULL) {
        return OS_ERR_PARAM;
    }
    return (xQueueSend((QueueHandle_t)q, item, map_timeout(timeout_ms)) == pdTRUE)
               ? OS_OK
               : OS_ERR_TIMEOUT;
}

os_status_t os_queue_get(os_queue_t *q, void *item, uint32_t timeout_ms)
{
    if (q == NULL || item == NULL) {
        return OS_ERR_PARAM;
    }
    return (xQueueReceive((QueueHandle_t)q, item, map_timeout(timeout_ms)) == pdTRUE)
               ? OS_OK
               : OS_ERR_TIMEOUT;
}

os_status_t os_queue_put_isr(os_queue_t *q, const void *item)
{
    BaseType_t woken = pdFALSE;
    if (q == NULL || item == NULL) {
        return OS_ERR_PARAM;
    }
    const BaseType_t ok = xQueueSendFromISR((QueueHandle_t)q, item, &woken);
    portYIELD_FROM_ISR(woken);
    return (ok == pdTRUE) ? OS_OK : OS_ERR_RESOURCE;
}

os_status_t os_queue_get_isr(os_queue_t *q, void *item)
{
    BaseType_t woken = pdFALSE;
    if (q == NULL || item == NULL) {
        return OS_ERR_PARAM;
    }
    const BaseType_t ok = xQueueReceiveFromISR((QueueHandle_t)q, item, &woken);
    portYIELD_FROM_ISR(woken);
    return (ok == pdTRUE) ? OS_OK : OS_ERR_RESOURCE;
}

uint32_t os_queue_count(const os_queue_t *q)
{
    return (q != NULL) ? (uint32_t)uxQueueMessagesWaiting((QueueHandle_t)q) : 0u;
}

void os_queue_reset(os_queue_t *q)
{
    if (q != NULL) {
        (void)xQueueReset((QueueHandle_t)q);
    }
}

os_mutex_t *os_mutex_create(void)
{
    return (os_mutex_t *)xSemaphoreCreateMutex();
}

os_status_t os_mutex_lock(os_mutex_t *m, uint32_t timeout_ms)
{
    if (m == NULL) {
        return OS_ERR_PARAM;
    }
    return (xSemaphoreTake((SemaphoreHandle_t)m, map_timeout(timeout_ms)) == pdTRUE)
               ? OS_OK
               : OS_ERR_TIMEOUT;
}

os_status_t os_mutex_unlock(os_mutex_t *m)
{
    if (m == NULL) {
        return OS_ERR_PARAM;
    }
    return (xSemaphoreGive((SemaphoreHandle_t)m) == pdTRUE) ? OS_OK : OS_ERR_RESOURCE;
}

os_sem_t *os_sem_create(uint32_t max_count, uint32_t initial_count)
{
    return (os_sem_t *)xSemaphoreCreateCounting(max_count, initial_count);
}

os_status_t os_sem_wait(os_sem_t *s, uint32_t timeout_ms)
{
    if (s == NULL) {
        return OS_ERR_PARAM;
    }
    return (xSemaphoreTake((SemaphoreHandle_t)s, map_timeout(timeout_ms)) == pdTRUE)
               ? OS_OK
               : OS_ERR_TIMEOUT;
}

os_status_t os_sem_post(os_sem_t *s)
{
    if (s == NULL) {
        return OS_ERR_PARAM;
    }
    return (xSemaphoreGive((SemaphoreHandle_t)s) == pdTRUE) ? OS_OK : OS_ERR_RESOURCE;
}

os_status_t os_sem_post_isr(os_sem_t *s)
{
    BaseType_t woken = pdFALSE;
    if (s == NULL) {
        return OS_ERR_PARAM;
    }
    const BaseType_t ok = xSemaphoreGiveFromISR((SemaphoreHandle_t)s, &woken);
    portYIELD_FROM_ISR(woken);
    return (ok == pdTRUE) ? OS_OK : OS_ERR_RESOURCE;
}

static void timer_trampoline(TimerHandle_t h)
{
    os_timer_t *t = (os_timer_t *)pvTimerGetTimerID(h);
    if (t != NULL && t->fn != NULL) {
        t->fn(t->arg);
    }
}

os_timer_t *os_timer_create(const char *name, os_timer_fn fn, void *arg, bool periodic)
{
    if (fn == NULL) {
        return NULL;
    }
    for (uint32_t i = 0; i < OS_MAX_TIMERS; ++i) {
        if (g_timers[i].used) {
            continue;
        }
        g_timers[i].fn = fn;
        g_timers[i].arg = arg;
        g_timers[i].used = true;
        g_timers[i].handle =
            xTimerCreate((name != NULL) ? name : "timer", pdMS_TO_TICKS(1000u),
                         periodic ? pdTRUE : pdFALSE, &g_timers[i], timer_trampoline);
        if (g_timers[i].handle == NULL) {
            g_timers[i].used = false;
            return NULL;
        }
        return &g_timers[i];
    }
    return NULL;
}

os_status_t os_timer_start(os_timer_t *t, uint32_t period_ms)
{
    if (t == NULL || t->handle == NULL || period_ms == 0u) {
        return OS_ERR_PARAM;
    }
    if (xTimerChangePeriod(t->handle, pdMS_TO_TICKS(period_ms), 0) != pdPASS) {
        return OS_ERR_RESOURCE;
    }
    return (xTimerStart(t->handle, 0) == pdPASS) ? OS_OK : OS_ERR_RESOURCE;
}

os_status_t os_timer_stop(os_timer_t *t)
{
    if (t == NULL || t->handle == NULL) {
        return OS_ERR_PARAM;
    }
    return (xTimerStop(t->handle, 0) == pdPASS) ? OS_OK : OS_ERR_RESOURCE;
}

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
    }
}

void os_critical_enter(void)
{
    if (os_in_isr()) {
        return;
    }
    taskENTER_CRITICAL();
}

void os_critical_exit(void)
{
    if (os_in_isr()) {
        return;
    }
    taskEXIT_CRITICAL();
}

bool os_in_isr(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0u;
}

#endif /* OS_PORT_FREERTOS */
