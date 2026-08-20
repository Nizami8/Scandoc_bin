# Распиновка прошивки VCI

Плата по умолчанию для этого дерева прошивки — **ScanDoc Compact**
(STM32F446RG по официальной схеме, см.
[`../boards/scandoc_compact.md`](../boards/scandoc_compact.md) и
[`../../firmware/src/bsp/board_scandoc_compact.h`](../../firmware/src/bsp/board_scandoc_compact.h)
— это единая редактируемая таблица пинов, данный файл — читаемое зеркало).

> **Внимание, архитектурное несоответствие.** Реальный MCU ScanDoc
> Compact — STM32F446RG (Cortex-M4), а низкоуровневый регистровый слой
> `firmware/src/bsp/` (`stm32f105_regs.h`, `startup_stm32f105.c`,
> конфигурация GPIO через `CRL`/`CRH`/`AFIO_MAPR`) по-прежнему написан
> для STM32F105 (Cortex-M3). Номера портов/пинов ниже **верны** (взяты
> из официальной схемы), но прошивка в текущем виде компилируется, а не
> электрически корректно исполняется на этой плате — см.
> [`../boards/scandoc_compact.md`](../boards/scandoc_compact.md), раздел
> «Статус порта прошивки», для полного чек-листа необходимого порта.

Альтернативная плата **StarLine Sigma V2 S204** (другое физическое
изделие, STM32F105RCT6 + MX25L3233F + TJA1048T + USB) описана отдельно в
[`../boards/starline_sigma_v2_s204.md`](../boards/starline_sigma_v2_s204.md)
— её распиновка приведена в конце этого документа для сравнения/справки,
но она НЕ подключена по умолчанию (`board_sigma_v2_s204.h`).

## ScanDoc Compact — тактирование

| Параметр | Значение | Источник |
| --- | --- | --- |
| HSE | 16 МГц | ZQ1, лист CPU стр.2/2 схемы |
| LSE | не распаян | PC14/PC15 — обычные GPIO (реле) |
| SYSCLK/APBx | не подтверждено схемой, задаётся прошивкой (сейчас — F1-модель `bsp_clock_init()`, требует пересчёта при F446-порте) | — |

## ScanDoc Compact — SWD

| Сигнал | Пин | Примечание |
| --- | --- | --- |
| SWDIO | PA13 | лист CPU стр.2/2 |
| SWCLK | PA14 | лист CPU стр.2/2 |
| NRST | пин 7 (не GPIO-порт) | локальная RC-цепь, не связана с сетью "RST" (см. ниже) |

## ScanDoc Compact — USB / хост-транспорт

| Сигнал | Пин | Примечание |
| --- | --- | --- |
| — | — | Нативный USB OTG FS **физически невозможен**: PA11/PA12 (единственная USB-совместимая пара на этом корпусе) заняты как CTS_PC/RTS_PC — аппаратное управление потоком UART1, см. ниже |

Хост-транспорт на ScanDoc Compact — **UART1 (USART1)**, напрямую и/или
через Wi-Fi мост ESP-WROOM-02 на материнской плате (см.
`BOARD_HAS_ESP8266`). Полноценная task-уровня интеграция этого UART как
замены `task_usb.c` не реализована в текущей правке (см.
`docs/boards/scandoc_compact.md`, раздел «Статус порта прошивки»).

| Сигнал | Пин STM32 | AF (F446) | Назначение |
| --- | --- | --- | --- |
| TXD_PC | PA9 | AF7 (USART1_TX) | к ESP-WROOM-02 IO1/UART0_TXD |
| RXD_PC | PA10 | AF7 (USART1_RX) | к ESP-WROOM-02 IO3/UART0_RXD |
| CTS_PC | PA11 | AF7 (USART1_CTS) | к ESP-WROOM-02 IO13/UART0_CTS |
| RTS_PC | PA12 | AF7 (USART1_RTS) | к ESP-WROOM-02 IO15/UART0_RTS |

## ScanDoc Compact — SPI / flash

Отсутствует. MX25L3233F (или аналог SPI NOR) не найден ни на одном листе
схемы — `BOARD_HAS_SPI_FLASH=0` в `board_scandoc_compact.h`. Код,
использующий флеш-сток лога (`main.c`, `bsp_spi.c`), собирается условно
через `#if BOARD_HAS_SPI_FLASH`.

## ScanDoc Compact — CAN (2× SN65HVD234)

| Интерфейс | RX | TX | EN/RS | AF (F446) | Примечание |
| --- | --- | --- | --- | --- | --- |
| CAN1 | PB8 | PB9 | PA15 | AF9 | штатная позиция на этом корпусе (на F4 понятия "ремап" нет) |
| CAN2 | PB12 | PB13 | PC9 | AF9 | **см. предупреждение о двойном назначении K/L-line ниже** |

Полярность EN/RS не подтверждена явно на схеме —
`TODO(hardware-validation)`. CAN2 (D5 на схеме) физически подключён к
сетям KLINE/LLINE, а не к паре CANH2/CANL2 разъёма — возможно,
используется как альтернативный дифференциальный K/L-line драйвер, а не
как второй независимый CAN. Не использовать как обычный второй CAN до
прозвонки — подробности в
[`../boards/scandoc_compact.md`](../boards/scandoc_compact.md).

