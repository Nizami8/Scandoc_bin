/*
 * os_ctx_arm.c — переключение контекста для Cortex-M3 (кооперативное).
 *
 * Задачи исполняются в thread mode на MSP: планировщик просто подменяет SP.
 * Прерывания при этом вкладываются в стек текущей задачи, поэтому в размере
 * стека каждой задачи заложен запас на глубину вложенности ISR
 * (см. VCI_ISR_STACK_HEADROOM_WORDS в os_baremetal.c).
 */
#include "os/os_ctx.h"

#if defined(__arm__) || defined(__thumb__)

/* Число слов, снимаемых/кладущихся при переключении: r4-r11 + lr. */
#define OS_CTX_FRAME_WORDS 9u

/* Трамплин: r4 = arg, r5 = точка входа. */
__attribute__((naked)) static void os_ctx_trampoline(void)
{
    __asm volatile("mov r0, r4          \n"
                   "blx r5              \n"
                   "bl  os_ctx_task_exit\n"
                   "b   .               \n");
}

void os_ctx_init(os_ctx_t *ctx, void *stack, size_t stack_bytes, os_ctx_entry_fn entry,
                 void *arg)
{
    uint32_t *top = (uint32_t *)((uintptr_t)((uint8_t *)stack + stack_bytes) & ~(uintptr_t)7u);
    uint32_t *sp = top - OS_CTX_FRAME_WORDS;

    sp[0] = (uint32_t)(uintptr_t)arg;   /* r4  */
    sp[1] = (uint32_t)(uintptr_t)entry; /* r5  */
    sp[2] = 0u;                         /* r6  */
    sp[3] = 0u;                         /* r7  */
    sp[4] = 0u;                         /* r8  */
    sp[5] = 0u;                         /* r9  */
    sp[6] = 0u;                         /* r10 */
    sp[7] = 0u;                         /* r11 */
    sp[8] = (uint32_t)(uintptr_t)&os_ctx_trampoline | 1u; /* lr, thumb-бит */

    ctx->sp = sp;
}

void os_ctx_init_current(os_ctx_t *ctx)
{
    ctx->sp = 0;
}

__attribute__((naked)) void os_ctx_switch(os_ctx_t *from, os_ctx_t *to)
{
    (void)from;
    (void)to;
    __asm volatile("push {r4-r11, lr} \n"
                   "str  sp, [r0]     \n"
                   "ldr  sp, [r1]     \n"
                   "pop  {r4-r11, lr} \n"
                   "bx   lr           \n");
}

#endif /* __arm__ */
