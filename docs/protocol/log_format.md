# Формат бинарного лога VCI (`.vlog`) и метод корреляции TIME_SYNC

Статус: **авторитетная спецификация**. Пишущая сторона — `host/common/src/vci_trace.c`
(реализует API `host/common/include/vci_trace.h`). Читающая сторона —
`host/tools/vci_log.py`. Обе стороны этого репозитория обязаны соответствовать
данному документу побайтно.

Каждый запуск `host/j2534dll` или `host/j2534shim` (при включённом логировании,
по умолчанию включено) создаёт до трёх файлов:

| Файл | Содержимое |
| --- | --- |
| `<prefix>-<pid>-<ts>.log` | человекочитаемый текстовый лог (см. §5) |
| `<prefix>-<pid>-<ts>.vlog` | бинарный лог этого процесса (DLL или shim), формат ниже |
| `<prefix>-<pid>-<ts>.dev.vlog` | записи, присланные устройством как есть (`EVT_LOG_RECORD`), тот же контейнер, `source = VCI_LOG_SOURCE_DEVICE` |

`vci_log.py` умеет читать любую комбинацию этих файлов и сводить их на одну
временную шкалу (см. §6).

## 1. Соглашения

* Little-endian всюду, как и в VCI-Link v1.
* Все текстовые поля — UTF-8 без завершающего нуля, с явной длиной.
* `size_t`-подобные поля на проводе/в файле — фиксированно `u32`, если не
  указано иное.

## 2. Заголовок файла (64 байта, `VCI_LOG_HEADER_SIZE`)

```
offset  size  поле
0       8     magic            = "VCILOG1\0" (VCI_LOG_MAGIC + завершающий 0)
8       4     version          = 1  (VCI_LOG_VERSION)
12      4     endian_mark      = 0x04030201 (для самопроверки порядка байт при чтении)
16      4     source           = VCI_LOG_SOURCE_{DEVICE=1, DLL=2, SHIM=3, TOOL=4}
20      4     header_len       = 64 (позволяет расширение формата в будущих версиях)
24      8     t0_mono_us       монотонные мкс (vci_mono_us()) в момент создания лога
32      8     t0_wall_ns       календарные наносекунды UTC с эпохи Unix, соответствующие t0_mono_us
40      4     pid              идентификатор процесса-писателя
44      4     reserved0        = 0
48      16    producer         имя компонента, NUL-дополненное ASCII ("j2534dll", "j2534shim",
                                "vci-device", "vci_sim.py", ...)
```
Итого 64 байта. Абсолютное календарное время любой записи с полем `t_us`
вычисляется как:
```
wall_ns(record) = t0_wall_ns + (record.t_us - t0_mono_us) * 1000
```

## 3. Записи

После заголовка файл — поток записей переменной длины:

```
offset 0   u16  rec_type    (VCI_REC_* из vci_trace.h)
offset 2   u16  rec_flags   (зарезервировано, 0)
offset 4   u32  rec_len     длина ТЕЛА записи в байтах (не считая этих 16 байт заголовка записи)
offset 8   u64  t_us        монотонные мкс писателя (та же шкала, что t0_mono_us в заголовке файла)
offset 16  ...  body[rec_len]
```
Заголовок записи — 16 байт. Парсер, встретивший неизвестный `rec_type`,
обязан пропустить `rec_len` байт тела и продолжить (совместимость вперёд).

### 3.1 Общий формат аргумента (используется в API_ENTER / API_EXIT)

```
u16 tag        (VCI_ARG_* из vci_trace.h)
u8  name_len
u8  name[name_len]     имя параметра в исходном коде J2534, ASCII, напр. "ChannelID"
u32 value_len
u8  value[value_len]
```
Раскладка `value` зависит от `tag`:

| tag | значение `value` |
| --- | --- |
| `VCI_ARG_U32`, `HEX32`, `ERROR`, `PROTOCOL`, `IOCTL`, `FILTER_TYPE`, `CONNECT_FLAGS`, `RX_STATUS`, `TX_FLAGS`, `VOLTAGE`, `TIMEOUT`, `NUM_MSGS` | 4 байта, `u32` LE — сырое число. Символическое имя (`"CAN"`, `"ERR_TIMEOUT"`, флаги через `\|`) восстанавливается инструментом по тем же таблицам, что в `host/common/src/vci_symbols.c` (Python-зеркало — `vci_decode.py::J2534_*`) |
| `VCI_ARG_PTR` | 8 байт, `u64` — само значение указателя (только для диагностики "NULL или не NULL", реальный адрес процесса не переносит смысловой нагрузки) |
| `VCI_ARG_STR` | `value_len` байт текста как есть (UTF-8) |
| `VCI_ARG_BYTES` | `value_len` байт сырых данных (может быть обрезано, если превышает бюджет `VCI_TRACE_ARG_MAX` на вызов — обрезание не помечается отдельно, длина в `value_len` всегда истинная записанная длина) |
| `VCI_ARG_MSG` | одно wire-сообщение `PASSTHRU_MSG` (24-байтный заголовок + `data`, см. `vci_link_v1.md` §3) |
| `VCI_ARG_MSG_ARRAY` | `u32 count` + `count ×` wire `PASSTHRU_MSG` |
| `VCI_ARG_SCONFIG_LIST` | `u32 count` + `count × (u32 parameter_id, u32 value)` |
| `VCI_ARG_SBYTE_ARRAY` | `u32 length` + `length` байт |

