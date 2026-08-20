# Сборка и использование host-side стека VCI

Документ описывает сборку `host/j2534dll`, `host/j2534shim`, C-юнит-тестов и
Python-инструментов на Linux и Windows (MinGW-кросс-сборка).

## Требования

### Linux (нативная сборка)

- CMake ≥ 3.13, GCC или Clang
- Python 3.8+ (инструменты и `host/tests/run_all.py`)
- pthread (обычно входит в libc)

### Windows (кросс-сборка DLL на Linux)

- пакет `mingw-w64` (`x86_64-w64-mingw32-gcc`)

## Сборка

Из корня репозитория:

```bash
cmake -S host -B build -DVCI_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Артефакты:

| Файл | Назначение |
|------|------------|
| `build/j2534dll/j2534dll.so` | J2534 PassThru API (Linux) |
| `build/j2534shim/j2534shim.so` | MITM-шим (Linux; на Windows — `.dll`) |

### Кросс-сборка под Windows x64

```bash
cmake -S host -B build-win64 -DCMAKE_TOOLCHAIN_FILE=host/cmake/toolchain-mingw64.cmake
cmake --build build-win64
```

Результат: `build-win64/j2534dll/j2534dll.dll`, `build-win64/j2534shim/j2534shim.dll`.

## Конфигурация (`vci.ini`)

Образец: `host/j2534dll/vci.ini.example`. Ключевые секции:

- `[transport]` — `serial` (USB CDC) или `tcp` (Wi-Fi мост / симулятор)
- `[log]` — каталог и уровень трассировки (`.log`, `.vlog`, `.dev.vlog`)
- `[device]` — имя устройства для `PassThruReadVersion`

Переопределение через переменные среды: `VCI_INI`, `VCI_TCP`, `VCI_PORT`,
`VCI_LOG`, `VCI_LOG_LEVEL` (см. `host/common/include/vci_config.h`).

### Подключение к симулятору (без железа)

Терминал 1:

```bash
python3 host/tools/vci_sim.py --host 127.0.0.1 --port 35000
```

`vci.ini`:

```ini
[transport]
type = tcp
host = 127.0.0.1
tcp_port = 35000
```

## Регистрация J2534 в Windows

```bash
python3 host/tools/vci_register.py --vendor "VCI Project" \
  --device-name "VCI STM32F105" \
  --dll "C:\VCI\j2534dll.dll" \
  -o vci_j2534.reg
```

Импорт (от администратора): `reg import vci_j2534.reg` или флаг `--import`.

Шаблон: `host/tools/vci_register.reg.template`.

## MITM-шим (`j2534shim`)

1. Соберите `j2534shim.dll` нужной битности (32-bit для большинства дилерских программ).
2. Укажите путь к вендорской DLL в `host/j2534shim/vci_shim.ini` (`vendor_dll=`).
3. Зарегистрируйте шим в реестре (см. выше) вместо оригинальной DLL или под отдельным vendor-ключом.

Логи пишутся так же, как у `j2534dll` — см. `docs/protocol/log_format.md`.

## Python-инструменты

| Скрипт | Назначение |
|--------|------------|
| `host/tools/vci_sim.py` | TCP-симулятор VCI-Link + UDS ECU |
| `host/tools/vci_log.py` | разбор `.vlog`, сведение host/device timeline |
| `host/tools/vci_params.py` | извлечение параметров протокола из лога |
| `host/tools/vci_report.py` | MD/HTML/JSON-отчёт |
| `host/tools/vci_replay.py` | повтор Write/Read через DLL |
| `host/tools/vci_register.py` | генерация `.reg` для PassThruSupport.04.04 |
| `host/tools/vci_decode.py` | декодеры UDS/KWP/OBD/ISO-TP |

Типовой пайплайн анализа захвата — `docs/protocol/capture_workflow.md`.

## Сквозной тест

```bash
python3 host/tests/run_all.py
```

Скрипт поднимает `vci_sim`, загружает `build/j2534dll/j2534dll.so`, выполняет
полный цикл J2534 API и проверяет разбор лога через `vci_params`.

## Ограничения

- Прошивка STM32 (`firmware/`) и её документация в этом репозитории
  развиваются отдельно; host-side код реализует протокол VCI-Link v1
  (`docs/protocol/vci_link_v1.md`) в ожидании совместимой прошивки.
- Расширения J2534-2 (`PassThruScanForDevices`, …) возвращают
  `ERR_NOT_SUPPORTED` — см. `host/j2534dll/src/j2534_ext_stub.c`.
- `vci_sim.py` не заменяет захват реальной дилерской сессии; см.
  `docs/host/legal.md`.
