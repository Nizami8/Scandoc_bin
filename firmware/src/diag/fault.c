#include "diag/fault.h"

#include <stdio.h>
#include <string.h>

/* Область .noinit — секция без инициализации при старте (см. секцию NOINIT
 * в firmware/stm32f105rct6.ld). На хосте атрибут section() игнорируется
 * линкером ELF, но не мешает сборке юнит-тестов. */
#if defined(__arm__) || defined(__thumb__)
fault_record_t g_fault_dump __attribute__((section(".noinit")));
#else
fault_record_t g_fault_dump;
#endif

static fault_ops_t s_ops;
static fault_record_t s_consumed_copy;

void fault_build_record(fault_record_t *rec, fault_type_t type, uint32_t uptime_ms,
                        const uint32_t stacked[8], uint32_t sp, uint32_t cfsr, uint32_t hfsr,
                        uint32_t mmfar, uint32_t bfar)
{
    if (rec == NULL) {
        return;
    }
    memset(rec, 0, sizeof(*rec));
    rec->magic = FAULT_RECORD_MAGIC;
    rec->type = type;
    rec->uptime_ms = uptime_ms;
    if (stacked != NULL) {
        rec->r0 = stacked[0];
        rec->r1 = stacked[1];
        rec->r2 = stacked[2];
        rec->r3 = stacked[3];
        rec->r12 = stacked[4];
        rec->lr = stacked[5];
        rec->pc = stacked[6];
        rec->xpsr = stacked[7];
    }
    rec->sp = sp;
    rec->cfsr = cfsr;
    rec->hfsr = hfsr;
    rec->mmfar = mmfar;
    rec->bfar = bfar;
}

bool fault_record_is_valid(const fault_record_t *rec)
{
    return rec != NULL && rec->magic == FAULT_RECORD_MAGIC;
}

static const char *type_name(fault_type_t t)
{
    switch (t) {
    case FAULT_TYPE_HARD: return "HARD";
    case FAULT_TYPE_MEM_MANAGE: return "MEMMANAGE";
    case FAULT_TYPE_BUS: return "BUS";
    case FAULT_TYPE_USAGE: return "USAGE";
    case FAULT_TYPE_ASSERT: return "ASSERT";
    case FAULT_TYPE_NONE:
    default: return "NONE";
    }
}

size_t fault_format_text(const fault_record_t *rec, char *out, size_t out_cap)
{
    if (rec == NULL || out == NULL || out_cap == 0u) {
        return 0u;
    }
    int n;
    if (rec->type == FAULT_TYPE_ASSERT) {
        n = snprintf(out, out_cap,
                     "FAULT %s uptime=%lums assert=\"%s\"", type_name(rec->type),
                     (unsigned long)rec->uptime_ms, rec->assert_msg);
    } else {
        n = snprintf(out, out_cap,
                     "FAULT %s uptime=%lums pc=0x%08lX lr=0x%08lX sp=0x%08lX "
                     "cfsr=0x%08lX hfsr=0x%08lX mmfar=0x%08lX bfar=0x%08lX",
                     type_name(rec->type), (unsigned long)rec->uptime_ms,
                     (unsigned long)rec->pc, (unsigned long)rec->lr, (unsigned long)rec->sp,
                     (unsigned long)rec->cfsr, (unsigned long)rec->hfsr,
                     (unsigned long)rec->mmfar, (unsigned long)rec->bfar);
    }
    if (n < 0) {
        return 0u;
    }
    return ((size_t)n < out_cap) ? (size_t)n : (out_cap - 1u);
}

const fault_record_t *fault_consume_pending_dump(void)
{
    if (!fault_record_is_valid(&g_fault_dump)) {
        return NULL;
    }
    s_consumed_copy = g_fault_dump;
    g_fault_dump.magic = 0u;
    return &s_consumed_copy;
}

void fault_init(const fault_ops_t *ops)
{
    memset(&s_ops, 0, sizeof(s_ops));
    if (ops != NULL) {
        s_ops = *ops;
    }
}

/* Программный ассерт (VCI_ASSERT), в отличие от аппаратных исключений,
 * может звать этот путь напрямую — без стекового фрейма исключения. */