## ScanDoc Compact — K-line / L-line

| Сигнал | Пин STM32 | AF (F446) | Примечание |
| --- | --- | --- | --- |
| TXDK | PC10 | AF7 (USART3_TX) | K-line TX |
| RXDK | PC11 | AF7 (USART3_RX) | K-line RX |
| PULLK | PB15 | GPIO | подтяжка K-line (VT3/VT4) |
| /PULLK | PB3 | GPIO | инверсный вариант подтяжки |
| /RXDK | PC5 | GPIO/ADC | инверсный выход компаратора K-line, `TODO(hardware-validation)` |
| TXDL | PC12 | AF8 (UART5_TX) | L-line TX |
| RXDL | PD2 | AF8 (UART5_RX) | L-line RX |
| PULLL | PB14 | GPIO | подтяжка L-line |

K-line/L-line реализованы дискретной схемой (МОП-транзисторы +
компаратор LM393), а не готовым transceiver IC — `bsp_uart_set_line_k/l()`
временно переключает TX-пин в режим GPIO для 5-бод/fast-init.

## ScanDoc Compact — ADC

| Сигнал | Пин | ADC-канал | Источник |
| --- | --- | --- | --- |
| AINU+ | PA4 | ADC1_IN4 | выход LDO TPS7A4101 ("+U") |
| AINK | PA6 | ADC1_IN6 | сеть KLINE |
| AINL | PA7 | ADC1_IN7 | сеть LLINE |
| UREF5V | PB0 | ADC1_IN8 | опорное подтяжки K-line |
| AIN12V | PB1 | ADC1_IN9 | сеть "+12В"/АКБ (аналог Vbatt) |

Ни одна из этих линий не совпадает с прежним допущением по Sigma V2 S204
(там PA0/PA1 предполагались аналоговыми Vbatt/prog voltage — на ScanDoc
Compact PA0/PA1 цифровые: SW/L10, см. ниже). Выделенного узла для J2534
`SET_PROGRAMMING_VOLTAGE` на схеме не найдено.

## ScanDoc Compact — служебные GPIO и LED

| Сигнал | Пин | Примечание |
| --- | --- | --- |
| SW | PA0 | общая кнопка/режимная линия (не NRST!) |
| WLED | PA2 | единственный LED, управляемый STM32 |
| RST (ESP) | PA3 | программный сброс ESP8266 |
| WAKEUP | PC4 | общая линия с ESP IO16 |

Логические LED (`BSP_LED_STATUS/ACTIVITY/USB/FAULT`) на этой плате все
отображаются на единственный физический WLED (PA2) — см. `bsp.c`.

## ScanDoc Compact — матрица реле и OBD-разъём

Полные таблицы (реле K1–K12, разъём OBD-II по 16 пинам) — см.
[`../boards/scandoc_compact.md`](../boards/scandoc_compact.md), разделы
«Матрица реле» и «Разъём OBD-II» (не дублируются здесь во избежание
рассинхронизации — там же список TODO по неоднозначной топологии).

## Bring-up чек-лист

См. [`../boards/scandoc_compact.md`](../boards/scandoc_compact.md#bring-up-чек-лист-когда-появится-физический-доступ-к-плате).

---

## Справочно: StarLine Sigma V2 S204 (не подключена по умолчанию)

Другое физическое изделие — STM32F105RCT6 + MX25L3233F + TJA1048T + USB,
почти вся распиновка ниже — `TODO(schematic)` допущения (не подтверждены
по схеме, в отличие от ScanDoc Compact выше). Подробности —
[`../boards/starline_sigma_v2_s204.md`](../boards/starline_sigma_v2_s204.md).

| Группа | Сигнал | Пин | Статус |
| --- | --- | --- | --- |
| USB OTG FS | D- / D+ | PA11 / PA12 | подтверждено (единственная пара на этом корпусе) |
| SPI → MX25L3233F | CS / SCK / MISO / MOSI | PA4 / PA5 / PA6 / PA7 | TODO(schematic) |
| CAN1 → TJA1048T канал A | RX / TX | PB8 / PB9 | Ремап на PB8/9 обязателен (PA11/12 заняты USB) |
| CAN2 → TJA1048T канал B | RX / TX | PB12 / PB13 | AFIO по умолчанию |
| UART1 (K-line #1) | TX / RX / L | PA9 / PA10 / PB0 | TODO(schematic) |
| UART2 | TX / RX | PA2 / PA3 | НЕ мост к ESP8266 (ESP8266 на этой плате отсутствует) |
| UART3 (K-line #2) | TX / RX / L | PB10 / PB11 / PB1 | TODO(schematic) |
| LED STATUS/ACTIVITY/USB/FAULT | — | PC13/PC14/PC15/PC12 | TODO(hardware-validation) |

Полные таблицы с методикой и bring-up чек-листом —
[`../boards/starline_sigma_v2_s204.md`](../boards/starline_sigma_v2_s204.md).
