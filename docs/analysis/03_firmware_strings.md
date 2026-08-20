# 03. Строки и символы в прикладной прошивке (`0x11000.bin`)

> Инструмент: [`tools/dumpkit/esp_image.py`](../../tools/dumpkit/esp_image.py)
> (команды `strings` и `mine`). Полный список строк — в
> [`docs/analysis/generated/07_fw_strings_all.txt`](generated/07_fw_strings_all.txt)
> (357 КБ, весь текст, который нашёлся в файле), тематическая выборка — в
> [`docs/analysis/generated/05_fw_strings_mined.txt`](generated/05_fw_strings_mined.txt).
> Воспроизведение: `python3 tools/dumpkit/esp_image.py mine 0x11000.bin --base 0x11000`.
> Факты закреплены тестом
> `TestEspImage.test_known_strings_at_known_offsets` и
> `TestEspImage.test_no_automotive_protocol_strings_in_firmware` в
> [`tools/dumpkit/test_dumpkit.py`](../../tools/dumpkit/test_dumpkit.py).

## 3.1. Сегментная привязка

Как показано в [`01_integrity.md`](01_integrity.md), `0x11000.bin` — это
образ формата esptool v2 (`0xEA`): единственный сегмент `irom0.text`
(смещение в файле `0x10`…`0x8A010`, отображается в исполняемое адресное
пространство ESP8266 с адреса `0x40211010`) плюс вложенный образ `0xE9`
c IRAM/DRAM. Почти все приведённые ниже строки лежат в `irom0.text`
(константы, читаемые прямо из флеш через кэш инструкций), то есть их
файловое смещение совпадает с "плоским" смещением, использованным во всех
таблицах ниже.

## 3.2. Версии, сборка, идентификация платформы

| Строка | Смещение (файл / флеш) | Комментарий |
| --- | --- | --- |
| `20180109-100352/master@cc06a123` | `0x0878B3` / `0x08978B3`\* | полный `build_id`, совпадает с `manifest.json` |
| `20180109100352` | `0x087889` / — | числовая версия сборки, совпадает с `manifest.json.version` |
| `2.2.0-dev(e6d3ebb)` | `0x091D34` / `0x0A2D34` | версия ядра/SDK с хешем коммита (внутри DRAM-сегмента вложенного `0xE9`-образа) |
| `smartjs %u/%d$` | `0x07E6DB` | формат-строка ядра ("smart.js" — рабочее название рантайма до переименования проекта в Mongoose OS) |
| `{"arch": "ESP8266", "cause": %d` | `0x087F4E` | шаблон JSON, отдаваемый при краш-репорте/самодиагностике |
| `esp8266` | `0x08770D` | буквенное имя платформы (совпадает с `manifest.json.platform`) |
| `Firmware ONLY supports ESP8266!!!` | `0x07A7D0` | защитная проверка платформы при линковке/инициализации |
| `fw_id` / `fw_timestamp` / `fw_version` | `0x0876AD` / `0x0876B3` / `0x0876C0` | имена read-only переменных (см. `ro_vars` в [`02_filesystem.md`](02_filesystem.md)) |

\* адреса даны как смещение в файле; соответствующий флеш-адрес получается
сложением с базой `0x11000` (см. `esp_image.py --base 0x11000`).

Совпадение `build_id`/`version` из `manifest.json` со строками внутри
самого бинарника `0x11000.bin` — независимое подтверждение того, что
манифест описывает именно этот бинарный файл, а не был подменён отдельно.

Строка `2.2.0-dev(e6d3ebb)` внешне похожа на типичный для сборок
ESP8266 NONOS SDK / Mongoose формат "`семвер(короткий git-хеш)`", но
git-хеш (`e6d3ebb`) не совпадает с хешем приложения из манифеста
(`cc06a123`) — то есть это, по всей видимости, версия отдельно
подключённой библиотеки (ядро smart.js/Mongoose или сама NONOS SDK), а не
самого приложения `tcpuart`. Точную принадлежность строки без исходников
конкретной версии сборочной системы Cesanta установить нельзя — здесь
приведён только сам факт находки и её смещение.

## 3.3. Диагностические строки времени исполнения (мост UART↔TCP)

Эти форматные строки — прямое доказательство архитектуры приложения
("tcpuart" = прозрачный двусторонний мост UART ⇄ TCP):

