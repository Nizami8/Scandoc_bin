/*
 * test_storage.c — юнит-тесты storage/mx25l3233f.c и storage/flash_log_ring.c
 * на мок-реализации SPI (см. mx25l3233f_ops_t) без реального STM32/SPI1 —
 * см. комментарий в firmware/src/bsp/bsp_spi.h про то, почему сам
 * bsp_spi.c ARM-only и не участвует в хостовой сборке.
 *
 * Мок эмулирует SPI NOR максимально просто, но с двумя реалистичными
 * свойствами настоящего флеша, которые важны для проверки корректности
 * драйвера/лог-кольца:
 *   - Page Program может только "гасить" биты (1 -> 0), как в реальном NOR
 *     (реализовано через побитовое AND при записи);
 *   - после Sector Erase область читается как 0xFF, а не 0x00.
 */
#include "test_harness.h"

#include "storage/flash_log_ring.h"
#include "storage/mx25l3233f.h"

#define MOCK_FLASH_SIZE (3u * MX25L3233F_SECTOR_SIZE)

typedef struct {
    uint8_t mem[MOCK_FLASH_SIZE];
    bool selected;
    uint8_t cmd;
    uint32_t step;       /* байт внутри текущей транзакции (0 = ждём команду) */
    uint32_t addr;
    uint32_t addr_bytes;
    uint32_t sector_erase_count;
    uint32_t page_program_count;
} mock_flash_t;

static mock_flash_t s_mock;

static void mock_flash_reset(mock_flash_t *m)
{
    memset(m->mem, 0xFF, sizeof(m->mem)); /* «стёртый» флеш читается как 0xFF */
    m->selected = false;
    m->cmd = 0u;
    m->step = 0u;
    m->addr = 0u;
    m->addr_bytes = 0u;
    m->sector_erase_count = 0u;
    m->page_program_count = 0u;
}

static void mock_cs_select(void *user, bool select)
{
    mock_flash_t *m = (mock_flash_t *)user;
    m->selected = select;
    if (select) {
        m->step = 0u;
        m->addr = 0u;
        m->addr_bytes = 0u;
    }
}

static uint8_t mock_transfer_byte(void *user, uint8_t tx)
{
    mock_flash_t *m = (mock_flash_t *)user;

    if (m->step == 0u) {
        m->cmd = tx;
        m->step = 1u;
        return 0xFFu;
    }

    switch (m->cmd) {
    case 0x9Fu: { /* Read JEDEC ID */
        static const uint8_t id[3] = {MX25L3233F_JEDEC_MANUFACTURER_ID, MX25L3233F_JEDEC_MEMORY_TYPE,
                                      MX25L3233F_JEDEC_CAPACITY_ID};
        const uint32_t idx = m->step - 1u;
        m->step++;
        return (idx < 3u) ? id[idx] : 0x00u;
    }
    case 0x05u: /* RDSR — мок никогда не «занят» (операции синхронны) */
        return 0x00u;
    case 0x06u: /* WREN — ничего делать не нужно, мок не проверяет WEL */
        return 0xFFu;
    case 0x03u: /* Read Data */
        if (m->addr_bytes < 3u) {
            m->addr = (m->addr << 8) | tx;
            m->addr_bytes++;
            return 0xFFu;
        } else {
            const uint8_t v = m->mem[m->addr % MOCK_FLASH_SIZE];
            m->addr++;
            return v;
        }
    case 0x02u: /* Page Program — AND-only, как настоящий NOR */
        if (m->addr_bytes < 3u) {
            m->addr = (m->addr << 8) | tx;
            m->addr_bytes++;
            if (m->addr_bytes == 3u) {
                m->page_program_count++;
            }
            return 0xFFu;
        } else {
            m->mem[m->addr % MOCK_FLASH_SIZE] &= tx;
            m->addr++;
            return 0xFFu;
        }
    case 0x20u: /* Sector Erase */
        if (m->addr_bytes < 3u) {
            m->addr = (m->addr << 8) | tx;
            m->addr_bytes++;
            if (m->addr_bytes == 3u) {
                const uint32_t base = m->addr % MOCK_FLASH_SIZE;
                for (uint32_t i = 0; i < MX25L3233F_SECTOR_SIZE; ++i) {
                    m->mem[(base + i) % MOCK_FLASH_SIZE] = 0xFFu;
                }
                m->sector_erase_count++;
            }
            return 0xFFu;
        }
        return 0xFFu;
    default:
        return 0xFFu;
    }
}

static const mx25l3233f_ops_t s_mock_ops = {
    .cs_select = mock_cs_select,
    .transfer_byte = mock_transfer_byte,
    .user = &s_mock,
};

TEST(test_mx25l3233f_jedec_id)
{
    mock_flash_reset(&s_mock);
    mx25l3233f_ctx_t ctx;
    mx25l3233f_init(&ctx, &s_mock_ops);

    uint8_t id[3] = {0, 0, 0};
    mx25l3233f_read_jedec_id(&ctx, id);
    ASSERT_EQ(id[0], MX25L3233F_JEDEC_MANUFACTURER_ID);
    ASSERT_EQ(id[1], MX25L3233F_JEDEC_MEMORY_TYPE);
    ASSERT_EQ(id[2], MX25L3233F_JEDEC_CAPACITY_ID);
    ASSERT_TRUE(mx25l3233f_jedec_id_is_valid(id));

    const uint8_t bad_id[3] = {0x00, 0x20, 0x16};
    ASSERT_FALSE(mx25l3233f_jedec_id_is_valid(bad_id));
}

