# Распиновка STM32F105RCT6 VCI — плата StarLine Sigma V2 S204

Документ описывает **логическую** привязку периферии в `src/bsp/` для
реальной платы, на которой распаян STM32F105RCT6 — модуля
**StarLine Sigma V2 S204** (см. подробности и правовые оговорки в
[`../boards/starline_sigma_v2_s204.md`](../boards/starline_sigma_v2_s204.md)).
Единая редактируемая таблица пинов — заголовок
[`../../firmware/src/bsp/board_sigma_v2_s204.h`](../../firmware/src/bsp/board_sigma_v2_s204.h);
этот файл — читаемое зеркало того же самого, правки вносите **в первую
очередь в `.h`**, а не здесь.

> **Почти все номера GPIO ниже помечены `TODO(schematic)` — они НЕ
> подтверждены по схеме или прощупыванием платы Sigma V2 S204.** Это лучшее
> предположение по типовой разводке STM32F105 Connectivity Line, отправная
> точка для прозвонки (см. чек-лист bring-up в `docs/boards/`), а не факт.

## Состав платы (подтверждено осмотром, см. `docs/boards/`)

| Микросхема | Назначение |
| --- | --- |
| STM32F105RCT6 | MCU, Cortex-M3, USB OTG FS, 2×bxCAN |
| MX25L3233F | SPI NOR flash 32 Мбит/4 МиБ (Macronix) — лог/хранилище |
| TJA1048T | двухканальный HS-CAN трансивер (NXP) — закрывает CAN1 и CAN2 одной микросхемой |

**ESP8266 на этой плате нет.** Дампы ESP8266 в корне репозитория относятся
к отдельному устройству (см. `docs/analysis/README.md`) и не являются
частью архитектуры Sigma V2 S204.

## Тактирование

| Параметр | Значение |
| --- | --- |
| HSE | 8 МГц |
| SYSCLK | 72 МГц |
| APB1 | 36 МГц (CAN, SPI2, TIM2–7, USB prescaler) |
| APB2 | 72 МГц (USART1, SPI1, ADC) |
| USB FS | 48 МГц (PLL / 1.5) |

Инициализация: `bsp_clock_init()` в `src/bsp/bsp.c`.

## USB OTG FS — основной транспорт VCI-Link

| Сигнал | Пин | Примечание |
| --- | --- | --- |
| DM | PA11 | Device FS — **подтверждено** (единственная пара выводов USB на этом корпусе) |
| DP | PA12 | Device FS |

Стек: `bsp_usb.c` (CDC ACM). Это основной и единственный штатный канал
хоста ↔ устройство для Sigma V2 S204 — раньше в проекте ошибочно
предполагался ESP8266 Wi-Fi мост, для этой платы это неверно.

## SPI -> MX25L3233F (лог/хранилище)

| Сигнал | Пин | Примечание |
| --- | --- | --- |
| CS | PA4 | TODO(schematic) |
| SCK | PA5 | TODO(schematic), SPI1 |
| MISO | PA6 | TODO(schematic) |
| MOSI | PA7 | TODO(schematic) |

Драйверы: `bsp_spi.c` (регистровый SPI, ARM-only) +
`storage/mx25l3233f.c` (протокол флеша, аппаратно-независим, юнит-тесты на
хосте) + `storage/flash_log_ring.c` (кольцевой лог-сток). Первая проверка
после прозвонки — прочитать JEDEC ID (команда `0x9F`), должно быть
`0xC2 0x20 0x16`.

## CAN (bxCAN) -> TJA1048T (dual HS-CAN)

| Интерфейс | RX | TX | Примечание |
| --- | --- | --- | --- |
| CAN1 | PB8 | PB9 | AFIO remap CAN1_REMAP=10 — **обязателен**, так как PA11/PA12 заняты USB; TODO(schematic) — конкретные физические пины |
| CAN2 | PB12 | PB13 | Конфигурация AFIO по умолчанию (без ремапа); TODO(schematic) |

TJA1048T — один корпус, два независимых физических уровня HS-CAN (канал A
= CAN1, канал B = CAN2). STB/EN трансивера программно **не управляется**
(предположительно притянут к GND намертво) — TODO(hardware-validation),
см. `BOARD_CAN_STB_CONTROLLED_BY_MCU` в `board_sigma_v2_s204.h`.

Логика канала: `proto/can_raw.c` + `bsp_can.c`. **TODO(hardware-validation)**.

## UART / K-line

| UART | TX | RX | Назначение |
| --- | --- | --- | --- |
| USART1 | PA9 | PA10 | K-line #1 + GPIO L-line PB0 — наличие на этой плате не подтверждено, TODO(schematic) |
| USART2 | PA2 | PA3 | **НЕ мост к ESP8266** на этой плате (ESP8266 физически отсутствует) — опциональный отладочный выход, по умолчанию выключен как сток лога |
| USART3 | PB10 | PB11 | K-line #2, L-line PB1 — TODO(schematic) |

Управление линиями K/L для 5-baud init: `bsp_uart_set_line_k/l()`.

StarLine Sigma — публично описываемая линейка CAN/LIN интерфейсных
модулей; присутствие полноценного K-line интерфейса на конкретной ревизии
S204 не подтверждено и требует физической проверки разъёма/платы.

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

| LED | Смысл | Пин |
| --- | --- | --- |
| STATUS | Мигание supervisor | PC13, TODO(hardware-validation) |
| ACTIVITY | Трафик шины | PC14, TODO(hardware-validation) |
| USB | Хост сконфигурировал CDC | PC15, TODO(hardware-validation) |
| FAULT | Watchdog / fault | PC12, TODO(hardware-validation) |

Пины задаются в `board_sigma_v2_s204.h` и используются в `bsp_led_init()`
(`bsp.c`).

## Идентификация кристалла

96-bit UID: `bsp_get_unique_id()` — для серийника/логов.

## Bring-up чек-лист

См. подробный чек-лист в
[`../boards/starline_sigma_v2_s204.md`](../boards/starline_sigma_v2_s204.md#bring-up-чек-лист).