| Строка (шаблон) | Смещение (файл) | Смысл |
| --- | --- | --- |
| `UART -> %d -> TCP %d %d` | `0x0879EE` | лог: сколько байт ушло из UART в TCP |
| `UART <- %d <- TCP %d %d` | `0x087A06` | лог: сколько байт пришло из TCP в UART |
| `UART%d configured: %d fc %d/%d` | `0x087A57` | лог инициализации UART (номер, скорость, флаги flow control) |
| `UART init failed` | `0x087A46` | ошибка инициализации UART |
| `Invalid UART number` | `0x087CC5` | проверка допустимого номера UART (0 или 1 для ESP8266) |
| `init_uart` | `0x087A76` | имя функции инициализации (осталось в строковой таблице, не заинлайнено) |
| `UART%d ints %u/%u/%u; rx en %d bytes %u buf %u fifo %u, ovf %u, lcs %u; tx %u %u %u, thr %u; hf %u i 0x%03x ie 0x%03x cts %d` | `0x07E1F2` | подробная диагностика прерываний/буферов UART (счётчики RX/TX FIFO, переполнения, пороги, флаг CTS) — включается уровнем логирования `debug.level >= 3` |
| `Listening on %s (%s)` | `0x087905` | TCP-слушатель поднят (адрес, протокол) |
| `%p Connecting to %s (%s %s %s)` | `0x08797F` | попытка исходящего TCP-соединения (режим `tcp.client`) |
| `%p closed` | `0x087A1E` | соединение закрыто |
| `Connection is closed` | `0x088001` | то же, человекочитаемый вариант |

Эти строки напрямую подтверждают модель работы устройства, описанную
по конфигурации в [`02_filesystem.md`](02_filesystem.md): байты, принятые
по UART, целиком и без интерпретации пересылаются в TCP-соединение и
обратно — то есть это классический **transparent TCP↔serial bridge**, а
не протокольный прокси/парсер команд.

## 3.4. Полный список сконфигурируемых ключей `tcp.*` / `uart.*` (44 уникальных строки)

Извлечено автоматически (`esp_image.py mine`, категория `tcpuart_config`),
полностью совпадает с полями `conf_app_defaults.json`/`conf_app_schema.json`
из [`02_filesystem.md`](02_filesystem.md) — то есть схема конфигурации
из SPIFFS и код обработки конфигурации в прошивке взаимно подтверждают
друг друга:

```
tcp.listener.port                 tcp.listener.tls.cert          tcp.listener.tls.ca_cert
tcp.client.remote_addr            tcp.client.tls.cert            tcp.client.tls.ca_cert
tcp.client.tls.server_name        tcp.client.reconnect_interval
tcp.rexmit.initial_timeout_ms     tcp.rexmit.adaptive
tcp.keepalive.idle                tcp.keepalive.interval         tcp.keepalive.count
tcp.tx_buf_size                   tcp.status_interval_ms

uart.uart_no                      uart.baud_rate                 uart.rx_buf_size
uart.rx_fc_ena                    uart.rx_fifo_full_thresh       uart.rx_fifo_fc_thresh
uart.rx_fifo_alarm                uart.rx_linger_micros          uart.tx_buf_size
uart.tx_fc_ena                    uart.tx_fifo_empty_thresh      uart.tx_fifo_full_thresh
uart.swap_rxcts_txrts             uart.status_interval_ms

misc.beeper.timeout_seconds       misc.beeper.gpio_no
```

Все перечисленные ключи хранятся в прошивке как обычные C-строки
(имена полей для разбора JSON), длины и смещения — в
[`05_fw_strings_mined.txt`](generated/05_fw_strings_mined.txt).

## 3.5. Wi-Fi, сеть, mDNS

Найдены (категории `wifi`, `mdns_hostname`): `wifi.ap.*`/`wifi.sta.*` —
полный набор ключей, совпадающий с `conf_sys_*` (§2.4); строки `station`,
`STA`, `dhcp`, `netmask`; строки `_tcp`, `_udp`, `hostname` — заготовка
под mDNS-объявление (`_service._tcp.local`), но полноценных строк вида
`_http._tcp.local` не обнаружено — mDNS в этой сборке, по всей видимости,
не активирован по умолчанию (нет строки-имени сервиса, только базовые
токены протокола, вероятно statически слинкованные с сетевой библиотекой
независимо от факта использования).

## 3.6. HTTP/сеть — сетевой стек Mongoose

Найден полный набор внутренних символов и форматных строк библиотеки
**Mongoose** (сетевой движок Cesanta, на котором построен HTTP-сервер,
TCP-мост и WebSocket-поддержка): `mg_mgr_init`, `mg_mgr_poll`,
`mg_lwip_tcp_write`, `mg_lwip_accept_cb`, `mg_if_listen_tcp`,
`mg_http_send_file2`, `mg_scan_directory`, `mg_find_index_file`,
`mg_http_multipart_begin/continue`, `mg_connect_ws`, `mg_check_ip_acl` и
десятки других (полный список — строки с `mg_` в
[`07_fw_strings_all.txt`](generated/07_fw_strings_all.txt)). Это означает,
что стек работает **над lwIP** (характерные символы `mg_lwip_*`), с
поддержкой HTTP-раздачи файлов (используется для `index*.html` и
`/update`), WebDAV-методов (`PROPFIND`, `MKCOL`, `DELETE`, `OPTIONS` —
согласуется с `http.enable_webdav: true` из §2.4) и WebSocket
(`Sec-WebSocket*`, `websocket`).

