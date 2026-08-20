/*
 * last_error.c -- хранилище последней ошибки для PassThruGetLastError.
 *
 * По J2534-1 функция не принимает идентификаторов и возвращает описание
 * последней ошибки, зафиксированной ЛЮБЫМ вызовом API. Мы храним буфер
 * per-thread (см. docs/protocol/j2534_notes.md §2): это строго безопаснее
 * per-process варианта и не меняет наблюдаемое поведение для типичного
 * однопоточного дилерского ПО.
 */
#include "dll_internal.h"
#include "vci_symbols.h"

#include <stdio.h>
#include <string.h>

#define LAST_ERR_BUF 256

static __thread char t_last_error[LAST_ERR_BUF];
static __thread int  t_has_error = 0;

void last_error_set(const char *api_name, uint32_t code, const char *context)
{
    if (context && context[0]) {
        snprintf(t_last_error, sizeof(t_last_error), "%s: %s (%s)",
                api_name ? api_name : "?", vci_sym_error(code), context);
    } else {
        snprintf(t_last_error, sizeof(t_last_error), "%s: %s",
                api_name ? api_name : "?", vci_sym_error(code));
    }
    t_has_error = 1;
}

void last_error_clear(void)
{
    t_last_error[0] = '\0';
    t_has_error = 0;
}

const char *last_error_get(void)
{
    return t_has_error ? t_last_error : "";
}
