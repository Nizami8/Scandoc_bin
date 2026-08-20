# Сборка и прошивка

## Требования

| Компонент | Хост-тесты | ARM-прошивка |
| --- | --- | --- |
| gcc/clang | да | — |
| cmake ≥ 3.16 | да | да |
| arm-none-eabi-gcc | — | `/usr/bin/arm-none-eabi-gcc` |
| OpenOCD / st-flash | — | для записи Flash |

## Сборка

Из каталога `firmware/`:

```bash
# Юнит-тесты (обязательны PASS в CI)
make test
# или явно:
cmake -S . -B build/host -DVCI_HOST_TESTS=ON -DVCI_ARM_BUILD=OFF
cmake --build build/host -j
ctest --test-dir build/host

# Кросс-сборка STM32F105
make firmware
```

Артефакты ARM-сборки:

- `build/arm/arm-xbuild/vci_firmware.elf`
- `build/arm/arm-xbuild/vci_firmware.bin`

### Параметры CMake

| Опция | По умолчанию | Описание |
| --- | --- | --- |
| `VCI_HOST_TESTS` | OFF | Сборка `vci_host_tests` |
| `VCI_ARM_BUILD` | ON | Цель `vci_firmware_arm` |

Макросы ARM-цели (см. `CMakeLists.txt`):

- `VCI_ISOTP_MAX_LEN=256`
- `VCI_MAX_CHANNELS=2`
- `OS_ARENA_BYTES=16384`
- `VCI_LOG_RING_BYTES=4096`
- `VCI_BOARD_SIGMA_V2_S204=1` — выбор карты пинов
  (`src/bsp/board_sigma_v2_s204.h`); других плат в проекте пока нет, макрос
  зарезервирован под будущую вторую ревизию.

## Прошивка

Пример через OpenOCD + ST-Link (адрес Flash 0x08000000):

```bash
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
  -c "program build/arm/arm-xbuild/vci_firmware.bin verify reset exit 0x08000000"
```

Или `st-flash`:

```bash
st-flash write build/arm/arm-xbuild/vci_firmware.bin 0x08000000
```

**TODO(hardware-validation)**: проверьте на вашей плате SWD-разводку и
полярность RESET.

## FreeRTOS (опционально)

Исходники FreeRTOS не включены в репозиторий. Подключение:

1. `FetchContent` или `make deps` (если добавлен в вашей ветке);
2. `-DOS_PORT_FREERTOS=1` и `FreeRTOSConfig.h`.

По умолчанию используется baremetal-порт без внешних зависимостей.

## Отладка

- `SELF_TEST (0x12)` — uptime, счётчики декодера VCI-Link;
- `READ_VERSION (0x0C)` — строка `VCI_FIRMWARE_VERSION`;
- UART2 115200 8N1 — опциональный отладочный вывод (на плате Sigma V2 S204
  это **не** мост к ESP8266 — такого моста на этой плате нет, см.
  `docs/boards/starline_sigma_v2_s204.md`); зеркало журнала через него по
  умолчанию выключено, основной поток лога — USB.
- Первая проверка новой платы перед доверием остальной периферии — bring-up
  чек-лист в `docs/boards/starline_sigma_v2_s204.md` (JEDEC ID MX25L3233F,
  переключение CAN, USB CDC).