Отдельно найден полноценный **клиентский MQTT-стек** (используемый из
JS-скриптов, а не самим приложением `tcpuart`): строки `MQTT`, `mqtt`,
`mqtts`, порты по умолчанию `:1883`/`:8883`, `clientId`,
`invalid topic`/`invalid message` и т.п. (смещения `0x0884F7`…`0x088513`).
Это востребовано, если для интеграции понадобится **дополнительный
канал телеметрии по MQTT прямо из встроенного JS-движка** без изменения
C-кода — см. рекомендацию в [`04_conclusions.md`](04_conclusions.md).

Собственный облачный протокол Cesanta "**clubby**" присутствует как
отдельный клиент к `api.cesanta.com`/`clubby.cesanta.com` через
WebSocket с суб-протоколом
`Sec-WebSocket-Extensions: clubby.cesanta.com-encoding; in=json; out=ubjson`
(строка `0x0885E5`) — это авторская RPC-система Cesanta для облачного
управления устройствами эры *до* появления в Mongoose OS публичного
`/rpc`-фреймворка (см. ниже §3.7).

## 3.7. Отсутствие современного RPC/`mos`-фреймворка

Важный **отрицательный результат**: строк вида `/rpc`, `RPC.List`,
`Config.Get`, `Config.Set`, `Sys.GetInfo` (характерных для более поздних
версий Mongoose OS с публичным RPC-фреймворком и `mos` CLI поверх него)
**не найдено**. Управление устройством в этой сборке идёт через простые
одноразовые HTTP-эндпоинты, перечисленные в
[`02_filesystem.md`](02_filesystem.md), §2.6 (`/conf/save`, `/conf/current`,
`/ro_vars`, `/reboot`, `/update`), а не через универсальный RPC-канал.
**Практическое следствие:** нельзя рассчитывать на `mos call Config.Set`
или аналоги для этой прошивки "как есть" — только на прямые HTTP-запросы
или на утилиту `mos config-set`, если она поддерживает старый REST-стиль
для данной версии (см. рекомендации в [`04_conclusions.md`](04_conclusions.md)).

## 3.8. Автомобильные диагностические протоколы — целенаправленная проверка

Отдельная категория поиска (`automotive_obd`) целенаправленно проверяла
наличие типичных маркеров автомобильной диагностики: AT-команды ELM327
(`ATZ`, `ATSP`, `ATE0`, …), `OBD`/`OBD-II`, `CAN`/`CANBUS`, `J1850`,
`J1939`, `J2534`, `ISO9141`, `ISO14230`/`KWP2000`, `ISO15765`, CAN ID-подобные
токены (`7E0`…`7EF`, `7DF`), `VIN`, `DTC`, `PID`, `K-line`/`L-line`.

**Результат: ровно одно совпадение**, и это ложное срабатывание:

| Токен | Смещение | Пояснение |
| --- | --- | --- |
| `7E6` | `0x03BB7A` | лежит внутри сегмента `irom0.text` (`0x10`…`0x8A010`), байт после совпадения — `0xFB`, байт перед — `0xC1`; настоящая C-строка была бы завершена нулевым байтом. Это **не строка**, а случайное совпадение с потоком инструкций набора Xtensa (машинный код, а не текст) |

**Вывод: в прошивке `tcpuart` нет ни одной строки, связанной с
автомобильными диагностическими протоколами.** Это ожидаемо и логично:
данный ESP8266-модуль — универсальный Wi-Fi↔UART мост общего назначения
(используется, по всей видимости, для линейки продуктов ScanDoc, но сам
не реализует ни одного автомобильного протокола); вся диагностическая
логика (CAN/ISO-TP/K-line/J1850/UDS) находится по другую сторону UART —
именно её и предстоит реализовать в прошивке STM32F105 этого проекта
(`firmware/src/proto/*`).

## 3.9. Итог по разделу

* Прошивка построена на раннем (до переименования в Mongoose OS)
  рантайме Cesanta **smart.js**, дата сборки **2018-01-09 10:03:52 UTC**,
  git-коммит приложения `cc06a123`, встроенная библиотека/SDK помечена
  `2.2.0-dev(e6d3ebb)`.
* Сетевой стек — Mongoose над lwIP, с HTTP+WebDAV+WebSocket сервером,
  клиентским MQTT в JS-движке и собственным облачным RPC "clubby".
* Нет современного `/rpc`-фреймворка Mongoose OS — управление только
  через простые HTTP-эндпоинты (`/conf/*`, `/reboot`, `/update`).
* Строки, подтверждающие транспортную роль устройства
  (`UART -> %d -> TCP %d %d` и обратная), находятся в открытом виде и
  однозначно описывают режим "прозрачный TCP↔UART мост".
* Целенаправленный поиск автомобильных протокольных маркеров дал ноль
  реальных совпадений — устройство не содержит и не реализует
  диагностических протоколов; вся такая логика должна быть реализована
  на стороне STM32F105.
