# 02. Файловая система SPIFFS (`0xe0000.bin`)

> Инструмент: [`tools/dumpkit/spiffs_extract.py`](../../tools/dumpkit/spiffs_extract.py)
> (использует [`tools/dumpkit/redact.py`](../../tools/dumpkit/redact.py) для
> вычищения секретов). Извлечённые файлы лежат в
> [`docs/analysis/fs_extracted/`](fs_extracted/). Воспроизведение:
> `python3 tools/dumpkit/spiffs_extract.py extract 0xe0000.bin docs/analysis/fs_extracted --redact`.
> Факты закреплены тестами `TestSpiffs`, `TestRedact` в
> [`tools/dumpkit/test_dumpkit.py`](../../tools/dumpkit/test_dumpkit.py).

## 2.1. Формат образа и геометрия

`0xe0000.bin` — образ SPIFFS (SPI Flash File System), встроенной ФС
Mongoose OS для внутренней флеш-памяти. Формат восстановлен "с нуля" (в
проекте нет заголовочных файлов SPIFFS) по структуре самих байтов и
подтверждён внутренним magic-словом и парой независимых алгоритмов сборки
файлов, которые дают одинаковый результат (см. §2.2).

| Параметр | Значение |
| --- | --- |
| Размер образа | 131 072 Б (128 КиБ) |
| Размер логической страницы | 256 Б |
| Размер логического блока | 4096 Б (16 страниц) |
| Страниц под lookup-таблицу на блок | 1 |
| Полезных записей lookup-таблицы на блок | 15 |
| Полезная нагрузка страницы данных | 251 Б (256 − 5 байт заголовка страницы) |
| Всего блоков | 32 (`131072 / 4096`) |
| Занятых блоков | 22 из 32 |
| Magic-слово (смещение `блок + 0xFC`) | `0x0429`, единообразно во всех блоках |
| Ожидаемое значение (`SPIFFS_MAGIC_BASE ^ page_size`) | `0x0429` — **совпадает** |
| Слово по смещению `блок + 0xFE` | `0x0000` во всех блоках |
| Объектов (файлов) в образе | 12 |

Совпадение вычисленного и наблюдаемого magic-слова (`0x0429` в обоих
случаях) — независимое подтверждение того, что параметры `page_size=256`
и `block_size=4096`, заложенные в парсер, верны, а не подобраны "на глаз".

Формат страницы данных: `obj_id:u16 (LE), span_ix:u16 (LE), flags:u8` (5
байт заголовка) + 251 байт полезной нагрузки. Страница с установленным
битом `0x8000` в `obj_id` — это **индексная страница** объекта; при
`span_ix == 0` она также содержит заголовок объекта: `pad(3) + size:u32
(LE) + type:u8 + name[32]`, за которым следует таблица номеров страниц
данных (`u16`, LE, `0xFFFF` — конец/не используется).

## 2.2. Список восстановленных файлов

`python3 tools/dumpkit/spiffs_extract.py list 0xe0000.bin`:

| `obj_id` | Имя файла | Тип | Заявленный размер | Смещение заголовка | Страниц | Оба алгоритма совпали | SHA-1 (первые 16 симв.) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `0x0001` | `index.html` | FILE | 19 220 | `0x00100` | 77 | да | `69ecbeb883ad0b99` |
| `0x0002` | `app.js` | FILE | 45 | `0x05400` | 1 | да | `67d1f2a818b1d407` |
| `0x0003` | `sys_init.js` | FILE | 0 (`SPIFFS_UNDEFINED_LEN` в заголовке) | `0x05600` | 0 | да | `da39a3ee5e6b4b0d` (= SHA-1 пустой строки) |
| `0x0004` | `demo.js` | FILE (байткод V7) | 800 | `0x05700` | 4 | да | `dc86facfc0e22c78` |
| `0x0005` | `conf_app_defaults.json` | FILE | 1004 | `0x05C00` | 4 | да | `0e40bcdf17fb611b` |
| `0x0006` | `conf_app_schema.json` | FILE | 2475 | `0x06200` | 10 | да | `5cc4e7796c537aee` |
| `0x0007` | `I2C.js` | FILE (байткод V7) | 2306 | `0x06D00` | 10 | да | `104fa8cbb565c6f2` |
| `0x0008` | `index_ru.html` | FILE | 19 731 | `0x07900` | 79 | да | `f137f12e12d68630` |
| `0x0009` | `conf_sys_schema.json` | FILE | 3850 | `0x0CE00` | 16 | да | `054ac24ac8f8d6c3` |
| `0x000A` | `conf_sys_defaults.json` | FILE | 1423 | `0x0E100` | 6 | да | `d9c35317fa0bfc31` |
| `0x000B` | `conflib.js` | FILE | 5778 | `0x0E800` | 24 | да | `70bcf95c9093aa07` |
| `0x000C` | `index_de.html` | FILE | 19 302 | `0x10300` | 77 | да | `f8cba45d16fe7d55` |

