# Прошивка VCI (STM32F105RCT6, плата StarLine Sigma V2 S204)

Прошивка реализует **устройственную сторону** J2534-адаптера для платы,
на которой реально распаян STM32F105RCT6 — модуля **StarLine Sigma V2
S204** (STM32F105RCT6 + MX25L3233F SPI NOR flash + TJA1048T dual-CAN
трансивер, см.
[../boards/starline_sigma_v2_s204.md](../boards/starline_sigma_v2_s204.md)):
транспорт VCI-Link v1 по **USB CDC** (основной канал хоста), диспетчер
команд J2534, протокольные стеки (CAN1/CAN2/ISO-TP, K-line, J1850 —
частично), бинарный журнал (USB + SPI NOR) и анализатор параметров связи.

> ESP8266 в архитектуре этой платы не участвует — см. `bsp/board_sigma_v2_s204.h`.
> Дампы ESP8266 в корне репозитория — отдельный, несвязанный артефакт.

## Состав каталога `firmware/`

| Каталог | Назначение |
| --- | --- |
| `src/core/` | VCI-Link, CRC, кольцевые буферы, типы J2534 |
| `src/os/` | Абстракция RTOS (baremetal по умолчанию, опционально FreeRTOS) |
| `src/proto/` | CAN, ISO-TP, K-line, фильтры, периодика, каналы |
| `src/diag/` | Анализатор, Vbatt, watchdog, fault dump |
| `src/log/` | Бинарный журнал устройства (SPSC-кольцо + стоки) |
| `src/storage/` | Драйвер MX25L3233F (SPI NOR) и кольцевой лог-сток во flash — аппаратно-независимы, покрыты хостовыми тестами |
| `src/bsp/` | STM32F105: тактирование, USB, CAN, UART, SPI, ADC, таймеры, `board_sigma_v2_s204.h` — карта пинов |
| `src/tasks/` | Задачи RTOS и `main.c` |
| `tests/` | Юнит-тесты на хосте (gcc) |
| `cmake/` | Toolchain `arm-none-eabi` |

## Документация

- [architecture.md](architecture.md) — архитектура и потоки данных
- [tasks.md](tasks.md) — задачи RTOS и приоритеты
- [pinout.md](pinout.md) — распиновка платы
- [build_and_flash.md](build_and_flash.md) — сборка и прошивка
- [vci_link_v1.md](vci_link_v1.md) — транспорт (ссылка на контракт)
- [log_format.md](log_format.md) — формат записей журнала на устройстве
- [parameter_derivation.md](parameter_derivation.md) — TLV анализатора
- [legal.md](legal.md) — правовые ограничения
- [../boards/starline_sigma_v2_s204.md](../boards/starline_sigma_v2_s204.md) — карта платы, известные микросхемы, bring-up чек-лист

## Быстрый старт

```bash
cd firmware
make test      # юнит-тесты на хосте — обязаны PASS
make firmware  # кросс-сборка .elf/.bin для STM32F105
```

Версия прошивки задаётся макросом `VCI_FIRMWARE_VERSION` в `src/tasks/app.h`.

## Ограничения текущей сборки

- Одновременно активны **до 2 каналов** (`VCI_MAX_CHANNELS=2`) и ISO-TP буфер
  **256 байт** на канал — компромисс под 64 КиБ SRAM.
- Часть путей помечена `TODO(hardware-validation)` и требует проверки на реальной
  плате (CAN, K-line, J1850, IWDG, ADC Vbatt).
