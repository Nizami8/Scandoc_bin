# Архитектура прошивки VCI

## Обзор

Прошивка построена слоями: **BSP → протоколы → задачи RTOS → VCI-Link**.
Плата по умолчанию — **ScanDoc Compact** (STM32F446RG по официальной
схеме, 2× SN65HVD234 CAN-трансивера, ESP-WROOM-02 Wi-Fi мост к хосту, см.
[docs/boards/scandoc_compact.md](../boards/scandoc_compact.md) и
[bsp/board_scandoc_compact.h](../../firmware/src/bsp/board_scandoc_compact.h)).
Другое физическое изделие, **StarLine Sigma V2 S204** (STM32F105RCT6 +
MX25L3233F SPI NOR + TJA1048T dual-CAN трансивер + USB, см.
[docs/boards/starline_sigma_v2_s204.md](../boards/starline_sigma_v2_s204.md)),
остаётся доступно как альтернативный, не включённый по умолчанию заголовок
`bsp/board_sigma_v2_s204.h`.

> **Архитектурное несоответствие.** Реальный MCU ScanDoc Compact —
> STM32F446RG (Cortex-M4), а весь низкоуровневый регистровый слой ниже
> (`stm32f105_regs.h`, `startup_stm32f105.c`, `CRL`/`CRH`/`AFIO_MAPR`)
> по-прежнему реализован для STM32F105 (Cortex-M3). Схема данных и
> распиновка ниже верны, но полный порт регистрового слоя на F446 не
> выполнен — см. [docs/boards/scandoc_compact.md](../boards/scandoc_compact.md),
> раздел «Статус порта прошивки», для чек-листа.

На ScanDoc Compact **нет ни SPI NOR flash, ни нативного USB** (см.
`BOARD_HAS_SPI_FLASH`/`BOARD_HAS_USB` в `board_scandoc_compact.h`) —
соответствующий код в `main.c`/`bsp_spi.c` собирается условно. Хост-канал
на этой плате — **UART1**, напрямую и/или через Wi-Fi мост ESP-WROOM-02;
интеграция этого канала на уровне задач (замена `task_usb.c`) не
реализована в текущей правке, диаграмма ниже описывает существующий (USB
CDC based) поток данных, унаследованный от Sigma V2 S204, который
компилируется, но требует доработки для реального хоста ScanDoc Compact.

**ESP8266, в отличие от прежнего допущения по Sigma V2 S204, в
архитектуре ScanDoc Compact участвует** — на материнской плате
установлен ESP-WROOM-02 (см. `BOARD_HAS_ESP8266`), подключённый к USART1.
Это подтверждает связь с дампами Wi-Fi⇄UART моста "tcpuart" в корне
репозитория и `docs/analysis/` (см. заголовок `docs/analysis/README.md`):
это, по всей видимости, та же материнская плата, разобранная с другой
стороны (со стороны ESP, а не STM32).

```
  Хост (J2534 DLL, Windows)
        │  J2534 PassThru API
        ▼
  host/j2534dll ──trace log──► host/tools (анализ, отчёты)
        │  VCI-Link v1
        │  USB CDC bulk (унаследованный транспорт — см. оговорку выше;
        │  на ScanDoc Compact физически нет USB, реальный транспорт
        │  UART1 напрямую и/или через ESP-WROOM-02 Wi-Fi мост)
        ▼
  task_usb ──► vci_link_decoder ──► q_usb_to_proto
        ▲                              │
        │ q_proto_to_usb               ▼
        └──────── task_protocol ◄── VCI_MSG_*     STM32F446RG
                      │                             (ScanDoc Compact,
        ┌─────────────┼─────────────┐                BSP пока F105-слой)
        ▼             ▼             ▼
   proto/*       task_logger    task_analyzer
   (CAN/K-line)      │               │
        │             ▼               ▼
        │         logger_t      analyzer_*
        │             │
        │             ├──► USB CDC (событие 0xE1; на ScanDoc Compact
        │             │    физически недоступно, BOARD_HAS_USB=0)
        │             └──► flash_log_ring ──► SPI NOR (BOARD_HAS_SPI_FLASH=0
        │                  на ScanDoc Compact — сток лога отключён на этой плате)
        ▼
   bsp_can ──► 2x SN65HVD234 ──► CAN1 / CAN2 (CAN2 на ScanDoc Compact
               возможно физически подключён к K-line/L-line, см. board doc)
   bsp_uart (K-line=USART3, L-line=UART5, хост=USART1) / bsp_timer
```