**Итого: 12 файлов, 75 934 байта восстановлено.** Для всех 12 файлов
восстановление по индексным страницам (`read_by_index`, авторитетный порядок
из индекса объекта) и восстановление сканированием (`read_by_scan`,
сортировка страниц данных по `span_ix` без обращения к индексу) дали
**побайтово одинаковый результат** — надёжное свидетельство того, что
образ не повреждён и не фрагментирован, а формат разобран корректно.

Ни один слот "живого" пользовательского конфига (`conf.json`, `conf0.json`,
`conf9.json` — так Mongoose OS называет фактически сохранённую пользователем
конфигурацию) в образе не найден: в файловой системе есть только
`conf_*_defaults.json` (заводские значения по умолчанию) и `conf_*_schema.json`
(описание полей для веб-интерфейса). Это ещё раз подтверждает вывод §1.1:
перед нами образ "с завода", ещё не сконфигурированного устройства.

## 2.3. Схема и значения по умолчанию: `conf_app_*` (настройки приложения `tcpuart`)

### `conf_app_defaults.json` (заводские значения)

```json
{
  "tcp": {
    "listener": { "port": 8910, "tls": { "cert": "", "ca_cert": "" } },
    "client": {
      "remote_addr": "",
      "tls": { "cert": "", "ca_cert": "", "server_name": "" },
      "reconnect_interval": 5
    },
    "status_interval_ms": 1000,
    "tx_buf_size": 2048,
    "rexmit": { "initial_timeout_ms": 200, "adaptive": true },
    "keepalive": { "idle": 60, "interval": 10, "count": 6 }
  },
  "uart": {
    "uart_no": 0,
    "baud_rate": 115200,
    "rx_buf_size": 1460,
    "rx_fc_ena": false,
    "rx_fifo_full_thresh": 100,
    "rx_fifo_fc_thresh": 110,
    "rx_fifo_alarm": 20,
    "rx_linger_micros": 20,
    "tx_buf_size": 2048,
    "tx_fc_ena": false,
    "tx_fifo_empty_thresh": 40,
    "tx_fifo_full_thresh": 120,
    "swap_rxcts_txrts": false,
    "status_interval_ms": 1000
  },
  "misc": { "beeper": { "timeout_seconds": 0, "gpio_no": -1 } }
}
```

Ключевые заводские значения для интеграции (используются в
[`04_conclusions.md`](04_conclusions.md)):

* **TCP-сервер (listener) слушает порт `8910`** — устройство по умолчанию
  ведёт себя как TCP-сервер, к которому подключается ПК/клиент, а не
  наоборот (режим `tcp.client.*` — альтернативный, "исходящее" подключение
  к удалённому серверу, по умолчанию выключен пустым `remote_addr`).
* **UART0 (`uart_no: 0`), 115200 бод, 8N1, без аппаратного управления
  потоком** (`rx_fc_ena`/`tx_fc_ena` — `false`). Это тот UART, что
  физически подключается к STM32F105 (см. §4 в
  [`04_conclusions.md`](04_conclusions.md)).
* `swap_rxcts_txrts: false` — используются стандартные пины UART0 ESP8266
  (`U0TXD`/`GPIO1` — TX, `U0RXD`/`GPIO3` — RX); альтернативные пины RTS/CTS
  (`U0RTS`/`GPIO13`, `U0CTS`/`GPIO15`) не задействованы этой прошивкой, так
  как `rx_fc_ena`/`tx_fc_ena` выключены.
* `tcp.keepalive` = `{idle: 60, interval: 10, count: 6}` — TCP keepalive
  включён по умолчанию (обнаружение обрыва соединения без данных за
  ~60 c + до 6 проб по 10 c).
* `tcp.rexmit.adaptive: true`, `initial_timeout_ms: 200` — адаптивная
  ретрансмиссия (характерно для реализации TCP-стека lwIP внутри Mongoose,
  см. строки `mg_lwip_rexmit` в [`03_firmware_strings.md`](03_firmware_strings.md)).

### `conf_app_schema.json` (описание полей для веб-UI, извлечение по смыслу)

Файл описывает те же пути `tcp.*`/`uart.*`/`misc.*` в виде массива троек
`[путь, тип, метаданные]`, где тип — однобуквенный код Mongoose OS
(`o` — объект/группа, `i` — целое, `s` — строка, `b` — булево). Например:

