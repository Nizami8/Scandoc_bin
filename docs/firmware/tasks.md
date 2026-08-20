# Задачи RTOS прошивки

Планировщик: **baremetal round-robin** (`src/os/os_baremetal.c`). Задачи
отдают управление через `os_task_yield()` / `os_task_sleep_*()` и
блокирующие очереди.

## Таблица задач

| Задача | Файл | Приоритет | Стек (слова) | Heartbeat |
| --- | --- | --- | --- | --- |
| supervisor | `task_supervisor.c` | REALTIME (40) | 256 | 5000 ms |
| usb | `task_usb.c` | HIGH (32) | 512 | 2000 ms |
| protocol | `task_protocol.c` | ABOVE_NORMAL (24) | 768 | 2000 ms |
| logger | `task_logger.c` | NORMAL (16) | 256 | 5000 ms |
| analyzer | `task_analyzer.c` | LOW (8) | 384 | 5000 ms |

Создание задач — `main.c`; регистрация в watchdog — `task_supervisor_init_watchdog()`.

## supervisor

- опрос `watchdog_poll()` — обновление IWDG только если все задачи живы;
- мигание `BSP_LED_STATUS`;
- индикация USB/FAULT по состоянию канала и watchdog.

## usb

- чтение bulk OUT → `vci_link_decoder_feed()`;
- готовые кадры → очередь `q_usb_to_proto`;
- отправка кадров из `q_proto_to_usb` чанками по 64 байта (`BSP_USB_CDC_MAX_CHUNK`);
- sink журнала `task_usb_logger_sink()` → события `EVT_LOG_RECORD (0xE1)`.

## protocol

- диспетчер VCI-Link: OPEN/CLOSE/CONNECT, READ_VERSION, TIME_SYNC,
  SELF_TEST, LOG_CONTROL, ANALYZER_QUERY, READ_MSGS_CFG;
- ответы с префиксом `u32 status` (J2534);
- push-события `EVT_MSG_RX`, `EVT_STATUS`, `EVT_ANALYZER_UPDATE`;
- **TODO(hardware-validation)**: полный насос WRITE_MSGS, фильтры, periodic,
  IOCTL, опрос CAN/K-line/J1850.

## logger

- единственный consumer SPSC-кольца `logger_t`;
- `logger_drain()` до 16 записей за итерацию;
- доступ к producer сериализован мьютексом `logger_mutex`;
- стоки: USB (`task_usb_logger_sink`, всегда) + SPI NOR MX25L3233F
  (`task_logger_flash_sink` → `storage/flash_log_ring.c`, включается в
  `main.c` только при успешной проверке JEDEC ID флеш-чипа при старте).
  UART-мост поддерживается драйвером логгера, но на плате Sigma V2 S204
  не подключён (ESP8266 в архитектуре этой платы нет, см.
  `bsp/board_sigma_v2_s204.h`).

## analyzer

- каждые 100 ms: обновление Vbatt (заглушка ADC), подкачка параметров в analyzer;
- каждые 1 s: `EVT_STATUS` (uptime, Vbatt);
- каждые 2 s: `EVT_ANALYZER_UPDATE` по активным каналам.

## Очереди и синхронизация

| Объект | Элемент | Размер |
| --- | --- | --- |
| `q_usb_to_proto` | `vci_link_msg_t` | 8 |
| `q_proto_to_usb` | `vci_link_msg_t` | 8 |
| `logger_mutex` | — | один producer сериализован |

## FreeRTOS

При сборке с `OS_PORT_FREERTOS=1` те же entry-point функции (`task_*_run`)
используются как `TaskFunction_t`; приоритеты масштабируются делением на 8
(см. `os_freertos.c`).
