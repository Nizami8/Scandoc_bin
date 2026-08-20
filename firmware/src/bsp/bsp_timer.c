#include "bsp/bsp_timer.h"

#include "bsp/bsp.h"
#include "bsp/stm32f105_regs.h"

/* --------------------------------------------------------------------------
 * TIM2 — источник микросекундных монотонных часов.
 * ------------------------------------------------------------------------ */

static volatile uint32_t s_overflow_count;

void bsp_timer_init_clock_source(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;

    /* Тактовая частота таймеров на APB1 удваивается относительно APB1,
     * если делитель APB1 != 1 (RM0008 §7.2): при APB1=36 МГц (/2 от AHB)
     * TIM2CLK = 72 МГц, поэтому PSC=71 даёт ровно 1 МГц (1 тик = 1 мкс). */
    TIM2->PSC = 71u;
    TIM2->ARR = 0xFFFFu;
    TIM2->EGR = TIM_EGR_UG; /* применить PSC/ARR немедленно */
    TIM2->SR = 0u;
    TIM2->DIER = TIM_DIER_UIE;
    TIM2->CR1 = TIM_CR1_URS | TIM_CR1_ARPE | TIM_CR1_CEN;

    NVIC_SetPriority(IRQn_TIM2, 0u); /* наивысший приоритет: часы не должны «отставать» */
    NVIC_EnableIRQ(IRQn_TIM2);
}

vci_time_us_t bsp_timer_now_us(void)
{
    /* Классическая безопасная последовательность чтения 16-битного
     * свободного счётчика + программного счётчика переполнений: читаем
     * счётчик переполнений, потом CNT, потом счётчик переполнений снова —
     * если он изменился (гонка с ISR ровно на границе), повторяем. */
    uint32_t hi1, hi2, lo;
    do {
        hi1 = s_overflow_count;
        lo = TIM2->CNT;
        hi2 = s_overflow_count;
    } while (hi1 != hi2);
    return ((vci_time_us_t)hi2 << 16) | lo;
}

void bsp_timer_irq_update(void)
{
    if (TIM2->SR & TIM_SR_UIF) {
        TIM2->SR &= ~TIM_SR_UIF;
        s_overflow_count++;
    }
}

/* --------------------------------------------------------------------------
 * TIM4 CH2 (PB7) — J1850 input-capture/output-compare. СКЕЛЕТ.
 * ------------------------------------------------------------------------ */

static bsp_timer_capture_cb_t s_j1850_cb;
static void *s_j1850_user;
static uint32_t s_j1850_last_capture;
static bool s_j1850_last_level;

void bsp_timer_j1850_capture_init(bsp_timer_capture_cb_t cb, void *user)
{
    s_j1850_cb = cb;
    s_j1850_user = user;
    s_j1850_last_capture = 0u;
    s_j1850_last_level = false;

    RCC->APB1ENR |= RCC_APB1ENR_TIM4EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;

    /* PB7 как вход с открытым/floating (транссивер J1850 сам подтягивает
     * уровень) — конкретный тип подтяжки уточняется при натурных тестах. */
    volatile uint32_t *crl = &GPIOB->CRL;
    *crl = (*crl & ~(0xFu << 28)) | ((GPIO_MODE_INPUT | GPIO_CNF_IN_FLOATING) << 28);

    TIM4->PSC = 71u; /* 1 МГц, как и TIM2, чтобы длительности были в мкс */
    TIM4->ARR = 0xFFFFu;
    TIM4->CCMR1 = (uint32_t)(0x1u << 8); /* CC2S=01: IC2 привязан к TI2 */
    /* CC2P/CC2NP — захват по обоим фронтам. ТРЕБУЕТ ПРОВЕРКИ НА ЖЕЛЕЗЕ:
     * если эта комбинация не поддерживается конкретной ревизией периферии,
     * нужно переключаться на одно-фронтовый захват с программным свапом
     * полярности между кадрами (см. предупреждение в bsp_timer.h). */
    TIM4->CCER = (1u << 4) /* CC2E */ | (1u << 5) /* CC2P */ | (1u << 7) /* CC2NP */;
    TIM4->DIER |= (1u << 2); /* CC2IE */
    TIM4->EGR = TIM_EGR_UG;
    TIM4->CR1 = TIM_CR1_CEN;

    NVIC_EnableIRQ(IRQn_TIM4);
}

void bsp_timer_j1850_schedule_event(uint32_t delta_us)
{
    /* Используем CC1 (output compare) для программных задержек передачи —
     * канал CC1 свободен, так как приём занимает CC2. */
    const uint32_t target = (TIM4->CNT + delta_us) & 0xFFFFu;
    TIM4->CCR1 = target;
    TIM4->CCMR1 = (TIM4->CCMR1 & ~0xFFu) | 0u; /* CC1S=00: выход */
    TIM4->CCER |= (1u << 0); /* CC1E, генерация только прерывания — линию переключает bsp_timer_j1850_set_line */
    TIM4->DIER |= (1u << 1); /* CC1IE */
    TIM4->SR &= ~(1u << 1);
}

void bsp_timer_j1850_set_line(bool active)
{
    /* Прямое переключение GPIO (не через таймер) — таймер здесь используется
     * только для тайминга, а не для аппаратного формирования сигнала, так
     * как для J1850 VPW длительность импульса зависит от значения бита и не
     * укладывается в фиксированную ШИМ-таблицу output-compare. */
    const uint32_t mask = 1u << 7u; /* PB7 */
    GPIOB->BSRR = active ? mask : (mask << 16);
}

void bsp_timer_irq_j1850(void)
{
    const uint32_t sr = TIM4->SR;
    if (sr & (1u << 2)) { /* CC2IF: захват фронта на линии */
        TIM4->SR &= ~(1u << 2);
        const uint32_t capture = TIM4->CCR2;
        const uint32_t duration = (capture - s_j1850_last_capture) & 0xFFFFu;
        const bool level = ((GPIOB->IDR >> 7) & 0x1u) != 0u;
        s_j1850_last_capture = capture;
        s_j1850_last_level = level;
        if (s_j1850_cb != NULL) {
            s_j1850_cb(s_j1850_user, level, duration, bsp_timer_now_us());
        }
    }
    if (sr & (1u << 1)) { /* CC1IF: сработал запланированный output-compare */
        TIM4->SR &= ~(1u << 1);
    }
    (void)s_j1850_last_level;
}
