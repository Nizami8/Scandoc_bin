# Прошивка VCI (плата по умолчанию — ScanDoc Compact)

Прошивка реализует **устройственную сторону** J2534-адаптера. Плата по
умолчанию для этого дерева — **ScanDoc Compact** (MCU по официальной
схеме — STM32F446RG, 2× SN65HVD234 CAN-трансивера, ESP-WROOM-02 Wi-Fi
мост, без SPI NOR flash и без USB, см.
[../boards/scandoc_compact.md](../boards/scandoc_compact.md) и
[bsp/board_scandoc_compact.h](../../firmware/src/bsp/board_scandoc_compact.h)):
диспетчер команд J2534, протокольные стеки (CAN1/CAN2/ISO-TP, K-line
(USART3), L-line (UART5), J1850 — частично), бинарный журнал, анализатор
параметров связи.

> **Архитектурное несоответствие.** Реальный MCU ScanDoc Compact —
> STM32F446RG (Cortex-M4); низкоуровневый регистровый слой в `src/bsp/`
> по-прежнему реализован для STM32F105 (Cortex-M3) — прошивка собирается,
> но не является аппаратно корректной для реальной платы без
> дополнительного порта. См.
> [../boards/scandoc_compact.md](../boards/scandoc_compact.md), раздел
> «Статус порта прошивки».
>
> Другое физическое изделие — **StarLine Sigma V2 S204** (STM32F105RCT6 +
> MX25L3233F SPI NOR flash + TJA1048T dual-CAN трансивер + USB, см.
> [../boards/starline_sigma_v2_s204.md](../boards/starline_sigma_v2_s204.md))
> — остаётся доступно как альтернативный, не включённый по умолчанию
> заголовок `bsp/board_sigma_v2_s204.h`.
>
> **ESP8266 участвует в архитектуре ScanDoc Compact** (ESP-WROOM-02 на
> материнской плате, USART1) — в отличие от Sigma V2 S204, где его
> физически нет. Дампы ESP8266 в корне репозитория и `docs/analysis/`,
> по всей видимости, относятся к той же материнской плате ScanDoc
> Compact, см. `docs/analysis/README.md`.

## Состав каталога `firmware/`

| Каталог | Назначение |
| --- | --- |
| `src/core/` | VCI-Link, CRC, кольцевые буферы, типы J2534 |
| `src/os/` | Абстракция RTOS (baremetal по умолчанию, опционально FreeRTOS) |
| `src/proto/` | CAN, ISO-TP, K-line, фильтры, периодика, каналы |
| `src/diag/` | Анализатор, Vbatt, watchdog, fault dump |
| `src/log/` | Бинарный журнал устройства (SPSC-кольцо + стоки) |
| `src/storage/` | Драйвер MX25L3233F (SPI NOR) и кольцевой лог-сток во flash — аппаратно-независимы, покрыты хостовыми тестами; на ScanDoc Compact не используется (`BOARD_HAS_SPI_FLASH=0`) |
| `src/bsp/` | Регистровый слой (пока F105-модель, см. оговорку выше): тактирование, USB, CAN, UART, SPI, ADC, таймеры; `board_scandoc_compact.h` — карта пинов платы по умолчанию, `board_sigma_v2_s204.h` — альтернативная плата |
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
- [../boards/scandoc_compact.md](../boards/scandoc_compact.md) — карта платы по умолчанию, известные микросхемы, статус порта прошивки, bring-up чек-лист
- [../boards/starline_sigma_v2_s204.md](../boards/starline_sigma_v2_s204.md) — альтернативная плата (другое изделие), отношение к ScanDoc Compact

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
