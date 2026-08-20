/*
 * fault.h — обработчики HardFault/MemManage/BusFault/UsageFault Cortex-M3
 * и формат аварийного дампа, сохраняемого в область журнала.
 *
 * Дамп переживает программный сброс, потому что кладётся в специально
 * зарезервированную область SRAM (секция .noinit в linker script,
 * stm32f105rct6.ld) — в отличие от обычных переменных, эта область не
 * инициализируется startup-кодом при старте, поэтому значение, записанное
 * непосредственно перед NVIC_SystemReset(), доживает до следующей загрузки,
 * где main.c проверяет магическое число и, если оно совпало, отдаёт дамп в
 * журнал как LOG_REC_FAULT и очищает область.
 *
 * ARM-специфичная часть (сами обработчики исключений, читающие регистры
 * CFSR/HFSR и стек по SP из фрейма исключения) собирается только под
 * __arm__/__thumb__. Остальное (сборка/форматирование записи) — переносимо
 * и проверяется тестами на хосте.
 */
#ifndef VCI_DIAG_FAULT_H
#define VCI_DIAG_FAULT_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FAULT_RECORD_MAGIC 0x46415544554D5021ull /* "FAUDUMP!" в ASCII, для наглядности в hex-дампе */

typedef enum {
    FAULT_TYPE_NONE = 0,
    FAULT_TYPE_HARD = 1,
    FAULT_TYPE_MEM_MANAGE = 2,
    FAULT_TYPE_BUS = 3,
    FAULT_TYPE_USAGE = 4,
    FAULT_TYPE_ASSERT = 5, /* программный VCI_ASSERT(), не аппаратное исключение */
} fault_type_t;

/* Регистры, снятые со стека исключения (см. ARMv7-M ABI: при входе в
 * обработчик автоматически сохраняются r0-r3, r12, lr, pc, xPSR). */
typedef struct {
    uint64_t magic;
    fault_type_t type;
    uint32_t uptime_ms;

    uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;
    uint32_t sp;

    uint32_t cfsr; /* SCB->CFSR: детализация MemManage/Bus/UsageFault */
    uint32_t hfsr; /* SCB->HFSR */
    uint32_t mmfar; /* SCB->MMFAR, адрес, вызвавший MemManage fault */
    uint32_t bfar;  /* SCB->BFAR, адрес, вызвавший BusFault */

    char assert_msg[48]; /* для FAULT_TYPE_ASSERT: файл:строка либо текст */
} fault_record_t;

/* Заполняет запись по «сырым» значениям регистров. Не зависит от железа —
 * значения передаются параметрами, поэтому проверяется тестом на хосте. */
void fault_build_record(fault_record_t *rec, fault_type_t type, uint32_t uptime_ms,
                        const uint32_t stacked[8] /* r0,r1,r2,r3,r12,lr,pc,xpsr */,
                        uint32_t sp, uint32_t cfsr, uint32_t hfsr, uint32_t mmfar,
                        uint32_t bfar);

/* true, если запись похожа на валидный дамп (magic совпал). */
bool fault_record_is_valid(const fault_record_t *rec);

/* Человекочитаемая однострочная сводка (для logger_log_text/консоли). */
size_t fault_format_text(const fault_record_t *rec, char *out, size_t out_cap);

/* --------------------------------------------------------------------------
 * ARM-специфичная инициализация и хранилище .noinit (см. fault.c).
 * ------------------------------------------------------------------------ */

/* Указатель на область .noinit, где хранится дамп между сбросами. Тип
 * определён и здесь доступен на хосте, чтобы main.c/тесты могли работать
 * с той же структурой без #ifdef __arm__ в прикладном коде. */
extern fault_record_t g_fault_dump;

/* Вызывается из main() один раз при старте: если g_fault_dump валиден,
 * отдаёт указатель на него и очищает magic (чтобы не сработать повторно
 * при следующей загрузке); иначе возвращает NULL. */
const fault_record_t *fault_consume_pending_dump(void);

/* Устанавливает обработчики (регистрирует адрес системного сброса и
 * колбэк персистентности, вызываемый ПОСЛЕ заполнения g_fault_dump, но
 * ДО перезагрузки — например, чтобы мигнуть светодиодом). На ARM также
 * переопределяет векторы HardFault_Handler/MemManage_Handler и т.д. */
typedef struct {
    void (*on_fault)(const fault_record_t *rec); /* вызывается до сброса */
    void (*system_reset)(void); /* NVIC_SystemReset(); в тестах — счётчик вызовов */
    uint32_t (*get_uptime_ms)(void);
} fault_ops_t;

void fault_init(const fault_ops_t *ops);

/* Программный ассерт: сохраняет msg (обрезая до sizeof(assert_msg)-1) и
 * выполняет тот же путь, что и аппаратное исключение — колбэк on_fault и
 * system_reset(). Используется макросом VCI_ASSERT в прикладном коде. */
void fault_report_assert(const char *msg);

#define VCI_ASSERT(cond)                                                                     \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            fault_report_assert(__FILE__ ":" VCI_ASSERT_STRINGIFY(__LINE__) " " #cond);       \
        }                                                                                     \
    } while (0)
#define VCI_ASSERT_STRINGIFY(x) VCI_ASSERT_STRINGIFY2(x)
#define VCI_ASSERT_STRINGIFY2(x) #x

#ifdef __cplusplus
}
#endif

#endif /* VCI_DIAG_FAULT_H */
