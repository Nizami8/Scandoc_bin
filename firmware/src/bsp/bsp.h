/*
 * bsp.h — инициализация тактирования, распиновки и светодиодов индикации.
 *
 * Плата по умолчанию — ScanDoc Compact (см. bsp/board_scandoc_compact.h,
 * docs/boards/scandoc_compact.md): MCU по схеме — STM32F446RG (Cortex-M4),
 * 2x SN65HVD234 (CAN1/CAN2), ESP-WROOM-02 (Wi-Fi мост к хосту), без SPI NOR
 * flash и без USB. StarLine Sigma V2 S204 (STM32F105RCT6 + MX25L3233F +
 * TJA1048T, USB-хост, см. bsp/board_sigma_v2_s204.h) — ДРУГОЕ физическое
 * изделие, оставлено доступным как альтернативный, не включённый по
 * умолчанию заголовок.
 *
 * ВАЖНО: низкоуровневый регистровый слой ниже (stm32f105_regs.h,
 * startup_stm32f105.c, конфигурация GPIO через CRL/CRH) реализован для
 * STM32F105 (Cortex-M3, семейство F1) и НЕ является аппаратно корректным
 * для STM32F446 (Cortex-M4, семейство F4, другая карта GPIO/RCC/PWR) —
 * полный порт на F446 не входит в объём текущей правки, см.
 * docs/boards/scandoc_compact.md, раздел "Статус порта прошивки". Тактирование
 * ниже (8 МГц HSE -> 72 МГц SYSCLK) — это F1-модель, реальная плата ScanDoc
 * Compact использует HSE 16 МГц (см. board_scandoc_compact.h) и потребует
 * пересчёта PLL при портировании.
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
