/*
 * bsp_usb.h — минимальный стек USB OTG FS device CDC ACM.
 *
 * Реализует ровно то, что нужно VCI-Link v1 как транспорту: один составной
 * USB-девайс класса CDC ACM (Communication Device Class, Abstract Control
 * Model) с одним bulk IN, одним bulk OUT и одним interrupt IN (уведомления
 * CDC, по классу обязателен, но VCI-Link его не использует содержательно).
 *
 * Особенности реализации:
 *  - без DMA: FIFO читается/пишется по словам через регистры OTG_FS_FIFO(n)
 *    в прерывании — трафика VCI-Link (десятки-сотни КБ/с) для CPU на 72 МГц
 *    достаточно с большим запасом;
 *  - один «в полёте» bulk IN буфer (следующая запись ждёт освобождения) —
 *    task_usb.c поверх этого держит собственную очередь кадров VCI-Link;
 *  - дескрипторы зашиты статически (см. bsp_usb.c), VID/PID — заглушки для
 *    разработки (0x1209/0x0001, диапазон pid.codes для open-source железа);
 *    перед серийным использованием заменить на собственные/приобретённые.
 */
#ifndef VCI_BSP_BSP_USB_H
#define VCI_BSP_BSP_USB_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Максимальный размер одной bulk-транзакции (равен wMaxPacketSize bulk-EP,
 * см. bsp_usb.c). Верхний уровень (tasks/task_usb.c) обязан резать кадры
 * VCI-Link на кусочки такого размера — единственный внутренний буфер
 * bsp_usb_cdc_write() не умеет накапливать больше одного пакета. */
#define BSP_USB_CDC_MAX_CHUNK 64u

void bsp_usb_init(void);

/* true, если хост сконфигурировал устройство (после SET_CONFIGURATION) —
 * практический признак «кабель подключён и драйвер CDC загрузился». */
bool bsp_usb_is_configured(void);

/* Ставит буфер на отправку через bulk IN. Возвращает false, если предыдущая
 * передача ещё не завершена (нужно повторить позже — см. task_usb.c). */
bool bsp_usb_cdc_write(const uint8_t *data, uint32_t len);

/* true, если предыдущая bsp_usb_cdc_write() полностью передана в хост. */
bool bsp_usb_cdc_tx_idle(void);

/* Забирает накопленные в приёмном кольце байты (заполняется в IRQ из bulk
 * OUT). Возвращает фактически прочитанное количество. */
uint32_t bsp_usb_cdc_read(uint8_t *out, uint32_t cap);

/* Вызывается из OTG_FS_IRQHandler. */
void bsp_usb_irq_handler(void);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_USB_H */
