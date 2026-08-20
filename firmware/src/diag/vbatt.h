/*
 * vbatt.h — измерение напряжения питания (Vbatt, вывод 16 разъёма OBD-II)
 * и обратной связи по программирующему напряжению (SET_PROGRAMMING_VOLTAGE).
 *
 * Аппаратная часть (сам АЦП) — bsp/bsp_adc.c; этот модуль знает только про
 * коэффициенты делителя напряжения и пороги тревог, поэтому проверяется
 * тестами на хосте на «сырых» кодах АЦП без реального STM32.
 *
 * Делитель Vbatt (типовой для J2534-адаптеров): вход через резистивный
 * делитель ~ 1:5.7 (например 4.7к/1к), чтобы 24 В укладывались в 0..3.3 В
 * АЦП с запасом; коэффициент задаётся в vbatt_cfg_t и калибруется отдельно.
 */
#ifndef VCI_DIAG_VBATT_H
#define VCI_DIAG_VBATT_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t vref_mv;         /* опорное напряжение АЦП, обычно 3300 */
    uint16_t adc_max_code;    /* 4095 для 12-битного АЦП */
    uint32_t divider_num;     /* коэффициент делителя как дробь num/den */
    uint32_t divider_den;     /* millivolts_batt = code * vref * num / (adc_max * den) */

    uint16_t warn_low_mv;     /* тревога: низкое напряжение (разряд АКБ) */
    uint16_t warn_high_mv;    /* тревога: перенапряжение */
    uint16_t crit_low_mv;     /* критично низкое — питание может пропасть */

    uint32_t filter_shift;    /* экспоненциальный фильтр: alpha = 1/2^shift */
} vbatt_cfg_t;

typedef enum {
    VBATT_ALARM_NONE = 0,
    VBATT_ALARM_LOW,
    VBATT_ALARM_CRITICAL_LOW,
    VBATT_ALARM_HIGH,
} vbatt_alarm_t;

typedef struct {
    vbatt_cfg_t cfg;
    uint32_t filtered_mv_q16; /* фильтрованное значение, Q16 для точности EMA */
    uint16_t last_mv;
    uint16_t prog_voltage_mv; /* обратная связь программирующего напряжения */
    vbatt_alarm_t alarm;
    uint32_t alarm_transitions;

    uint16_t min_mv;
    uint16_t max_mv;
} vbatt_ctx_t;

void vbatt_cfg_defaults(vbatt_cfg_t *cfg);
void vbatt_init(vbatt_ctx_t *ctx, const vbatt_cfg_t *cfg);

/* Переводит код АЦП (0..adc_max_code) в милливольты на входе Vbatt по
 * коэффициенту делителя (без фильтрации). */
uint16_t vbatt_code_to_mv(const vbatt_cfg_t *cfg, uint16_t adc_code);

/* Подаёт новый отсчёт АЦП (вызывается из task_analyzer/бсп по таймеру,
 * например 10 Гц). Обновляет экспоненциальный фильтр, min/max, тревоги. */
void vbatt_on_sample(vbatt_ctx_t *ctx, uint16_t adc_code);

/* Отдельный канал АЦП для обратной связи программирующего напряжения
 * (вывод SET_PROGRAMMING_VOLTAGE / IOCTL READ_PROG_VOLTAGE). */
void vbatt_on_prog_voltage_sample(vbatt_ctx_t *ctx, uint16_t adc_code);

uint16_t vbatt_get_mv(const vbatt_ctx_t *ctx);
uint16_t vbatt_get_prog_voltage_mv(const vbatt_ctx_t *ctx);
vbatt_alarm_t vbatt_get_alarm(const vbatt_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* VCI_DIAG_VBATT_H */