## Ядро ОС (`src/os/`)

По умолчанию используется **кооперативный планировщик** `OS_PORT_BAREMETAL`
(`os_baremetal.c` + `os_ctx_arm.c` на цели, `os_ctx_posix.c` в хост-тестах).
FreeRTOS подключается макросом `OS_PORT_FREERTOS=1` (исходники не вендорятся).

Микросекундные часы: `os_port_time_us()` → TIM2 (`bsp_timer.c`).

## Глобальное состояние (`tasks/app.c`)

Структура `vci_app_t` содержит:

- декодер USB (`vci_link_decoder_t`);
- массив каналов `vci_channel_t` (см. `proto/channel.h`);
- logger, watchdog, vbatt, analyzer по каналам;
- очереди `q_usb_to_proto` / `q_proto_to_usb` для кадров VCI-Link.

## Канал J2534 (`proto/channel.c`)

На каждый `PassThruConnect` выделяется слот с:

- фильтрами J2534 (`proto/filters.c`);
- очередью входящих `vci_msg_small_t` для `EVT_MSG_RX`;
- стеками CAN/ISO-TP или K-line в зависимости от `protocol_id`.

## Журнал (`src/log/`, `src/storage/`)

Producer (протокол, USB, анализатор) пишет TLV-записи в SPSC-кольцо;
**task_logger** осушает кольцо и рассылает по стокам:

- **USB** (событие `0xE1`, `task_usb_logger_sink`) — основной поток лога
  на Sigma V2 S204; на ScanDoc Compact физически недоступен
  (`BOARD_HAS_USB=0`), но код сборки не удалён (см. `main.c`);
- **SPI NOR** (`storage/flash_log_ring.c` через `task_logger_flash_sink`)
  — энергонезависимый кольцевой сток, включается в `main.c` только если
  при старте подтверждён JEDEC ID флеш-чипа И плата имеет
  `BOARD_HAS_SPI_FLASH=1` (на ScanDoc Compact флеш физически не найдена
  на схеме — сток условно выключен через `#if BOARD_HAS_SPI_FLASH`, см.
  `bsp_spi.c`/`main.c`);
- UART-мост (`logger_sinks_t.uart_bridge_write`) — драйвер это
  поддерживает, но ни на одной из двух плат сейчас не подключён к этому
  полю логгера: на Sigma V2 S204 нет ESP8266 физически, а на ScanDoc
  Compact ESP8266 есть (см. `bsp/board_scandoc_compact.h`,
  `BOARD_HAS_ESP8266`), но задачно-уровневая интеграция UART1 как стока
  лога/транспорта VCI-Link не реализована в текущей правке (см.
  `docs/boards/scandoc_compact.md`, «Статус порта прошивки»).

Формат записи — см. [log_format.md](log_format.md).

## Анализатор (`src/diag/analyzer.c`)

Накапливает статистику без вмешательства в обмен: битрейт, ISO-TP FC,
латентность запрос–ответ, tester-present, карты CAN ID и UDS SID/NRC.
Сериализация — TLV, см. [parameter_derivation.md](parameter_derivation.md).

## Сторожевой таймер (`src/diag/watchdog.c`)

Логика мониторинга heartbeat задач проверяется на хосте; аппаратный IWDG
подключается через `watchdog_ops_t` в BSP — **TODO(hardware-validation)**.

## Память

Текущие лимиты рассчитаны на STM32F105RCT6 (64 КiB SRAM, платформа
Sigma V2 S204); у реального MCU ScanDoc Compact STM32F446RG SRAM больше
(128 КiB), так что запас есть, но цифры ниже не пересчитывались под F446
специально — правьте вместе с портом регистрового слоя (см.
`docs/boards/scandoc_compact.md`). Прошивка собирается с:

- `VCI_MAX_CHANNELS=2`
- `VCI_ISOTP_MAX_LEN=256`
- `OS_ARENA_BYTES=16384`
- `VCI_LOG_RING_BYTES=4096`

При необходимости больших ISO-TP сообщений увеличивайте буферы только после
оценки `.map` / `arm-none-eabi-size`.
