#include "bsp/bsp_adc.h"

#include "bsp/board_scandoc_compact.h"
#include "bsp/stm32f105_regs.h"

/* Номера входных каналов ADC1, физически привязанных к bsp_adc_channel_t
 * (см. bsp_adc.h и docs/boards/scandoc_compact.md, раздел "ADC"). Индекс
 * BSP_ADC_CH_PROG_VOLTAGE не используется этой таблицей — канал не
 * разведён на схеме, bsp_adc_read() возвращает 0 без обращения к ADC1. */
static const uint8_t s_adc_channel[BSP_ADC_CH_COUNT] = {
    [BSP_ADC_CH_VBATT] = 9u,     /* ADC1_IN9 = PB1, AIN12V */
    [BSP_ADC_CH_AINU] = 4u,      /* ADC1_IN4 = PA4, AINU+ */
    [BSP_ADC_CH_AINK] = 6u,      /* ADC1_IN6 = PA6, AINK */
    [BSP_ADC_CH_AINL] = 7u,      /* ADC1_IN7 = PA7, AINL */
    [BSP_ADC_CH_UREF5V] = 8u,    /* ADC1_IN8 = PB0, UREF5V */
};

void bsp_adc_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN | RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN;

    /* PA4/PA6/PA7 — аналоговый вход (MODE=00, CNF=00), пин PA5 (K2/реле)
     * не трогаем. */
    GPIOA->CRL &= ~((0xFu << (4u * 4u)) | (0xFu << (6u * 4u)) | (0xFu << (7u * 4u)));
    /* PB0/PB1 — аналоговый вход. */
    GPIOB->CRL &= ~((0xFu << (0u * 4u)) | (0xFu << (1u * 4u)));

    /* Согласно RM0008: ADC clock <= 14 МГц; при APB2=72 МГц берём /6 = 12 МГц. */
    RCC->CFGR = (RCC->CFGR & ~(0x3u << 14)) | (0x2u << 14); /* ADCPRE = /6 */

    ADC1->CR2 = ADC_CR2_ADON;
    /* Калибровка АЦП по методике RM0008: сброс калибровочных регистров,
     * затем запуск калибровки и ожидание завершения. */
    ADC1->CR2 |= (1u << 3); /* RSTCAL */
    for (volatile int i = 0; i < 10; ++i) {
    }
    ADC1->CR2 |= ADC_CR2_CAL;
    for (uint32_t i = 0; i < 1000000u && (ADC1->CR2 & ADC_CR2_CAL) != 0u; ++i) {
    }

    /* 239.5 циклов на каналах 4, 6, 7, 8, 9 — все входят в SMPR2 (она
     * покрывает каналы 0-9, 3 бита на канал, см. RM0008 11.12.5). */
    ADC1->SMPR2 = (0x7u << (3u * 4u)) | (0x7u << (3u * 6u)) | (0x7u << (3u * 7u)) |
                  (0x7u << (3u * 8u)) | (0x7u << (3u * 9u));
    ADC1->SQR1 = 0u; /* одна конверсия в последовательности (L=0) */
}

uint16_t bsp_adc_read(bsp_adc_channel_t ch)
{
    if (ch == BSP_ADC_CH_PROG_VOLTAGE) {
        /* Не разведено на ScanDoc Compact (см. bsp_adc.h) — нет смысла
         * дёргать ADC1 по каналу, которого физически нет. */
        return 0u;
    }
    if (ch >= BSP_ADC_CH_COUNT) {
        return 0u;
    }
    ADC1->SQR3 = s_adc_channel[ch];
    ADC1->CR2 |= ADC_CR2_SWSTART | ADC_CR2_ADON;

    for (uint32_t i = 0; i < 100000u && (ADC1->SR & ADC_SR_EOC) == 0u; ++i) {
    }
    return (uint16_t)(ADC1->DR & 0xFFFu);
}