### 3.2 `VCI_REC_API_ENTER` (0x0001)

```
u32 api_id        (VCI_API_* из vci_symbols.h)
u32 thread_id
u32 call_seq       уникальный номер вызова (монотонный счётчик vci_trace), связывает
                    ENTER с соответствующим EXIT независимо от чередования потоков
u16 arg_count
u16 reserved (0)
arg_count × аргумент (§3.1)   — входные параметры вызова
```

### 3.3 `VCI_REC_API_EXIT` (0x0002)

```
u32 api_id
u32 thread_id
u32 call_seq        (совпадает со значением в соответствующем ENTER)
u32 status           код возврата J2534
u64 duration_ns       время выполнения вызова (t_exit_ns - t_enter_ns)
u16 arg_count
u16 reserved (0)
arg_count × аргумент (§3.1)   — выходные параметры (например, *pDeviceID, *pNumMsgs)
```

### 3.4 `VCI_REC_LINK_TX` / `VCI_REC_LINK_RX` (0x0010 / 0x0011)

Сырые байты одного кадра VCI-Link целиком (sync..CRC), без интерпретации.
Пишется только при `log_raw_frames = 1`.
```
u8 frame[rec_len]
```

### 3.5 `VCI_REC_MSG_TX` / `VCI_REC_MSG_RX` (0x0020 / 0x0021)

Декодированное сообщение шины (то, что видит/отправляет J2534 API):
```
u32 channel_id
wire PASSTHRU_MSG   (см. vci_link_v1.md §3)
```

### 3.6 `VCI_REC_TIME_SYNC` (0x0030)

```
u64 host_t0_us
u64 dev_rx_us
u64 dev_tx_us
u64 host_t3_us
i64 offset_us     ((dev_rx_us - host_t0_us) + (dev_tx_us - host_t3_us)) / 2
u64 rtt_us        (host_t3_us - host_t0_us) - (dev_tx_us - dev_rx_us)
```
(`i64` — знаковое 64-битное целое, little-endian, дополнение до двух).

### 3.7 `VCI_REC_TEXT` (0x0040)

```
u32 level     (vci_log_level: 0=off..4=trace; фактически при записи всегда 1..4)
u32 text_len
u8  text[text_len]
```

### 3.8 `VCI_REC_CONFIG` (0x0050)

Снимок параметров, прочитанных/установленных через `IOCTL(GET_CONFIG/SET_CONFIG)`:
```
u32 channel_id
u32 ioctl_id       (GET_CONFIG=1 или SET_CONFIG=2)
u32 count
count × (u32 parameter_id, u32 value)
```

### 3.9 `VCI_REC_VBATT` (0x0060)

```
u32 device_id
u32 millivolts
```

### 3.10 `VCI_REC_ERROR` (0x0070)

```
u32 code
u32 text_len
u8  text[text_len]
```

### 3.11 `VCI_REC_ANALYZER` (0x0080)

```
u32 channel_id
u32 tlv_len
u8  tlv[tlv_len]      см. §4 "TLV анализатора"
```

### 3.12 `VCI_REC_DEVICE_META` (0x0090)

Свободная метаинформация (например, версия прошивки, серийный номер),
записывается один раз при создании лога:
```
u32 text_len
u8  text[text_len]
```

## 4. TLV анализатора

Используется внутри `ANALYZER_QUERY`/`EVT_ANALYZER_UPDATE` (VCI-Link v1,
§4.17 и §5.4) и внутри `VCI_REC_ANALYZER`. Последовательность записей:
```
u16 metric_id
u16 value_len
u8  value[value_len]
```
Стандартные `metric_id` (все значения — `u32` LE, если не указано иное):