void fault_report_assert(const char *msg)
{
    const uint32_t stacked[8] = {0};
    fault_build_record(&g_fault_dump, FAULT_TYPE_ASSERT,
                       (s_ops.get_uptime_ms != NULL) ? s_ops.get_uptime_ms() : 0u, stacked, 0u,
                       0u, 0u, 0u, 0u);
    if (msg != NULL) {
        const size_t n = strlen(msg);
        const size_t cap = sizeof(g_fault_dump.assert_msg) - 1u;
        memcpy(g_fault_dump.assert_msg, msg, (n < cap) ? n : cap);
    }
    if (s_ops.on_fault != NULL) {
        s_ops.on_fault(&g_fault_dump);
    }
    if (s_ops.system_reset != NULL) {
        s_ops.system_reset();
    }
}

#if defined(__arm__) || defined(__thumb__)

/* SCB — System Control Block, фиксированный адрес на всех Cortex-M3. */
#define SCB_CFSR (*(volatile uint32_t *)0xE000ED28u)
#define SCB_HFSR (*(volatile uint32_t *)0xE000ED2Cu)
#define SCB_MMFAR (*(volatile uint32_t *)0xE000ED34u)
#define SCB_BFAR (*(volatile uint32_t *)0xE000ED38u)

/* Общий обработчик, вызываемый из наивных (naked) трамплинов ниже.
 * sp указывает на стековый фрейм исключения: r0,r1,r2,r3,r12,lr,pc,xpsr. */
void fault_common_handler(uint32_t *sp, uint32_t type_raw) __attribute__((used));
void fault_common_handler(uint32_t *sp, uint32_t type_raw)
{
    const fault_type_t type = (fault_type_t)type_raw;
    const uint32_t uptime = (s_ops.get_uptime_ms != NULL) ? s_ops.get_uptime_ms() : 0u;
    fault_build_record(&g_fault_dump, type, uptime, sp, (uint32_t)(uintptr_t)sp, SCB_CFSR,
                       SCB_HFSR, SCB_MMFAR, SCB_BFAR);

    if (s_ops.on_fault != NULL) {
        s_ops.on_fault(&g_fault_dump);
    }
    if (s_ops.system_reset != NULL) {
        s_ops.system_reset();
    }
    for (;;) {
        /* Резервный вариант, если system_reset не задан или вернул
         * управление (не должно происходить: NVIC_SystemReset() не
         * возвращается). Останавливаемся, чтобы не исполнять мусор. */
    }
}

/* Извлекает указатель на стек исключения (MSP либо PSP — определяется по
 * биту 2 сохранённого LR, EXC_RETURN) и передаёт его в общий обработчик
 * вместе с кодом типа фолта во втором регистре-аргументе (AAPCS: r0, r1). */
__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile("tst lr, #4        \n"
                   "ite eq            \n"
                   "mrseq r0, msp     \n"
                   "mrsne r0, psp     \n"
                   "movs r1, %0       \n"
                   "b fault_common_handler \n"
                   :
                   : "i"(FAULT_TYPE_HARD));
}

__attribute__((naked)) void MemManage_Handler(void)
{
    __asm volatile("tst lr, #4        \n"
                   "ite eq            \n"
                   "mrseq r0, msp     \n"
                   "mrsne r0, psp     \n"
                   "movs r1, %0       \n"
                   "b fault_common_handler \n"
                   :
                   : "i"(FAULT_TYPE_MEM_MANAGE));
}

__attribute__((naked)) void BusFault_Handler(void)
{
    __asm volatile("tst lr, #4        \n"
                   "ite eq            \n"
                   "mrseq r0, msp     \n"
                   "mrsne r0, psp     \n"
                   "movs r1, %0       \n"
                   "b fault_common_handler \n"
                   :
                   : "i"(FAULT_TYPE_BUS));
}

__attribute__((naked)) void UsageFault_Handler(void)
{
    __asm volatile("tst lr, #4        \n"
                   "ite eq            \n"
                   "mrseq r0, msp     \n"
                   "mrsne r0, psp     \n"
                   "movs r1, %0       \n"
                   "b fault_common_handler \n"
                   :
                   : "i"(FAULT_TYPE_USAGE));
}

#endif /* __arm__ */
