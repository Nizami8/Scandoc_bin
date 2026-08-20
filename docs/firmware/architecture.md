# Архитектура прошивки VCI

## Обзор

Прошивка построена слоями: **BSP → протоколы → задачи RTOS → VCI-Link**.
Windows-сторона (J2534 DLL) общается только через USB CDC и формат кадров
VCI-Link v1; прикладной формат payload описан в
[docs/protocol/vci_link_v1.md](../protocol/vci_link_v1.md).

```
  Хост (J2534 DLL)
        │ USB CDC bulk
        ▼
  task_usb ──► vci_link_decoder ──► q_usb_to_proto
        ▲                              │
        │ q_proto_to_usb               ▼
        └──────── task_protocol ◄── VCI_MSG_*
                      │
        ┌─────────────┼─────────────┐
        ▼             ▼             ▼
   proto/*       task_logger    task_analyzer
   (CAN/K-line)      │               │
        │             ▼               ▼
        │         logger_t      analyzer_*
        ▼
   bsp_can / bsp_uart / bsp_timer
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

## Журнал (`src/log/`)

Producer (протокол, USB, анализатор) пишет TLV-записи в SPSC-кольцо;
**task_logger** осушает кольцо и рассылает по стокам (USB-событие `0xE1`,
UART-мост, flash — последние два опциональны).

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
