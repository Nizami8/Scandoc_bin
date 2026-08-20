# Архитектура прошивки VCI

## Обзор

Прошивка построена слоями: **BSP → протоколы → задачи RTOS → VCI-Link**.
Целевая плата — **StarLine Sigma V2 S204** (STM32F105RCT6 + MX25L3233F SPI
NOR + TJA1048T dual-CAN трансивер, см.
[docs/boards/starline_sigma_v2_s204.md](../boards/starline_sigma_v2_s204.md)
и [bsp/board_sigma_v2_s204.h](../../firmware/src/bsp/board_sigma_v2_s204.h)).
Windows-сторона (J2534 DLL) общается только через **USB CDC** и формат
кадров VCI-Link v1; прикладной формат payload описан в
[docs/protocol/vci_link_v1.md](../protocol/vci_link_v1.md).

**ESP8266 в этой архитектуре не участвует** — на плате Sigma V2 S204 его
физически нет. Дампы ESP8266 в корне репозитория и `docs/analysis/` — это
отдельный, несвязанный артефакт (см. заголовок `docs/analysis/README.md`).

```
  Хост (J2534 DLL, Windows)
        │  J2534 PassThru API
        ▼
  host/j2534dll ──trace log──► host/tools (анализ, отчёты)
        │  VCI-Link v1
        │  USB CDC bulk
        ▼
  task_usb ──► vci_link_decoder ──► q_usb_to_proto
        ▲                              │
        │ q_proto_to_usb               ▼
        └──────── task_protocol ◄── VCI_MSG_*     STM32F105RCT6
                      │                             (Sigma V2 S204)
        ┌─────────────┼─────────────┐
        ▼             ▼             ▼
   proto/*       task_logger    task_analyzer
   (CAN/K-line)      │               │
        │             ▼               ▼
        │         logger_t      analyzer_*
        │             │
        │             ├──► USB CDC (событие 0xE1, основной поток лога)
        │             └──► flash_log_ring ──► MX25L3233F (SPI NOR, кольцевой лог-сток)
        ▼
   bsp_can ──► TJA1048T ──► CAN1 / CAN2 (две физические HS-CAN шины автомобиля)
   bsp_uart / bsp_timer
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

- **USB** (событие `0xE1`, `task_usb_logger_sink`) — основной поток лога,
  включён всегда;
- **SPI NOR MX25L3233F** (`storage/flash_log_ring.c` через
  `task_logger_flash_sink`) — энергонезависимый кольцевой сток, включается
  в `main.c` только если при старте подтверждён JEDEC ID флеш-чипа;
- UART-мост (`logger_sinks_t.uart_bridge_write`) — драйвер это
  поддерживает, но на плате Sigma V2 S204 **не подключён** (там нет
  ESP8266, см. `bsp/board_sigma_v2_s204.h`); поле оставлено на будущее
  (например, отдельный сервисный UART-выход).

Формат записи — см. [log_format.md](log_format.md).

## Анализатор (`src/diag/analyzer.c`)

Накапливает статистику без вмешательства в обмен: битрейт, ISO-TP FC,
латентность запрос–ответ, tester-present, карты CAN ID и UDS SID/NRC.
Сериализация — TLV, см. [parameter_derivation.md](parameter_derivation.md).

## Сторожевой таймер (`src/diag/watchdog.c`)

Логика мониторинга heartbeat задач проверяется на хосте; аппаратный IWDG
подключается через `watchdog_ops_t` в BSP — **TODO(hardware-validation)**.

## Память

На STM32F105RCT6 (64 КiB SRAM) прошивка собирается с:

- `VCI_MAX_CHANNELS=2`
- `VCI_ISOTP_MAX_LEN=256`
- `OS_ARENA_BYTES=16384`
- `VCI_LOG_RING_BYTES=4096`

При необходимости больших ISO-TP сообщений увеличивайте буферы только после
оценки `.map` / `arm-none-eabi-size`.
