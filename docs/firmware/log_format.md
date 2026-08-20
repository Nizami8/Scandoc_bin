# Формат журнала устройства

Записи на устройстве используют **собственный TLV-формат** (`src/log/logger.c`),
отличный от контейнера `.vlog` на хосте. Хост получает сырые байты через
событие VCI-Link `EVT_LOG_RECORD (0xE1)` и складывает их в `.dev.vlog`
(см. [docs/protocol/log_format.md](../protocol/log_format.md), § device records).

## Заголовок записи (18 байт)

| Смещение | Поле | Описание |
| --- | --- | --- |
| 0 | magic | `0xB5` (`LOG_RECORD_MAGIC`) |
| 1 | type | `log_record_type_t` |
| 2 | channel_id | 0..N-1 или `0xFF` |
| 3 | direction | `vci_direction_t` |
| 4 | bus_flags | `LOG_BUS_FLAG_*` |
| 5 | reserved | 0 |
| 6 | seq u16 | монотонный номер |
| 8 | timestamp_us u64 | `os_time_us()` |
| 16 | payload_len u16 | длина данных |

После заголовка: `payload[payload_len]` + **CRC16** (2 байта).

CRC считается по байтам `[1 .. 17+payload_len)` — без magic и без поля crc
(см. `log_record_encode()`).

## Типы записей

| type | Имя | Содержимое payload |
| --- | --- | --- |
| 1 | BUS_FRAME | сырые байты кадра шины |
| 2 | HOST_MSG | кадр VCI-Link (опционально) |
| 3 | TEXT | UTF-8 строка |
| 4 | ANALYZER | TLV анализатора |
| 5 | FAULT | текст/бинарь fault dump |
| 6 | TIME_SYNC | маркер синхронизации |

## Кольцо в RAM

- SPSC `vci_ring_t`, ёмкость задаётся в `main.c` (`VCI_LOG_RING_BYTES`);
- переполнение → `records_dropped++`;
- consumer — **task_logger** (`logger_drain()`).

## Стоки

| Сток | Управление |
| --- | --- |
| USB CDC | `LOG_CONTROL`, `logger_set_sink_enabled()` |
| UART2 | выключен по умолчанию |
| Flash | включён по умолчанию, запись — **TODO(hardware-validation)** |

## TIME_SYNC и корреляция с хостом

Команда VCI-Link `TIME_SYNC` описана в протоколе; алгоритм сведения логов —
[docs/protocol/log_format.md](../protocol/log_format.md), §6.
