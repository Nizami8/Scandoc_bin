/*
 * os_ctx_posix.c — переключение контекста через ucontext.
 *
 * Нужно только для того, чтобы кооперативный планировщик os_baremetal.c
 * можно было прогнать юнит-тестами на x86 Linux, где нет ARM-ассемблера.
 */
#include "os/os_ctx.h"

#if !defined(__arm__) && !defined(__thumb__)

#include <string.h>
#include <ucontext.h>

typedef struct {
    ucontext_t uc;
    os_ctx_entry_fn entry;
    void *arg;
} os_ctx_posix_t;

_Static_assert(sizeof(os_ctx_posix_t) <= sizeof(((os_ctx_t *)0)->opaque),
               "увеличьте os_ctx_t.opaque под размер ucontext_t этой платформы");

/* makecontext умеет передавать только int-аргументы, поэтому реальные
 * параметры складываются рядом с самим контекстом. */
static void os_ctx_posix_entry(unsigned lo, unsigned hi)
{
    uintptr_t p = ((uintptr_t)hi << 16) << 16 | (uintptr_t)lo;
    os_ctx_posix_t *c = (os_ctx_posix_t *)p;
    c->entry(c->arg);
    os_ctx_task_exit();
}

void os_ctx_init(os_ctx_t *ctx, void *stack, size_t stack_bytes, os_ctx_entry_fn entry,
                 void *arg)
{
    memset(ctx, 0, sizeof(*ctx));
    os_ctx_posix_t *c = (os_ctx_posix_t *)ctx->opaque;
    c->entry = entry;
    c->arg = arg;
    ctx->stack = stack;

    getcontext(&c->uc);
    c->uc.uc_stack.ss_sp = stack;
    c->uc.uc_stack.ss_size = stack_bytes;
    c->uc.uc_link = NULL;

    const uintptr_t p = (uintptr_t)c;
    makecontext(&c->uc, (void (*)(void))os_ctx_posix_entry, 2, (unsigned)(p & 0xFFFFFFFFu),
                (unsigned)((p >> 16) >> 16));
}

void os_ctx_init_current(os_ctx_t *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    os_ctx_posix_t *c = (os_ctx_posix_t *)ctx->opaque;
    getcontext(&c->uc);
}

void os_ctx_switch(os_ctx_t *from, os_ctx_t *to)
{
    os_ctx_posix_t *f = (os_ctx_posix_t *)from->opaque;
    os_ctx_posix_t *t = (os_ctx_posix_t *)to->opaque;
    swapcontext(&f->uc, &t->uc);
}

#endif /* !__arm__ */