TEST(test_mx25l3233f_erase_program_read)
{
    mock_flash_reset(&s_mock);
    mx25l3233f_ctx_t ctx;
    mx25l3233f_init(&ctx, &s_mock_ops);

    ASSERT_TRUE(mx25l3233f_sector_erase(&ctx, 0u));
    ASSERT_EQ(s_mock.sector_erase_count, 1u);

    uint8_t readback_before[4];
    ASSERT_TRUE(mx25l3233f_read(&ctx, 0u, readback_before, sizeof(readback_before)));
    ASSERT_EQ(readback_before[0], 0xFFu); /* после erase — все биты 1 */

    const uint8_t payload[4] = {0x11, 0x22, 0x33, 0x44};
    ASSERT_TRUE(mx25l3233f_page_program(&ctx, 0u, payload, sizeof(payload)));

    uint8_t readback[4] = {0, 0, 0, 0};
    ASSERT_TRUE(mx25l3233f_read(&ctx, 0u, readback, sizeof(readback)));
    ASSERT_MEMEQ(readback, payload, sizeof(payload));
}

TEST(test_mx25l3233f_page_program_rejects_boundary_cross)
{
    mock_flash_reset(&s_mock);
    mx25l3233f_ctx_t ctx;
    mx25l3233f_init(&ctx, &s_mock_ops);

    const uint8_t payload[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    const uint32_t addr = MX25L3233F_PAGE_SIZE - 4u; /* 4 байта до конца страницы, пишем 8 */
    ASSERT_FALSE(mx25l3233f_page_program(&ctx, addr, payload, sizeof(payload)));
    ASSERT_EQ(s_mock.page_program_count, 0u); /* команда не должна была уйти на шину */
}

TEST(test_flash_log_ring_pages_and_erase)
{
    mock_flash_reset(&s_mock);
    mx25l3233f_ctx_t ctx;
    mx25l3233f_init(&ctx, &s_mock_ops);

    flash_log_ring_t ring;
    ASSERT_TRUE(flash_log_ring_init(&ring, &ctx, 0u, 2u * MX25L3233F_SECTOR_SIZE));

    uint8_t chunk[100];
    for (uint32_t i = 0; i < sizeof(chunk); ++i) {
        chunk[i] = (uint8_t)i;
    }
    /* 100 байт < одной страницы (256) — без flush ничего не должно уйти в flash. */
    flash_log_ring_write(&ring, chunk, sizeof(chunk));
    ASSERT_EQ(ring.pages_programmed, 0u);
    ASSERT_EQ(ring.bytes_written, (uint32_t)sizeof(chunk));

    /* Ещё 200 байт переполняют первую страницу (256) — она должна уйти в flash
     * ровно один раз, с erase сектора перед первой страницей оборота. */
    uint8_t chunk2[200];
    for (uint32_t i = 0; i < sizeof(chunk2); ++i) {
        chunk2[i] = (uint8_t)(0x80u + i);
    }
    flash_log_ring_write(&ring, chunk2, sizeof(chunk2));
    ASSERT_EQ(ring.pages_programmed, 1u);
    ASSERT_EQ(ring.sectors_erased, 1u);

    flash_log_ring_flush(&ring);
    ASSERT_EQ(ring.pages_programmed, 2u);

    /* Проверяем байты первой страницы: chunk (100 байт) + первые 156 байт chunk2. */
    uint8_t readback[MX25L3233F_PAGE_SIZE];
    ASSERT_TRUE(mx25l3233f_read(&ctx, 0u, readback, sizeof(readback)));
    ASSERT_MEMEQ(readback, chunk, sizeof(chunk));
    ASSERT_MEMEQ(&readback[sizeof(chunk)], chunk2, MX25L3233F_PAGE_SIZE - sizeof(chunk));
}

TEST(test_flash_log_ring_wraps_and_reerases)
{
    mock_flash_reset(&s_mock);
    mx25l3233f_ctx_t ctx;
    mx25l3233f_init(&ctx, &s_mock_ops);

    flash_log_ring_t ring;
    /* Регион ровно в один сектор -> лёгко спровоцировать оборот кольца. */
    ASSERT_TRUE(flash_log_ring_init(&ring, &ctx, MX25L3233F_SECTOR_SIZE,
                                    MX25L3233F_SECTOR_SIZE));

    uint8_t page[MX25L3233F_PAGE_SIZE];
    memset(page, 0xAA, sizeof(page));

    const uint32_t pages_per_sector = MX25L3233F_SECTOR_SIZE / MX25L3233F_PAGE_SIZE;
    for (uint32_t i = 0; i < pages_per_sector; ++i) {
        flash_log_ring_write(&ring, page, sizeof(page));
    }
    /* Ровно region_size байт записано — указатель дошёл до конца региона и
     * сразу же завёрнут на начало (готов для следующей записи). */
    ASSERT_EQ(ring.wraps, 1u);
    ASSERT_EQ(ring.sectors_erased, 1u); /* только первая страница сектора вызывает erase */

    /* Ещё одна полная страница пишется уже во второй раз с начала региона —
     * первая страница сектора снова требует erase, а wraps не меняется, так
     * как до конца региона в этот раз ещё далеко. */
    flash_log_ring_write(&ring, page, sizeof(page));
    ASSERT_EQ(ring.wraps, 1u);
    ASSERT_EQ(ring.sectors_erased, 2u); /* второй проход снова стирает тот же сектор */
}

void test_storage_register(void)
{
    RUN_TEST(test_mx25l3233f_jedec_id);
    RUN_TEST(test_mx25l3233f_erase_program_read);
    RUN_TEST(test_mx25l3233f_page_program_rejects_boundary_cross);
    RUN_TEST(test_flash_log_ring_pages_and_erase);
    RUN_TEST(test_flash_log_ring_wraps_and_reerases);
}