```json
["tcp.listener.port", "i", {"title": "Port; -1 to disable"}],
["uart.baud_rate",    "i", {"title": "Baud rate"}],
["uart.rx_fc_ena",    "b", {"title": "RX hardware flow control (RTS)"}],
["uart.swap_rxcts_txrts", "b", {"title": "Swap RX<->CTS, TX<->RTS"}]
```

Из подписи `"Port; -1 to disable"` следует, что TCP-слушатель можно
полностью выключить значением `-1` (полезно, если бридж используется
только в режиме исходящего TCP-клиента).

## 2.4. Схема и значения по умолчанию: `conf_sys_*` (системные настройки Mongoose OS)

### `conf_sys_defaults.json` (заводские значения, секреты отредактированы)

```json
{
  "wifi": {
    "sta": { "enable": false, "ssid": "", "pass": "" },
    "ap": {
      "enable": true,
      "keep_enabled": false,
      "trigger_on_gpio": -1,
      "ssid": "SMARTJS_??????",
      "pass": "***REDACTED***",
      "hidden": false,
      "channel": 6,
      "max_connections": 10,
      "ip": "192.168.4.1",
      "netmask": "255.255.255.0",
      "gw": "192.168.4.1",
      "dhcp_start": "192.168.4.2",
      "dhcp_end": "192.168.4.200"
    }
  },
  "http": {
    "enable": true,
    "listen_addr": "80",
    "enable_webdav": true,
    "upload_acl": "*",
    "hidden_files": ""
  },
  "update": {
    "manifest_url": "http://127.0.0.1:8081/updates/manifest.json",
    "server_timeout": 10,
    "update_to_any_version": false
  },
  "tls": { "enable": false, "server_name": "", "ca_file": "" },
  "clubby": {
    "connect_on_boot": true,
    "server_address": "api.cesanta.com:80",
    "device_id": "",
    "device_psk": "",
    "device_auto_registration": true,
    "device_registration_url": "http://cloud.cesanta.com/register_device",
    "backend": "//api.cesanta.com",
    "reconnect_timeout_min": 10,
    "reconnect_timeout_max": 60,
    "cmd_timeout": 300,
    "memory_limit": 15360,
    "max_queue_size": 10
  },
  "debug": {
    "level": 2,
    "stdout_uart": 0,
    "stderr_uart": 1,
    "enable_prompt": true,
    "factory_reset_gpio": -1
  },
  "conf_acl": "*"
}
```

**Найденные секретоподобные поля** (отчёт `redact.py`, значения не
раскрываются, только метаданные):

| Файл | Ключ | Длина значения | Смещение в файле | Состояние |
| --- | --- | --- | --- | --- |
| `conf_sys_defaults.json` | `wifi.sta.pass` | 0 | `0x53` | пусто (не задано) |
| `conf_sys_defaults.json` | `wifi.ap.pass` | **8 символов** | `0xE7` | **REDACTED** |
| `conf_sys_defaults.json` | `clubby.device_psk` | 0 | `0x3CA` | пусто (не задано) |

Пароль точки доступа (`wifi.ap.pass`) непустой и одинаков для *всех*
устройств данной сборки прошивки (это заводской дефолт, а не
персональный секрет конкретного экземпляра) — 8-символьная строка,
зашитая в раздел `fs` образа. Значение самого пароля намеренно не
приводится в этом отчёте (только длина и смещение) в соответствии с
политикой редакции (см. [`legal.md`](legal.md) и [`redact.py`](../../tools/dumpkit/redact.py)).

Прочие значимые заводские настройки:

* **SoftAP включена по умолчанию** (`wifi.ap.enable: true`), SSID —
  шаблон `SMARTJS_??????` (знаки `?` — заглушка под суффикс из MAC-адреса,
  реальное имя генерируется во время выполнения), канал 6, IP-адрес точки
  доступа **`192.168.4.1`**, маска `255.255.255.0`, DHCP-пул
  `192.168.4.2`…`192.168.4.200`. Это тот самый адрес, который указывается
  в `VCI_TCP=192.168.4.1:8910` при подключении к устройству в режиме
  точки доступа (см. [`04_conclusions.md`](04_conclusions.md)).
* **Wi-Fi станция (STA) по умолчанию выключена** (`wifi.sta.enable:
  false`) — без ручной настройки устройство не подключится к внешней
  сети и не получит доступ в Интернет.
