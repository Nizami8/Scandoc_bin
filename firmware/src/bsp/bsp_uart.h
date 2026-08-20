/*
 * bsp_uart.h — драйвер USART1/2/3.
 *
 * ВАЖНО (см. bsp/board_sigma_v2_s204.h и docs/boards/starline_sigma_v2_s204.md):
 * на реальной плате StarLine Sigma V2 S204 ESP8266 ОТСУТСТВУЕТ — прежнее
 * назначение USART2 как «моста к ESP8266» относилось к отдельному
 * заводскому устройству (дампы в docs/analysis/), а не к этой плате.
 * Основной канал хоста для Sigma V2 S204 — USB (см. bsp_usb.c). USART2
 * остаётся в драйвере как опциональный отладочный/зеркальный выход журнала,
 * ВЫКЛЮЧЕННЫЙ по умолчанию (logger_sinks_t.uart_bridge_write не подключается
 * в main.c для этой платы) — не мост, а необязательная резервная линия.
 *
 * Назначение по распиновке (см. docs/firmware/pinout.md,
 * TODO(schematic) для всех линий — не подтверждено для Sigma V2 S204):
 *   USART1 — K-line канал 1 (ISO 9141-2 / ISO 14230-4), K на PA9(TX)/PA10(RX)
 *            через транссивер (L293-подобный K-line buffer), L-линия — GPIO PB0;
 *   USART2 — опциональный отладочный/зеркальный выход (не ESP8266-мост на
 *            этой плате), TX PA2/RX PA3, по умолчанию выключен как сток лога;
 *   USART3 — K-line канал 2 (второй разъём/резерв), TX PB10/RX PB11, L-линия PB1.
 *
 * Для 5-бод/fast init K-line драйвер (proto/kline.c) должен на время
 * инициализации управлять линией напрямую через GPIO, не как UART —
 * bsp_uart_enable(id, false) освобождает TX-пин для bsp_uart_set_line_k().
 */
#ifndef VCI_BSP_BSP_UART_H
#define VCI_BSP_BSP_UART_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BSP_UART1 = 0,
    BSP_UART2 = 1,
    BSP_UART3 = 2,
    BSP_UART_COUNT = 3,
} bsp_uart_id_t;

typedef void (*bsp_uart_rx_cb_t)(void *user, uint8_t byte);

/* data_bits: 8 или 9 (для чётности J2534 требует 9 бит данных + чётность =
 * фактически 8 бит информации, как принято в ISO 9141/14230 реализациях).
 * parity: J2534_PARITY_* из core/j2534_defs.h. */
void bsp_uart_init(bsp_uart_id_t id, uint32_t baud, uint8_t data_bits, uint8_t parity);
void bsp_uart_set_baud(bsp_uart_id_t id, uint32_t baud);

/* Колбэк вызывается из прерывания USARTx на каждый принятый байт. */
void bsp_uart_set_rx_callback(bsp_uart_id_t id, bsp_uart_rx_cb_t cb, void *user);

/* Блокирующая (busy-wait TXE) передача одного байта. Возвращает 0 всегда —
 * сигнатура совместима с kline_io_t.write_byte/vci_link байтовым выводом. */
int bsp_uart_write_byte(bsp_uart_id_t id, uint8_t b);
void bsp_uart_write(bsp_uart_id_t id, const uint8_t *data, uint32_t len);

/* Неблокирующее чтение (если приёмник не работает через прерывание/колбэк). */
bool bsp_uart_read_byte_poll(bsp_uart_id_t id, uint8_t *out);

/* Включает/выключает периферию USART (для передачи TX-пина под битбэнг
 * K-line 5-бод инициализации). При enable=false пин остаётся в режиме
 * GPIO-выхода под управлением bsp_uart_set_line_k(). */
void bsp_uart_enable(bsp_uart_id_t id, bool enable);

/* Прямое управление уровнем K-линии (TX-пин) в режиме битбэнга. */
void bsp_uart_set_line_k(bsp_uart_id_t id, bool high);
/* Прямое управление вспомогательной L-линией (отдельный GPIO). */
void bsp_uart_set_line_l(bsp_uart_id_t id, bool high);

void bsp_uart_flush_rx(bsp_uart_id_t id);

/* Вызывается из векторов USART1_IRQHandler/USART2_IRQHandler/USART3_IRQHandler
 * (см. bsp/startup_stm32f105.c). */
void bsp_uart_irq_handler(bsp_uart_id_t id);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_UART_H */
