/*
 * bsp.h — инициализация тактирования, распиновки и светодиодов индикации.
 *
 * Плата по умолчанию — StarLine Sigma V2 S204 (см. bsp/board_sigma_v2_s204.h,
 * docs/boards/starline_sigma_v2_s204.md): STM32F105RCT6 + MX25L3233F (SPI
 * NOR) + TJA1048T (dual CAN transceiver), хост — USB. Полная распиновка —
 * docs/firmware/pinout.md; здесь только программный интерфейс. Тактирование:
 * 8 МГц HSE -> 72 МГц SYSCLK (PLL x9), APB1/2 — 36/72 МГц, USB OTG FS clock —
 * 48 МГц (PLL/1.5, USBPRE=0).
 */
#ifndef VCI_BSP_BSP_H
#define VCI_BSP_BSP_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Частоты, установленные bsp_clock_init(). Используются другими bsp_*.c
 * для расчёта делителей (UART BRR, таймеры) без повторного вычисления. */
#define BSP_HSE_HZ 8000000u
#define BSP_SYSCLK_HZ 72000000u
#define BSP_AHB_HZ 72000000u
#define BSP_APB1_HZ 36000000u
#define BSP_APB2_HZ 72000000u
#define BSP_USB_HZ 48000000u

typedef enum {
    BSP_LED_STATUS = 0, /* «жив», мигает в основном цикле/задаче супервизора */
    BSP_LED_ACTIVITY,   /* трафик на диагностической шине */
    BSP_LED_USB,        /* соединение с хостом по USB CDC */
    BSP_LED_FAULT,      /* авария/ошибка (см. diag/fault.h) */
    BSP_LED_COUNT,
} bsp_led_t;

/* Настраивает HSE/PLL/PLL2/PLL3, шины AHB/APB1/APB2, USB-клок и Flash
 * latency. Обязательно вызывается первой из main() до любого другого bsp_*. */
void bsp_clock_init(void);

/* Включает тактирование GPIO-портов/AFIO и настраивает пины на плате VCI
 * согласно docs/firmware/pinout.md (UART1/2/3, CAN1/2, ADC-каналы, USB,
 * светодиоды, управление трансиверами K-line/J1850). */
void bsp_pins_init(void);

void bsp_led_init(void);
void bsp_led_set(bsp_led_t led, bool on);
void bsp_led_toggle(bsp_led_t led);

/* Системный сброс (используется diag/watchdog.h, diag/fault.h). */
void bsp_system_reset(void);

/* Уникальный 96-битный идентификатор кристалла (для DEVICE_ID/серийника). */
void bsp_get_unique_id(uint8_t out[12]);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_H */