* **HTTP-сервер на порту, заданном строкой `"80"`** (`http.listen_addr`),
  с включённым **WebDAV** (`enable_webdav: true`, `upload_acl: "*"` —
  загрузка файлов в SPIFFS разрешена всем). Обратите внимание на
  несостыковку схемы и значений по умолчанию: `conf_sys_schema.json`
  описывает поле как `http.port`, а `conf_sys_defaults.json` заполняет
  `http.listen_addr` — разные ключи для, по-видимому, одной и той же
  настройки (артефакт сборки конкретной версии Mongoose OS/smart.js).
* **Облачная интеграция Cesanta ("clubby")** включена
  (`clubby.connect_on_boot: true`), адрес — `api.cesanta.com:80`, с
  автоматической регистрацией устройства
  (`device_auto_registration: true`) через
  `http://cloud.cesanta.com/register_device`. Практически безвредно при
  выключенной по умолчанию Wi-Fi STA (нет исходящего пути в Интернет,
  пока пользователь сам не настроит подключение к внешней сети), но
  представляет собой утечку телеметрии/канал удалённого управления,
  если STA будет включена без дополнительной проверки — см. рекомендации
  в [`04_conclusions.md`](04_conclusions.md).
* **Отладочный вывод и интерактивная консоль JS привязаны к UART0**:
  `debug.stdout_uart: 0`, `debug.enable_prompt: true`. Это **тот же
  UART0**, что использует приложение `tcpuart` по умолчанию
  (`uart.uart_no: 0`, §2.3) — потенциальный конфликт при интеграции с
  STM32F105, разобранный отдельно в [`04_conclusions.md`](04_conclusions.md).
* `factory_reset_gpio: -1`, `wifi.ap.trigger_on_gpio: -1` — функции
  сброса к заводским настройкам и принудительного включения точки
  доступа по GPIO в этой сборке отключены (сконфигурированы "нет пина").

### `conf_sys_schema.json` (описание полей, ключевые фрагменты)

```json
["debug.level", "i", {"title": "Level", "type": "select", "values": [
  {"value": -1, "title": "NONE"}, {"value": 0, "title": "ERROR"},
  {"value": 1, "title": "WARN"}, {"value": 2, "title": "INFO"},
  {"value": 3, "title": "DEBUG"}, {"value": 4, "title": "VERBOSE_DEBUG"}
]}],
["ro_vars", "o", {"title": "Sys.ro_vars", "read_only": true}],
["ro_vars.fw_version", "s", {"title": "FW version", "read_only": true}],
["ro_vars.fw_timestamp", "s", {"title": "Build timestamp", "read_only": true}],
["ro_vars.fw_id", "s", {"title": "Build ID", "read_only": true}]
```

`ro_vars.*` — доступные только на чтение поля, которые веб-интерфейс
запрашивает через `GET /ro_vars` (см. §2.6) и которые совпадают с
runtime-переменными среды исполнения smart.js (`Sys.ro_vars.fw_id` и
т.п., см. также `app.js` в §2.5).

## 2.5. Скрипты (Smart.js / V7)

* `app.js` (45 байт, текстовый) — единственная строка кода,
  выполняющаяся при старте:

  ```javascript
  Debug.print("TCPUART " + Sys.ro_vars.fw_id);
  ```

  Подтверждает, что рантайм smart.js (движок V7) активен в этой сборке
  параллельно с C-приложением `tcpuart`, и что `fw_id` доступен из
  скрипта через `Sys.ro_vars`.
* `sys_init.js` — присутствует в файловой таблице, но **длина 0 байт**
  (SHA-1 `da39a3ee...` — хеш пустой строки); файл создан, но не заполнен
  содержимым в этой сборке.
* `demo.js` (800 байт) и `I2C.js` (2306 байт) — это **не текст**, а
  скомпилированный байткод движка V7: оба начинаются сигнатурой
  `56 07 42 43 4F 44 45 3A` (`"V\x07BCODE:"`). В литеральном пуле байткода
  видимы читаемые фрагменты, например `sendRando...` (вероятно,
  `sendRandomData`) в `demo.js` и строка `I2C` в `I2C.js` — согласуется с
  названиями файлов. Дизассемблирование байткода не входит в объём этой
  задачи; файлы в текстовом виде из `docs/analysis/fs_extracted/` **не**
  извлекались (инструмент по умолчанию пропускает бинарные файлы, см.
  `tools/dumpkit/README.md`).
* `conflib.js` (5778 байт, текстовый, полностью читаем) — общий
  JS-код веб-интерфейса настроек. Обращения к REST-подобным HTTP
  эндпоинтам устройства (полный список — §2.6): `/reboot`,
  `/conf/save`, `/conf/reset`, `/conf/defaults`, `/conf/current`,
  `/ro_vars`, `/conf_sys_schema.json`, `/conf_app_schema.json`. Там же —
  копия правила проверки ACL конфигурации
  (`sj_conf_check_access`, синхронизирована с `sj_config.c` устройства
  по комментарию в самом файле).

