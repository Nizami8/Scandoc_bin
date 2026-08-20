# Выведение параметров связи (анализатор)

Модуль `src/diag/analyzer.c` собирает статистику для последующего анализа
трафика дилерского ПО **без** документации OEM-протокола.

## Источники данных

| Параметр | Источник |
| --- | --- |
| `detected_bus_baud` | `analyzer_feed_bus_baud()` ← CAN/K-line стек |
| ISO-TP BS/STmin | `analyzer_feed_isotp_fc()` ← `isotp_stats_t` |
| Латентность запрос–ответ | `analyzer_on_message()` |
| Tester-present период | SID `0x3E` в `analyzer_on_message()` |
| Карта CAN ID | `analyzer_on_can_frame()` |
| SID/DID/NRC | разбор UDS/KWP в `analyzer_on_message()` |

## Формат TLV (ответ ANALYZER_QUERY / EVT_ANALYZER_UPDATE)

Первый байт блока — `channel_id`. Далее последовательность TLV:

```
u8  tag
u16 len LE
u8  value[len]
```

| tag | Содержимое value |
| --- | --- |
| 0x01 | u32 `detected_bus_baud` |
| 0x02 | u8 fc_seen, u8 bs, u32 stmin_us |
| 0x03 | min/max/sum/count латентности + гистограмма 16×u32 |
| 0x04 | u8 tp_seen, u32 period_ms |
| 0x05 | u16 count + записи (can_id u32, ext u8, frames u32) |
| 0x06 | u16 count + записи SID (sid, has_did, did, pos/neg, NRC[15]) |
| 0x07 | u32 frames_total, requests_total, responses_total |

Сериализация: `analyzer_serialize()`.

## Использование на хосте

1. Запрос `ANALYZER_QUERY` или подписка на `EVT_ANALYZER_UPDATE`.
2. Разбор TLV по таблице выше.
3. Сопоставление с захватом шины в журнале (`LOG_REC_BUS_FRAME`).

Инструменты: `host/tools/vci_params.py` (если доступен в репозитории).

## Ограничения

- Таблицы CAN ID / SID ограничены (`ANALYZER_MAX_CAN_IDS`,
  `ANALYZER_MAX_SID_ENTRIES`); при переполнении считаются `*_overflow`.
- NRC вне известной таблицы попадают в слот «other».

## Пример интерпретации

Если `tag 0x04` показывает `period_ms ≈ 2000` и `tag 0x06` фиксирует частые
`0x3E`, ECU, вероятно, удерживается сессия tester-present дилерским сканером
с типичным интервалом 2 с — это **эвристика**, не замена документации ECU.
