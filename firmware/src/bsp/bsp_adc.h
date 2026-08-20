/*
 * bsp_adc.h — АЦП1 для измерения питания/диагностических линий на плате
 * по умолчанию (ScanDoc Compact, см. bsp/board_scandoc_compact.h,
 * docs/boards/scandoc_compact.md, раздел "ADC").
 *
 * Каналы верифицированы по официальной схеме ScanDoc Compact (лист CPU
 * стр.2/2 + резисторные делители на листе CPU стр.1/2):
 *   - BSP_ADC_CH_VBATT      -> AIN12V (PB1, ADC1_IN9) — делитель от сети
 *     "+12В" после LC-фильтра материнской платы; используется как аналог
 *     измерения Vbatt (штатно — OBD-II пин 16), т.к. отдельного канала
 *     именно на разъём OBD-II на этой плате не найдено;
 *   - BSP_ADC_CH_PROG_VOLTAGE -> НЕ РАЗВЕДЕНО на этой плате. Выделенного
 *     ЦАП/усилителя programming voltage (J2534 SET_PROGRAMMING_VOLTAGE) на
 *     схеме не найдено — TODO(hardware-validation)/возможно не
 *     поддерживается этой платой. Канал оставлен в API для совместимости
 *     с кодом верхнего уровня, bsp_adc_read() для него всегда возвращает 0;
 *   - BSP_ADC_CH_AINU       -> PA4, ADC1_IN4 — выход LDO TPS7A4101 ("+U");
 *   - BSP_ADC_CH_AINK       -> PA6, ADC1_IN6 — сеть KLINE;
 *   - BSP_ADC_CH_AINL       -> PA7, ADC1_IN7 — сеть LLINE;
 *   - BSP_ADC_CH_UREF5V     -> PB0, ADC1_IN8 — опорное напряжение подтяжки
 *     K-line (обратная связь после VT4/R6).
 *
 * ВАЖНО: прежнее допущение (PA0=Vbatt, PA1=prog voltage, из распиновки для
 * StarLine Sigma V2 S204) для ScanDoc Compact НЕВЕРНО — на этой плате
 * PA0/PA1 цифровые сигналы (SW и L10, см. board_scandoc_compact.h), не
 * аналоговые входы.
 *
 * Работает в режиме программного запуска по одному каналу (без DMA — при
 * низкой частоте опроса ~10 Гц (task_analyzer) это не критично).
 */
#ifndef VCI_BSP_BSP_ADC_H
#define VCI_BSP_BSP_ADC_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BSP_ADC_CH_VBATT = 0,        /* AIN12V, PB1 (ADC1_IN9) */
    BSP_ADC_CH_PROG_VOLTAGE = 1, /* не разведено на ScanDoc Compact, всегда 0 */
    BSP_ADC_CH_AINU = 2,         /* PA4 (ADC1_IN4), выход LDO "+U" */
    BSP_ADC_CH_AINK = 3,         /* PA6 (ADC1_IN6), сеть KLINE */
    BSP_ADC_CH_AINL = 4,         /* PA7 (ADC1_IN7), сеть LLINE */
    BSP_ADC_CH_UREF5V = 5,       /* PB0 (ADC1_IN8), опорное подтяжки K-line */
    BSP_ADC_CH_COUNT = 6,
} bsp_adc_channel_t;

void bsp_adc_init(void);

/* Запускает одно преобразование указанного канала и блокирующе (busy-wait
 * EOC, преобразование занимает единицы микросекунд) возвращает код 0..4095.
 * Для BSP_ADC_CH_PROG_VOLTAGE (не разведён на этой плате) всегда 0.
 * При частоте опроса ~10 Гц (task_analyzer) блокировка пренебрежимо мала. */
uint16_t bsp_adc_read(bsp_adc_channel_t ch);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_ADC_H */