## 2.6. Веб-интерфейс (`index.html`, `index_ru.html`, `index_de.html`)

Три языковые версии одной и той же страницы настроек, идентичные по
структуре (разница — только в переводе надписей):

| Файл | `<title>` | `<h1>` |
| --- | --- | --- |
| `index.html` (английский) | `WLAN Settings` | `Wireless Settings (ScanDoc Compact)` |
| `index_ru.html` (русский) | — (не переведён) | `Настройки беспроводной сети (ScanDoc Compact)` |
| `index_de.html` (немецкий) | `WLAN Einstellungen` | `WLAN-Einstellungen (ScanDoc Compact)` |

Любопытная деталь: у немецкой версии тег `<head lang="en">` — атрибут
языка не поправлен при локализации (следы копипаста при подготовке
перевода).

Во всех трёх версиях страницы присутствует явный брендинг:

```html
<div class="qtext">Quantex</div>
...
<h1>Wireless Settings (ScanDoc Compact)</h1>
...
&copy; Quantex GmbH 2016-2018
```

и скрытое поле формы TLS-клиента со значением-подсказкой:

```html
document.getElementById('tcp.client.tls.server_name').value = 'scandoc_server';
```

**Вывод:** это заводской модуль Wi-Fi-моста для линейки диагностических
адаптеров **ScanDoc Compact** производства **Quantex GmbH** (копирайт
2016–2018). Показанные в веб-форме настройки — это подмножество полной
схемы (§2.3–2.4): пользователю доступны только SSID/пароль точки
доступа, SSID/пароль подключения к существующей сети, порт TCP-слушателя,
адрес TCP-клиента с переключателем TLS, таймаут "пищалки" (beeper) и
загрузка нового firmware (`<form action="/update" enctype="multipart/form-data">`,
принимает `.zip` — то есть тот же формат `manifest.json` + части, что
описан в [`01_integrity.md`](01_integrity.md)). Настройки UART
(`uart.baud_rate`, `uart.uart_no`, флаги управления потоком) в этой
конкретной веб-форме **не выведены** — они меняются только через прямой
`POST /conf/save` с телом JSON или через `mos config-set` (см.
[`04_conclusions.md`](04_conclusions.md)).

HTTP-эндпоинты устройства, обнаруженные в коде веб-интерфейса
(`conflib.js`):

| Путь | Метод | Назначение |
| --- | --- | --- |
| `/conf/defaults` | GET | заводские значения конфигурации (JSON) |
| `/conf/current` | GET | текущая сохранённая конфигурация (JSON) |
| `/ro_vars` | GET | переменные только для чтения (`fw_id`, `fw_version`, `mac_address`, …) |
| `/conf_sys_schema.json`, `/conf_app_schema.json` | GET | статические файлы схемы (те же, что в SPIFFS, §2.4/§2.3) |
| `/conf/save` | POST | сохранить изменённую часть конфигурации (JSON) |
| `/conf/reset` | POST | сброс к заводским настройкам |
| `/reboot` | POST | программный перезапуск устройства |
| `/update` | POST (multipart) | загрузка нового firmware (`.zip`, OTA) |

RPC-фреймворка (`/rpc/...`, `RPC.List` и т.п., характерного для более
поздних версий Mongoose OS) в этой сборке **не найдено** — см. подробный
разбор в [`03_firmware_strings.md`](03_firmware_strings.md), §3.4.

## 2.7. Итог по разделу

* SPIFFS-образ полностью прочитан двумя независимыми методами с
  идентичным результатом — 12 файлов, 75 934 байта.
* Устройство — заводской Wi-Fi-TCP↔UART мост для линейки **ScanDoc
  Compact** (Quantex GmbH), заранее настроенный как SoftAP
  (`192.168.4.1`) с UART0 по умолчанию на **115 200 бод, 8N1, без
  аппаратного управления потоком**, и TCP-сервером на порту **8910**.
* Единственный обнаруженный заводской секрет — пароль точки доступа
  (8 символов, общий для партии устройств) — отредактирован в этом
  отчёте и в извлечённых файлах.
* Управление конфигурацией и OTA идёт через простые HTTP-эндпоинты
  (`/conf/*`, `/reboot`, `/update`), WebDAV и smart.js-скрипты — никакого
  диагностического автомобильного протокола (OBD/UDS/K-line/CAN) в
  файловой системе не обнаружено.
