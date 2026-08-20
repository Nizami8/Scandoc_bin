# Распиновка STM32F105RCT6 VCI

Документ описывает **логическую** привязку периферии в `src/bsp/`. Точная
разводка PCB может отличаться — перед серийным использованием сверьте с
реальной платой.

## Тактирование

| Параметр | Значение |
| --- | --- |
| HSE | 8 МГц |
| SYSCLK | 72 МГц |
| APB1 | 36 МГц (CAN, TIM2–7, USB prescaler) |
| APB2 | 72 МГц (USART1, ADC) |
| USB FS | 48 МГц (PLL / 1.5) |

Инициализация: `bsp_clock_init()` в `src/bsp/bsp.c`.

## USB OTG FS (VCI-Link транспорт)

| Сигнал | Пин | Примечание |
| --- | --- | --- |
| DM | PA11 | Device FS |
| DP | PA12 | Device FS |

Стек: `bsp_usb.c` (CDC ACM). VID/PID по умолчанию 0x1209/0x0001 (заглушка).

## CAN (bxCAN)

| Интерфейс | TX | RX | Примечание |
| --- | --- | --- | --- |
| CAN1 (OBD) | PA12* | PA11* | *USB и CAN1 делят порт A — на реальной плате используйте ремап/разводку согласно BOM |
| CAN2 | PB6 | PB5 | AFIO remap, см. `bsp_can.c` |

Логика канала: `can_raw.c` + `bsp_can.c`. **TODO(hardware-validation)**.

## UART / K-line

| UART | TX | RX | Назначение |
| --- | --- | --- | --- |
| USART1 | PA9 | PA10 | K-line #1 + GPIO L-line PB0 |
| USART2 | PA2 | PA3 | Мост ESP8266 (журнал/ Wi-Fi) |
| USART3 | PB10 | PB11 | K-line #2, L-line PB1 |

Управление линиями K/L для 5-baud init: `bsp_uart_set_line_k/l()`.

## ADC

| Канал | Назначение |
| --- | --- |
| ADC1 INx | Vbatt через делитель (~1:5.7) |
| ADC1 INy | Обратная связь programming voltage |

Калибровка делителя — `vbatt_cfg_t` в `diag/vbatt.c`.
**TODO(hardware-validation)**.

## TIM

| Таймер | Назначение |
| --- | --- |
| TIM2 | Микросекундные часы (`os_port_time_us`) |
| TIM4 | J1850 capture/compare (скелет) |

## Светодиоды (`bsp_led_t`)

| LED | Смысл |
| --- | --- |
| STATUS | Мигание supervisor |
| ACTIVITY | Трафик шины |
| USB | Хост сконфигурировал CDC |
| FAULT | Watchdog / fault |

Пины задаются в `bsp_led_init()` (`bsp.c`).

## Идентификация кристалла

96-bit UID: `bsp_get_unique_id()` — для серийника/логов.
