/*
 * watchdog.h — сторожевой таймер IWDG + монитор «живости» задач RTOS.
 *
 * Идея: IWDG (независимый watchdog, тактируется от LSI ~40 кГц, не зависит
 * от HSE/PLL) обновляется НЕ таймером «раз в N мс», а только если ВСЕ
 * зарегистрированные задачи отчитались о своей активности (heartbeat) в
 * пределах отведённого им таймаута. Так зависание одной задачи (например,
 * из-за забытого os_mutex_lock без таймаута) приведёт к перезагрузке по
 * IWDG, а не к тихому зависанию устройства с открытым каналом к машине.
 *
 * Модуль независим от регистров IWDG: аппаратное обновление (`IWDG->KR =
 * 0xAAAA`) и настройка периода делаются в watchdog_ops_t.hw_refresh /
 * hw_init (bsp/bsp.c), а вся логика опроса задач и таймаутов — здесь и
 * проверяется тестами на хосте.
 */
#ifndef VCI_DIAG_WATCHDOG_H
#define VCI_DIAG_WATCHDOG_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VCI_WATCHDOG_MAX_TASKS
#define VCI_WATCHDOG_MAX_TASKS 12u
#endif

/* Период IWDG на STM32F105 при LSI /256 и reload 4095: около 26 секунд
 * максимум; для быстрой реакции на зависание используем reload поменьше.
 * Собственно период настраивается в bsp, здесь — только логический таймаут
 * ожидания heartbeat от задачи (должен быть заметно МЕНЬШЕ периода IWDG). */
#define VCI_WATCHDOG_DEFAULT_TASK_TIMEOUT_MS 2000u

typedef struct {
    void (*hw_refresh)(void *user);                     /* IWDG->KR = 0xAAAA */
    void (*hw_init)(void *user, uint32_t period_ms);     /* настройка prescaler/reload */
    void (*on_starvation)(void *user, const char *task_name); /* лог перед возможным ресетом */
    void *user;
} watchdog_ops_t;

typedef struct {
    bool used;
    const char *name;
    uint32_t timeout_ms;
    vci_time_us_t last_heartbeat_us;
    uint32_t missed_count;
} watchdog_task_slot_t;

typedef struct {
    watchdog_ops_t ops;
    watchdog_task_slot_t tasks[VCI_WATCHDOG_MAX_TASKS];
    uint32_t task_count;

    uint32_t iwdg_period_ms;
    uint32_t refresh_count;
    uint32_t starvation_events; /* сколько раз обновление IWDG было пропущено */
    bool armed; /* watchdog_start() вызван */
} watchdog_ctx_t;

void watchdog_init(watchdog_ctx_t *ctx, const watchdog_ops_t *ops);

/* Настраивает IWDG на период period_ms (реальный аппаратный период может
 * быть немного другим из-за дискретности prescaler/reload — округление
 * делает bsp) и переводит монитор в активное состояние. */
void watchdog_start(watchdog_ctx_t *ctx, uint32_t period_ms);

/* Регистрирует задачу для мониторинга; возвращает индекс слота (>=0) или
 * -1 при переполнении таблицы. timeout_ms — сколько может не отвечать
 * задача, прежде чем это считается «зависанием». */
int watchdog_register_task(watchdog_ctx_t *ctx, const char *name, uint32_t timeout_ms);

/* Задача сигналит о своей активности (вызывать в цикле задачи не реже,
 * чем раз в timeout_ms). */
void watchdog_heartbeat(watchdog_ctx_t *ctx, int slot, vci_time_us_t now_us);

/* Периодический опрос (из задачи-супервизора с наивысшим приоритетом,
 * см. docs/firmware/tasks.md). Обновляет IWDG, только если все
 * зарегистрированные задачи уложились в свои таймауты. */
void watchdog_poll(watchdog_ctx_t *ctx, vci_time_us_t now_us);

/* true, если хотя бы одна задача сейчас превысила таймаут (для диагностики
 * через SELF_TEST/лог, до того как случится реальный ресет по IWDG). */
bool watchdog_any_starving(const watchdog_ctx_t *ctx, vci_time_us_t now_us);

#ifdef __cplusplus
}
#endif

#endif /* VCI_DIAG_WATCHDOG_H */
