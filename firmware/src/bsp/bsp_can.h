/*
 * bsp_can.h — драйвер bxCAN (CAN1/CAN2) поверх proto/can_raw.h.
 *
 * Распиновка (docs/firmware/pinout.md): CAN1 — PA11(RX)/PA12(TX) (основной
 * OBD-II разъём), CAN2 — PB5(RX)/PB6(TX) через AFIO remap (нужен ремап,
 * иначе PB12/PB13 заняты другими функциями на этой плате).
 *
 * Модуль реализует can_raw_ops_t (см. proto/can_raw.h) и является «клеем»
 * между регистрами bxCAN и аппаратно-независимой логикой канала.
 */
#ifndef VCI_BSP_BSP_CAN_H
#define VCI_BSP_BSP_CAN_H

#include "core/vci_types.h"
#include "proto/can_raw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BSP_CAN1 = 0,
    BSP_CAN2 = 1,
    BSP_CAN_COUNT = 2,
} bsp_can_id_t;

/* Возвращает таблицу операций can_raw_ops_t для указанного контроллера
 * (user внутри уже указывает на bsp-контекст этого контроллера — вызывающий
 * код передаёт полученную структуру в can_raw_init() как есть). */
const can_raw_ops_t *bsp_can_get_ops(bsp_can_id_t id);

/* Регистрирует колбэк приёма кадра (вызывается из прерывания FIFO0/FIFO1
 * bxCAN). Кадр сначала должен быть отдан в can_raw_on_rx_frame(). */
typedef void (*bsp_can_rx_cb_t)(void *user, uint32_t id, bool extended, bool rtr,
                                const uint8_t *data, uint8_t dlc);
void bsp_can_set_rx_callback(bsp_can_id_t id, bsp_can_rx_cb_t cb, void *user);

/* Колбэк по ошибкам шины (флаги CAN_RAW_ERRF_* из proto/can_raw.h) и по
 * уходу в bus-off — вызывается из CANx_SCE_IRQHandler. Верхний уровень
 * (task_protocol) в этих колбэках зовёт can_raw_on_hw_error()/
 * can_raw_on_bus_off() для соответствующего can_raw_ctx_t. */
typedef void (*bsp_can_error_cb_t)(void *user, uint32_t err_flags, bool bus_off);
void bsp_can_set_error_callback(bsp_can_id_t id, bsp_can_error_cb_t cb, void *user);

/* Вызывается из векторов CAN1_RX0_IRQHandler/CAN1_SCE_IRQHandler и т.п.
 * (см. bsp/startup_stm32f105.c). */
void bsp_can_irq_rx(bsp_can_id_t id, uint8_t fifo);
void bsp_can_irq_sce(bsp_can_id_t id);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_CAN_H */
