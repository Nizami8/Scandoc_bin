/*
 * bsp_timer.h — таймеры общего назначения TIM1..TIM4.
 *
 * Назначение по плате (docs/firmware/pinout.md, docs/firmware/tasks.md):
 *   TIM2 — источник микросекундных монотонных часов os_port_time_us()
 *          (свободный счёт с прескейлером под 1 МГц + счётчик переполнений
 *           по прерыванию обновления, итог 64-битный в слое os);
 *   TIM3 — периодические программные тики (используется os_baremetal.c
 *          опционально) и/или ШИМ индикации;
 *   TIM4 — input-capture/output-compare для J1850 (VPW/PWM), см. proto/j1850.h
 *          — ТРЕБУЕТ ПРОВЕРКИ НА ЖЕЛЕЗЕ;
 *   TIM1 — резерв (например, для более точного тайминга K-line на будущее).
 */
#ifndef VCI_BSP_BSP_TIMER_H
#define VCI_BSP_BSP_TIMER_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Инициализирует TIM2 как источник микросекундных часов: prescaler делает
 * тик = 1 мкс (72 МГц/72), ARR=0xFFFF (свободный счёт), прерывание по
 * обновлению считает переполнения 16-битного счётчика. */
void bsp_timer_init_clock_source(void);

/* Текущее 64-битное значение микросекундных часов (реализация
 * os_port_time_us() для ARM-порта, см. bsp/bsp_timer.c). */
vci_time_us_t bsp_timer_now_us(void);

/* Вызывается из TIM2_IRQHandler. */
void bsp_timer_irq_update(void);

/* --------------------------------------------------------------------------
 * J1850 input-capture/output-compare (TIM4). СКЕЛЕТ, ТРЕБУЕТ ПРОВЕРКИ НА
 * ЖЕЛЕЗЕ — см. предупреждение в proto/j1850.h.
 * ------------------------------------------------------------------------ */
typedef void (*bsp_timer_capture_cb_t)(void *user, bool level, uint32_t duration_us,
                                       vci_time_us_t now_us);

/* Настраивает TIM4 CH2 (PB7 — выбран, чтобы не конфликтовать с CAN2 на
 * PB5/PB6 после AFIO-ремапа, см. docs/firmware/pinout.md) на input capture
 * по обоим фронтам линии J1850. ПРИМЕЧАНИЕ: захват по обоим фронтам одним
 * каналом (CCxP+CCxNP) должен быть проверен на реальном кристалле — если
 * связка недоступна на этой ревизии таймера, нужно использовать пару
 * каналов CH2 (растущий)/доп. канал (падающий) либо EXTI. */
void bsp_timer_j1850_capture_init(bsp_timer_capture_cb_t cb, void *user);

/* Планирует однократное прерывание через delta_us (output compare) —
 * используется j1850_io_t.schedule_event для программного формирования
 * битовых интервалов при передаче. */
void bsp_timer_j1850_schedule_event(uint32_t delta_us);

void bsp_timer_j1850_set_line(bool active);

/* Вызывается из TIM4_IRQHandler. */
void bsp_timer_irq_j1850(void);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_TIMER_H */