| metric_id | смысл |
| --- | --- |
| 1 | `bus_load_percent_x100` — загрузка шины, проценты × 100 |
| 2 | `bitrate_detected_bps` — определённая фактическая скорость |
| 3 | `crc_errors` — счётчик ошибок CRC на линии |
| 4 | `stuff_errors` — ошибки бит-стаффинга (CAN) |
| 5 | `frames_total` | всего кадров с момента CONNECT |
| 6 | `frames_error` | кадров с ошибками |
| 7 | `iso_tp_bs_observed` | наблюдаемый Block Size ISO-TP |
| 8 | `iso_tp_stmin_us_observed` | наблюдаемый STmin, мкс |
| 9 | `p1_max_us_observed` | наблюдаемое время между байтами ответа ЭБУ (K-line) |
| 10 | `p3_min_us_observed` | наблюдаемая пауза перед новым запросом |

Инструмент, встретивший неизвестный `metric_id`, обязан его пропустить
(`value_len` байт) и продолжить разбор.

## 5. Текстовый лог (`.log`)

Формат — одна строка на событие, для чтения человеком и `grep`:
```
HH:MM:SS.mmmmmm [tid=NNNNN] LEVEL  PassThruXxx(arg1=..., arg2=...) => STATUS  (duration=NN.NNN ms)
```
Время — календарное UTC с микросекундной точностью, `tid` — `vci_thread_id()`.
Аргументы печатаются с использованием тех же символических таблиц, что в
бинарном логе (`vci_symbols.c`). Пример:
```
14:02:11.118453 [tid=18832] TRACE PassThruConnect(DeviceID=1, ProtocolID=ISO15765, Flags=CAN_29BIT_ID, BaudRate=500000) => STATUS_NOERROR  (duration=1.204 ms)
14:02:11.119901 [tid=18832] TRACE PassThruStartMsgFilter(ChannelID=1, FilterType=FLOW_CONTROL_FILTER, Mask=[hex 8 байт], Pattern=[hex 8 байт], FlowControl=[hex 8 байт]) => STATUS_NOERROR filterId=1 (duration=0.812 ms)
```
Текстовый лог — производная информация для человека; при разборе
инструментами (`vci_log.py`) авторитетным источником всегда является
бинарный `.vlog`.

## 6. Корреляция TIME_SYNC и сведение хост/девайс-логов на одну шкалу

Цель — по записям `.vlog` (хост, монотонные мкс хоста) и `.dev.vlog`
(устройство, монотонные мкс устройства с момента его загрузки) построить
единую временную шкалу для отчёта.

Алгоритм `vci_log.py` (`merge_timeline`):

1. Прочитать все записи `VCI_REC_TIME_SYNC` из хост-лога — каждая даёт пару
   `(host_time_us, offset_us)`, где `host_time_us = (host_t0_us + host_t3_us) / 2`
   (среднее между отправкой запроса и получением ответа — приблизительный
   момент, которому соответствует измеренный `offset_us`).
2. Точки `(host_time_us, offset_us)` сортируются по времени и образуют
   кусочно-линейную функцию `offset(t)`. Для устройства без TCXO точность
   монотонных часов STM32F105 (внутренний RC или внешний кварц + PLL)
   достаточна, чтобы линейной интерполяции между соседними точками (период
   между `TIME_SYNC` — 5 секунд по умолчанию) хватало для метрологии на
   уровне десятков-сотен микросекунд.
3. Для произвольной метки времени устройства `dev_us` (взятой из
   `PASSTHRU_MSG.timestamp_us`, тела `EVT_STATUS`, либо из `t_us` записи в
   `.dev.vlog`) находится "эквивалент хоста":
   ```
   host_equiv_us(dev_us) = dev_us - offset(t)   где t выбирается методом
                            обратной интерполяции (ищем host_time, при
                            котором offset(host_time) даёт согласованный dev_us)
   ```
   Практическая реализация в `vci_log.py` использует прямую интерполяцию по
   индексу ближайших по времени точек синхронизации (без итеративного
   решения) — с учётом того, что между соседними `TIME_SYNC` дрейф часов
   STM32F105 пренебрежимо мал по сравнению с интервалом 5 с.
4. `host_equiv_us` переводится в абсолютное календарное время по формуле
   из §2 с использованием `t0_wall_ns`/`t0_mono_us` хостового лога.
5. Итоговая единая шкала — список событий `(wall_time, source, rec_type, ...)`,
   отсортированный по времени; при равенстве метки времени порядок
   "хост ENTER → устройство → хост EXIT" сохраняется стабильной сортировкой
   по порядку появления в исходных файлах.

Если `TIME_SYNC` в логе отсутствует (например, лог собран только на
устройстве без хоста), `vci_log.py` выводит предупреждение и использует
устройство-локальную шкалу без пересчёта.
