/*
 * mx25l3233f.h — аппаратно-независимый драйвер SPI NOR flash MX25L3233F
 * (Macronix, 32 Мбит / 4 МиБ), установленной на плате StarLine Sigma V2
 * S204 рядом с STM32F105RCT6 (см. bsp/board_sigma_v2_s204.h).
 *
 * Модуль не знает о регистрах SPI: физический обмен байтами и управление CS
 * идут через колбэки mx25l3233f_ops_t (реализация — bsp/bsp_spi.c), поэтому
 * командный протокол флеш-чипа (JEDEC ID, чтение, программирование страниц,
 * стирание секторов) проверяется юнит-тестами на хосте
 * (tests/test_storage.c) с мок-реализацией ops, без реального STM32/SPI —
 * см. также firmware/src/storage/flash_log_ring.h, который строит поверх
 * этого драйвера кольцевой лог-приёмник.
 *
 * Система команд стандартна для большинства SPI NOR (JEDEC-совместимая):
 * см. датащит Macronix MX25L3233F, раздел "COMMANDS".
 */
#ifndef VCI_STORAGE_MX25L3233F_H
#define VCI_STORAGE_MX25L3233F_H

#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* JEDEC ID (команда 0x9F) MX25L3233F: Manufacturer=Macronix, Memory
 * Type=0x20 (serial flash), Capacity=0x16 (32 Мбит). Указано в задаче как
 * контрольное значение для bring-up чек-листа. */
#define MX25L3233F_JEDEC_MANUFACTURER_ID 0xC2u
#define MX25L3233F_JEDEC_MEMORY_TYPE 0x20u
#define MX25L3233F_JEDEC_CAPACITY_ID 0x16u

#define MX25L3233F_PAGE_SIZE 256u
#define MX25L3233F_SECTOR_SIZE 4096u
#define MX25L3233F_CHIP_SIZE_BYTES (4u * 1024u * 1024u) /* 32 Мбит = 4 МиБ */

/* Аппаратные операции, реализуемые bsp/bsp_spi.c (bsp_spi_flash_ops()) на
 * цели или мок-объектом в юнит-тестах. transfer_byte — полудуплексный обмен
 * одним байтом (возвращает то, что пришло по MISO одновременно с записью tx
 * в MOSI — так работает SPI на регистровом уровне). */
typedef struct {
    void (*cs_select)(void *user, bool select); /* true = выбрать чип (CS низкий) */
    uint8_t (*transfer_byte)(void *user, uint8_t tx);
    void *user;
} mx25l3233f_ops_t;

typedef struct {
    mx25l3233f_ops_t ops;
} mx25l3233f_ctx_t;

void mx25l3233f_init(mx25l3233f_ctx_t *ctx, const mx25l3233f_ops_t *ops);

/* Команда 0x9F — читает 3 байта JEDEC ID в out[0..2]. Для исправной
 * MX25L3233F должно быть {0xC2, 0x20, 0x16} — это первый шаг bring-up
 * чек-листа (docs/boards/starline_sigma_v2_s204.md). */
void mx25l3233f_read_jedec_id(mx25l3233f_ctx_t *ctx, uint8_t out[3]);
bool mx25l3233f_jedec_id_is_valid(const uint8_t id[3]);

/* Команда 0x05 (RDSR). Бит 0 (WIP) = операция записи/стирания ещё идёт. */
uint8_t mx25l3233f_read_status(mx25l3233f_ctx_t *ctx);
bool mx25l3233f_is_busy(mx25l3233f_ctx_t *ctx);

/* Команда 0x03 — читает len байт с адреса addr (произвольная длина, флеш
 * поддерживает сквозное чтение через границы страниц/секторов). */
bool mx25l3233f_read(mx25l3233f_ctx_t *ctx, uint32_t addr, uint8_t *buf, uint32_t len);

/* Команда 0x02 (Page Program) с предшествующим Write Enable (0x06).
 * len должен быть в пределах одной страницы (addr..addr+len-1 не должен
 * пересекать границу MX25L3233F_PAGE_SIZE) — иначе запись «заворачивается»
 * внутри страницы согласно датащиту, что почти всегда ошибка вызывающего
 * кода, поэтому здесь это отдельно проверяется и возвращается false.
 * Блокируется до готовности (опрашивает WIP). */
bool mx25l3233f_page_program(mx25l3233f_ctx_t *ctx, uint32_t addr, const uint8_t *data,
                             uint32_t len);

/* Команда 0x20 (Sector Erase, 4 КиБ) с предшествующим Write Enable.
 * addr должен быть кратен MX25L3233F_SECTOR_SIZE. Блокируется до готовности. */
bool mx25l3233f_sector_erase(mx25l3233f_ctx_t *ctx, uint32_t addr);

#ifdef __cplusplus
}
#endif

#endif /* VCI_STORAGE_MX25L3233F_H */
