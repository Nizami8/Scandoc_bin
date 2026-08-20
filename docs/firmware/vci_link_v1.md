# VCI-Link v1 на устройстве

**Авторитетная спецификация** транспортного и прикладного уровня находится в
репозитории хоста:

→ [docs/protocol/vci_link_v1.md](../protocol/vci_link_v1.md)

Реализация на устройстве:

| Компонент | Файл |
| --- | --- |
| Кодек кадров | `firmware/src/core/vci_link.c` |
| Заголовки/типы | `firmware/src/core/vci_link.h` |
| PASSTHRU wire | `firmware/src/core/passthru_msg.c` |
| USB pump | `firmware/src/tasks/task_usb.c` |
| Диспетчер команд | `firmware/src/tasks/task_protocol.c` |

## Кратко о транспорте

```
55 AA | flags | seq u16 | msg_type | payload_len u16 | payload | crc16
```

- CRC-16/CCITT-FALSE по байтам `flags..payload` (см. `core/crc16.c`).
- Ответ: `flags | RESPONSE`, тот же `seq` и `msg_type`.
- События: `flags | EVENT`, собственный счётчик `event_seq` в `vci_app_t`.

Любое изменение формата — **сначала** правка `docs/protocol/vci_link_v1.md`,
затем прошивка и `host/`.

## Реализованные команды (текущая прошивка)

| msg_type | Статус |
| --- | --- |
| OPEN, CLOSE, CONNECT | базовая логика каналов |
| READ_VERSION, TIME_SYNC, SELF_TEST | да |
| LOG_CONTROL, ANALYZER_QUERY, READ_MSGS_CFG | да |
| WRITE_MSGS, FILTER, PERIODIC, IOCTL | stub / NOT_SUPPORTED |
| ENTER_BOOTLOADER | не реализован |

События: `EVT_MSG_RX`, `EVT_LOG_RECORD`, `EVT_STATUS`, `EVT_ANALYZER_UPDATE`.
