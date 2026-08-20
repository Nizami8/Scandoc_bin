#include "storage/mx25l3233f.h"

/* Коды команд MX25L3233F (стандартный JEDEC-совместимый набор SPI NOR). */
#define MX25L3233F_CMD_WRITE_ENABLE 0x06u
#define MX25L3233F_CMD_READ_STATUS 0x05u
#define MX25L3233F_CMD_READ_DATA 0x03u
#define MX25L3233F_CMD_PAGE_PROGRAM 0x02u
#define MX25L3233F_CMD_SECTOR_ERASE 0x20u
#define MX25L3233F_CMD_READ_JEDEC_ID 0x9Fu

#define MX25L3233F_SR_WIP 0x01u /* Write In Progress */

/* Ограничение на число опросов WIP, чтобы неисправный/неподключённый чип
 * (или ошибка в моке при юнит-тестах) не подвешивал вызывающий код
 * навечно — по аналогии с BSP_CLOCK_WAIT_ATTEMPTS в bsp/bsp.c. Даже самое
 * долгое стирание сектора MX25L3233F (десятки мс) укладывается в этот
 * бюджет при реальной SPI-скорости; на хосте (юнит-тесты) мок отвечает
 * "готово" сразу же, так что лимит там не используется. */
#define MX25L3233F_BUSY_WAIT_ATTEMPTS 1000000u

static void cs(mx25l3233f_ctx_t *ctx, bool select)
{
    ctx->ops.cs_select(ctx->ops.user, select);
}

static uint8_t xfer(mx25l3233f_ctx_t *ctx, uint8_t tx)
{
    return ctx->ops.transfer_byte(ctx->ops.user, tx);
}

static void send_addr24(mx25l3233f_ctx_t *ctx, uint32_t addr)
{
    (void)xfer(ctx, (uint8_t)((addr >> 16) & 0xFFu));
    (void)xfer(ctx, (uint8_t)((addr >> 8) & 0xFFu));
    (void)xfer(ctx, (uint8_t)(addr & 0xFFu));
}

void mx25l3233f_init(mx25l3233f_ctx_t *ctx, const mx25l3233f_ops_t *ops)
{
    if (ctx == NULL || ops == NULL) {
        return;
    }
    ctx->ops = *ops;
}

void mx25l3233f_read_jedec_id(mx25l3233f_ctx_t *ctx, uint8_t out[3])
{
    if (ctx == NULL || out == NULL) {
        return;
    }
    cs(ctx, true);
    (void)xfer(ctx, MX25L3233F_CMD_READ_JEDEC_ID);
    out[0] = xfer(ctx, 0xFFu);
    out[1] = xfer(ctx, 0xFFu);
    out[2] = xfer(ctx, 0xFFu);
    cs(ctx, false);
}

bool mx25l3233f_jedec_id_is_valid(const uint8_t id[3])
{
    if (id == NULL) {
        return false;
    }
    return id[0] == MX25L3233F_JEDEC_MANUFACTURER_ID && id[1] == MX25L3233F_JEDEC_MEMORY_TYPE &&
           id[2] == MX25L3233F_JEDEC_CAPACITY_ID;
}

uint8_t mx25l3233f_read_status(mx25l3233f_ctx_t *ctx)
{
    if (ctx == NULL) {
        return 0u;
    }
    cs(ctx, true);
    (void)xfer(ctx, MX25L3233F_CMD_READ_STATUS);
    const uint8_t sr = xfer(ctx, 0xFFu);
    cs(ctx, false);
    return sr;
}

bool mx25l3233f_is_busy(mx25l3233f_ctx_t *ctx)
{
    return (mx25l3233f_read_status(ctx) & MX25L3233F_SR_WIP) != 0u;
}

static bool wait_ready(mx25l3233f_ctx_t *ctx)
{
    for (uint32_t i = 0; i < MX25L3233F_BUSY_WAIT_ATTEMPTS; ++i) {
        if (!mx25l3233f_is_busy(ctx)) {
            return true;
        }
    }
    return false; /* тайм-аут — чип не отвечает/неисправен, см. TODO(hardware-validation) */
}

static void write_enable(mx25l3233f_ctx_t *ctx)
{
    cs(ctx, true);
    (void)xfer(ctx, MX25L3233F_CMD_WRITE_ENABLE);
    cs(ctx, false);
}

bool mx25l3233f_read(mx25l3233f_ctx_t *ctx, uint32_t addr, uint8_t *buf, uint32_t len)
{
    if (ctx == NULL || buf == NULL) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    cs(ctx, true);
    (void)xfer(ctx, MX25L3233F_CMD_READ_DATA);
    send_addr24(ctx, addr);
    for (uint32_t i = 0; i < len; ++i) {
        buf[i] = xfer(ctx, 0xFFu);
    }
    cs(ctx, false);
    return true;
}

bool mx25l3233f_page_program(mx25l3233f_ctx_t *ctx, uint32_t addr, const uint8_t *data,
                             uint32_t len)
{
    if (ctx == NULL || data == NULL || len == 0u || len > MX25L3233F_PAGE_SIZE) {
        return false;
    }
    const uint32_t offset_in_page = addr % MX25L3233F_PAGE_SIZE;
    if (offset_in_page + len > MX25L3233F_PAGE_SIZE) {
        return false; /* пересечение границы страницы — ответственность вызывающего кода */
    }

    write_enable(ctx);
    cs(ctx, true);
    (void)xfer(ctx, MX25L3233F_CMD_PAGE_PROGRAM);
    send_addr24(ctx, addr);
    for (uint32_t i = 0; i < len; ++i) {
        (void)xfer(ctx, data[i]);
    }
    cs(ctx, false);
    return wait_ready(ctx);
}

bool mx25l3233f_sector_erase(mx25l3233f_ctx_t *ctx, uint32_t addr)
{
    if (ctx == NULL || (addr % MX25L3233F_SECTOR_SIZE) != 0u) {
        return false;
    }

    write_enable(ctx);
    cs(ctx, true);
    (void)xfer(ctx, MX25L3233F_CMD_SECTOR_ERASE);
    send_addr24(ctx, addr);
    cs(ctx, false);
    return wait_ready(ctx);
}
