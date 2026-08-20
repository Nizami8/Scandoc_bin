#include "diag/watchdog.h"

#include <string.h>

void watchdog_init(watchdog_ctx_t *ctx, const watchdog_ops_t *ops)
{
    memset(ctx, 0, sizeof(*ctx));
    if (ops != NULL) {
        ctx->ops = *ops;
    }
}

void watchdog_start(watchdog_ctx_t *ctx, uint32_t period_ms)
{
    if (ctx == NULL) {
        return;
    }
    ctx->iwdg_period_ms = period_ms;
    if (ctx->ops.hw_init != NULL) {
        ctx->ops.hw_init(ctx->ops.user, period_ms);
    }
    ctx->armed = true;
}

int watchdog_register_task(watchdog_ctx_t *ctx, const char *name, uint32_t timeout_ms)
{
    if (ctx == NULL || timeout_ms == 0u) {
        return -1;
    }
    for (uint32_t i = 0; i < VCI_WATCHDOG_MAX_TASKS; ++i) {
        watchdog_task_slot_t *s = &ctx->tasks[i];
        if (s->used) {
            continue;
        }
        s->used = true;
        s->name = (name != NULL) ? name : "task";
        s->timeout_ms = timeout_ms;
        s->last_heartbeat_us = 0u;
        s->missed_count = 0u;
        ctx->task_count++;
        return (int)i;
    }
    return -1;
}

void watchdog_heartbeat(watchdog_ctx_t *ctx, int slot, vci_time_us_t now_us)
{
    if (ctx == NULL || slot < 0 || (uint32_t)slot >= VCI_WATCHDOG_MAX_TASKS) {
        return;
    }
    if (!ctx->tasks[slot].used) {
        return;
    }
    ctx->tasks[slot].last_heartbeat_us = now_us;
}

bool watchdog_any_starving(const watchdog_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return false;
    }
    for (uint32_t i = 0; i < VCI_WATCHDOG_MAX_TASKS; ++i) {
        const watchdog_task_slot_t *s = &ctx->tasks[i];
        if (!s->used) {
            continue;
        }
        const vci_time_us_t deadline = s->last_heartbeat_us + (vci_time_us_t)s->timeout_ms * 1000u;
        if (now_us > deadline) {
            return true;
        }
    }
    return false;
}

void watchdog_poll(watchdog_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx == NULL || !ctx->armed) {
        return;
    }

    bool all_ok = true;
    for (uint32_t i = 0; i < VCI_WATCHDOG_MAX_TASKS; ++i) {
        watchdog_task_slot_t *s = &ctx->tasks[i];
        if (!s->used) {
            continue;
        }
        const vci_time_us_t deadline = s->last_heartbeat_us + (vci_time_us_t)s->timeout_ms * 1000u;
        if (now_us > deadline) {
            all_ok = false;
            s->missed_count++;
            if (ctx->ops.on_starvation != NULL) {
                ctx->ops.on_starvation(ctx->ops.user, s->name);
            }
        }
    }

    if (all_ok) {
        if (ctx->ops.hw_refresh != NULL) {
            ctx->ops.hw_refresh(ctx->ops.user);
        }
        ctx->refresh_count++;
    } else {
        /* IWDG сознательно НЕ обновляется: если зависание не пройдёт само,
         * контроллер перезагрузится по аппаратному таймауту IWDG. */
        ctx->starvation_events++;
    }
}
