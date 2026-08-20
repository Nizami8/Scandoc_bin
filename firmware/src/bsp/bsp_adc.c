#include "bsp/bsp_adc.h"

#include "bsp/stm32f105_regs.h"

/* Номера входных каналов ADC1, физически привязанных к bsp_adc_channel_t. */
static const uint8_t s_adc_channel[BSP_ADC_CH_COUNT] = {
    [BSP_ADC_CH_VBATT] = 0u,         /* ADC1_IN0 = PA0 */
    [BSP_ADC_CH_PROG_VOLTAGE] = 1u,  /* ADC1_IN1 = PA1 */
};

void bsp_adc_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN | RCC_APB2ENR_IOPAEN;

    /* PA0/PA1 — аналоговый вход. */
    GPIOA->CRL &= ~(0xFFu); /* биты пинов 0 и 1: MODE=00, CNF=00 (analog) */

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

    ADC1->SMPR2 = (0x7u << (3u * 0u)) | (0x7u << (3u * 1u)); /* 239.5 циклов на каналы 0 и 1 */
    ADC1->SQR1 = 0u; /* одна конверсия в последовательности (L=0) */
}

uint16_t bsp_adc_read(bsp_adc_channel_t ch)
{
    if (ch >= BSP_ADC_CH_COUNT) {
        return 0u;
    }
    ADC1->SQR3 = s_adc_channel[ch];
    ADC1->CR2 |= ADC_CR2_SWSTART | ADC_CR2_ADON;

    for (uint32_t i = 0; i < 100000u && (ADC1->SR & ADC_SR_EOC) == 0u; ++i) {
    }
    return (uint16_t)(ADC1->DR & 0xFFFu);
}
