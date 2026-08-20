/*
 * bsp_adc.h — АЦП1 для измерения Vbatt (пин 16 OBD-II) и программирующего
 * напряжения (SET_PROGRAMMING_VOLTAGE).
 *
 * Каналы (docs/firmware/pinout.md): ADC1_IN0 (PA0) — Vbatt через делитель,
 * ADC1_IN1 (PA1) — обратная связь programming voltage (после DAC/усилителя
 * на выходе, если распаян; иначе читает 0).
 *
 * Работает в режиме непрерывного преобразования по программному запуску
 * (без DMA — двух каналов на низкой частоте опроса 10 Гц достаточно и без
 * DMA, что экономит DMA-каналы для будущего использования на UART/CAN).
 */
#ifndef VCI_BSP_BSP_ADC_H
#define VCI_BSP_BSP_ADC_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BSP_ADC_CH_VBATT = 0,
    BSP_ADC_CH_PROG_VOLTAGE = 1,
    BSP_ADC_CH_COUNT = 2,
} bsp_adc_channel_t;

void bsp_adc_init(void);

/* Запускает одно преобразование указанного канала и блокирующе (busy-wait
 * EOC, преобразование занимает единицы микросекунд) возвращает код 0..4095.
 * При частоте опроса ~10 Гц (task_analyzer) блокировка пренебрежимо мала. */
uint16_t bsp_adc_read(bsp_adc_channel_t ch);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_ADC_H */
