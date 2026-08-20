/*
 * os_ctx.h — примитив переключения контекста для собственного планировщика
 * (порт OS_PORT_BAREMETAL).
 *
 * Реализации:
 *   os_ctx_arm.c   — Cortex-M3, сохранение r4-r11/lr на стеке задачи;
 *   os_ctx_posix.c — ucontext, чтобы тот же планировщик проверялся тестами
 *                    на x86 Linux.
 */
#ifndef VCI_OS_OS_CTX_H
#define VCI_OS_OS_CTX_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*os_ctx_entry_fn)(void *arg);

#if defined(__arm__) || defined(__thumb__)
typedef struct {
    uint32_t *sp;
} os_ctx_t;
#else
/* Непрозрачный блок нужного размера, чтобы не тащить ucontext.h в общие
 * заголовки; фактический размер проверяется _Static_assert в os_ctx_posix.c. */
typedef struct {
    unsigned char opaque[1024];
    void *stack;
} os_ctx_t;
#endif

/* Готовит контекст задачи на переданном стеке. */
void os_ctx_init(os_ctx_t *ctx, void *stack, size_t stack_bytes, os_ctx_entry_fn entry,
                 void *arg);

/* Готовит контекст «текущего исполнения» (main), в который можно вернуться. */
void os_ctx_init_current(os_ctx_t *ctx);

/* Сохраняет текущий контекст в from и переключается на to. */
void os_ctx_switch(os_ctx_t *from, os_ctx_t *to);

/* Вызывается, если функция задачи вернула управление: задача завершена. */
void os_ctx_task_exit(void);

#ifdef __cplusplus
}
#endif

#endif /* VCI_OS_OS_CTX_H */
