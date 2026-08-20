#include "proto/isotp.h"

#include <string.h>

/* Сколько байт полезной нагрузки помещается в кадр при текущей адресации. */
static uint8_t addr_offset(const isotp_ctx_t *ctx)
{
    return ctx->cfg.extended_addr ? 1u : 0u;
}

uint32_t isotp_stmin_to_us(uint8_t stmin)
{
    if (stmin <= 0x7Fu) {
        return (uint32_t)stmin * 1000u;
    }
    if (stmin >= 0xF1u && stmin <= 0xF9u) {
        return (uint32_t)(stmin - 0xF0u) * 100u;
    }
    return 127000u;
}

uint8_t isotp_us_to_stmin(uint32_t us)
{
    if (us == 0u) {
        return 0u;
    }
    if (us < 1000u) {
        uint32_t hundreds = (us + 99u) / 100u;
        if (hundreds < 1u) {
            hundreds = 1u;
        }
        if (hundreds > 9u) {
            hundreds = 9u;
        }
        return (uint8_t)(0xF0u + hundreds);
    }
    uint32_t ms = us / 1000u;
    if (ms > 127u) {
        ms = 127u;
    }
    return (uint8_t)ms;
}

void isotp_cfg_defaults(isotp_cfg_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->pad_byte = 0x00u;
    cfg->wft_max = 8u;
    cfg->n_bs_us = ISOTP_DEFAULT_N_BS_US;
    cfg->n_cr_us = ISOTP_DEFAULT_N_CR_US;
    cfg->n_as_us = ISOTP_DEFAULT_N_AS_US;
}

void isotp_init(isotp_ctx_t *ctx, const isotp_cfg_t *cfg, const isotp_ops_t *ops)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->cfg = *cfg;
    ctx->ops = *ops;
    if (ctx->cfg.n_bs_us == 0u) {
        ctx->cfg.n_bs_us = ISOTP_DEFAULT_N_BS_US;
    }
    if (ctx->cfg.n_cr_us == 0u) {
        ctx->cfg.n_cr_us = ISOTP_DEFAULT_N_CR_US;
    }
    if (ctx->cfg.n_as_us == 0u) {
        ctx->cfg.n_as_us = ISOTP_DEFAULT_N_AS_US;
    }
}

void isotp_reset(isotp_ctx_t *ctx)
{
    ctx->tx_state = ISOTP_TX_IDLE;
    ctx->tx_len = 0u;
    ctx->tx_pos = 0u;
    ctx->tx_sn = 0u;
    ctx->tx_wft_count = 0u;
    ctx->rx_state = ISOTP_RX_IDLE;
    ctx->rx_len = 0u;
    ctx->rx_pos = 0u;
    ctx->rx_sn = 0u;
    ctx->rx_bs_counter = 0u;
    ctx->rx_status_flags = 0u;
}

bool isotp_busy(const isotp_ctx_t *ctx)
{
    return ctx->tx_state != ISOTP_TX_IDLE || ctx->rx_state != ISOTP_RX_IDLE;
}

/* Базовые флаги rx_status, зависящие от конфигурации канала. */
static uint32_t base_rx_status(const isotp_ctx_t *ctx)
{
    uint32_t st = 0u;
    if (ctx->cfg.extended_can_id) {
        st |= J2534_RX_CAN_29BIT_ID;
    }
    if (ctx->cfg.extended_addr) {
        st |= J2534_RX_ISO15765_ADDR_TYPE;
    }
    return st;
}

/* Отправляет кадр, при необходимости дополняя его до 8 байт. */
static int emit_frame(isotp_ctx_t *ctx, uint8_t *frame, uint8_t used)
{
    uint8_t dlc = used;
    if (ctx->cfg.padding && used < 8u) {
        memset(&frame[used], ctx->cfg.pad_byte, (size_t)(8u - used));
        dlc = 8u;
    }
    const int rc =
        ctx->ops.send_frame(ctx->ops.user, ctx->cfg.tx_id, ctx->cfg.extended_can_id, frame, dlc);
    if (rc == 0) {
        ctx->stats.tx_frames++;
    }
    return rc;
}

/* Кладёт байт расширенной адресации в начало кадра, если он включён. */
static uint8_t frame_begin(const isotp_ctx_t *ctx, uint8_t *frame)
{
    if (ctx->cfg.extended_addr) {
        frame[0] = ctx->cfg.addr_ext_tx;
        return 1u;
    }
    return 0u;
}

static void tx_finish(isotp_ctx_t *ctx, j2534_status_t status)
{
    ctx->tx_state = ISOTP_TX_IDLE;
    ctx->tx_len = 0u;
    ctx->tx_pos = 0u;
    ctx->tx_wft_count = 0u;
    if (status == J2534_STATUS_NOERROR) {
        ctx->stats.tx_msgs++;
    }
    if (ctx->ops.on_tx_done != NULL) {
        ctx->ops.on_tx_done(ctx->ops.user, status);
    }
}

/* --------------------------------------------------------------------------
 * Передача
 * ------------------------------------------------------------------------ */

static j2534_status_t send_single_frame(isotp_ctx_t *ctx, const uint8_t *data, uint32_t len)
{
    uint8_t frame[8];
    uint8_t k = frame_begin(ctx, frame);
    frame[k++] = (uint8_t)((ISOTP_PCI_SF << 4) | (uint8_t)len);
    memcpy(&frame[k], data, len);
    k = (uint8_t)(k + len);
    return (emit_frame(ctx, frame, k) == 0) ? J2534_STATUS_NOERROR : J2534_ERR_FAILED;
}

static j2534_status_t send_first_frame(isotp_ctx_t *ctx, vci_time_us_t now_us)
{
    uint8_t frame[8];
    uint8_t k = frame_begin(ctx, frame);
    frame[k++] = (uint8_t)((ISOTP_PCI_FF << 4) | (uint8_t)((ctx->tx_len >> 8) & 0x0Fu));
    frame[k++] = (uint8_t)(ctx->tx_len & 0xFFu);

    const uint8_t payload = (uint8_t)(8u - k);
    memcpy(&frame[k], ctx->tx_buf, payload);
    if (emit_frame(ctx, frame, 8u) != 0) {
        return J2534_ERR_FAILED;
    }

    ctx->tx_pos = payload;
    ctx->tx_sn = 1u;
    ctx->tx_state = ISOTP_TX_WAIT_FC;
    ctx->tx_deadline = now_us + ctx->cfg.n_bs_us;
    return J2534_STATUS_NOERROR;
}

/* Отправляет один CF. Возвращает false при ошибке драйвера. */
static bool send_next_cf(isotp_ctx_t *ctx, vci_time_us_t now_us)
{
    uint8_t frame[8];
    uint8_t k = frame_begin(ctx, frame);
    frame[k++] = (uint8_t)((ISOTP_PCI_CF << 4) | (ctx->tx_sn & 0x0Fu));

    uint32_t remaining = ctx->tx_len - ctx->tx_pos;
    uint8_t chunk = (uint8_t)(8u - k);
    if (remaining < chunk) {
        chunk = (uint8_t)remaining;
    }
    memcpy(&frame[k], &ctx->tx_buf[ctx->tx_pos], chunk);
    k = (uint8_t)(k + chunk);

    if (emit_frame(ctx, frame, k) != 0) {
        return false;
    }

    ctx->tx_pos += chunk;
    ctx->tx_sn = (uint8_t)((ctx->tx_sn + 1u) & 0x0Fu);
    ctx->tx_next_cf_at = now_us + ctx->tx_stmin_us;

    if (ctx->tx_bs_remaining != 0u) {
        ctx->tx_bs_remaining--;
    }
    return true;
}

j2534_status_t isotp_send(isotp_ctx_t *ctx, const uint8_t *data, uint32_t len,
                          vci_time_us_t now_us)
{
    if (ctx == NULL || data == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    if (len == 0u || len > VCI_ISOTP_MAX_LEN) {
        return J2534_ERR_INVALID_MSG;
    }
    if (ctx->tx_state != ISOTP_TX_IDLE) {
        return J2534_ERR_BUFFER_FULL;
    }

    const uint8_t sf_max = (uint8_t)(7u - addr_offset(ctx));
    if (len <= sf_max) {
        const j2534_status_t st = send_single_frame(ctx, data, len);
        if (st == J2534_STATUS_NOERROR) {
            ctx->stats.tx_msgs++;
            if (ctx->ops.on_tx_done != NULL) {
                ctx->ops.on_tx_done(ctx->ops.user, J2534_STATUS_NOERROR);
            }
        }
        return st;
    }

    memcpy(ctx->tx_buf, data, len);
    ctx->tx_len = len;
    ctx->tx_pos = 0u;
    ctx->tx_wft_count = 0u;
    ctx->tx_stmin_us = 0u;
    ctx->tx_bs_remaining = 0u;

    const j2534_status_t st = send_first_frame(ctx, now_us);
    if (st != J2534_STATUS_NOERROR) {
        ctx->tx_state = ISOTP_TX_IDLE;
        ctx->tx_len = 0u;
    }
    return st;
}

/* --------------------------------------------------------------------------
 * Приём
 * ------------------------------------------------------------------------ */

static void send_flow_control(isotp_ctx_t *ctx, uint8_t fs)
{
    uint8_t frame[8];
    uint8_t k = frame_begin(ctx, frame);
    frame[k++] = (uint8_t)((ISOTP_PCI_FC << 4) | (fs & 0x0Fu));
    frame[k++] = ctx->cfg.bs;
    frame[k++] = ctx->cfg.stmin;
    (void)emit_frame(ctx, frame, k);
}

static void rx_abort(isotp_ctx_t *ctx)
{
    ctx->rx_state = ISOTP_RX_IDLE;
    ctx->rx_len = 0u;
    ctx->rx_pos = 0u;
    ctx->rx_bs_counter = 0u;
}

static void rx_deliver(isotp_ctx_t *ctx)
{
    ctx->stats.rx_msgs++;
    if (ctx->ops.on_rx_msg != NULL) {
        ctx->ops.on_rx_msg(ctx->ops.user, ctx->rx_buf, ctx->rx_len, ctx->rx_status_flags);
    }
    rx_abort(ctx);
}

/* Обрабатывает FC, адресованный нашей передаче. */
static void handle_fc(isotp_ctx_t *ctx, const uint8_t *pci, uint8_t avail, vci_time_us_t now_us)
{
    if (avail < 3u) {
        return; /* усечённый FC игнорируем: ждём корректный до N_Bs */
    }
    const uint8_t fs = (uint8_t)(pci[0] & 0x0Fu);
    const uint8_t bs = pci[1];
    const uint8_t stmin = pci[2];

    ctx->stats.fc_seen = true;
    ctx->stats.last_fc_bs = bs;
    ctx->stats.last_fc_stmin = stmin;
    ctx->stats.last_fc_stmin_us = isotp_stmin_to_us(stmin);

    if (ctx->tx_state == ISOTP_TX_IDLE) {
        return; /* FC без активной передачи — только статистика */
    }

    switch (fs) {
    case ISOTP_FS_CTS:
        ctx->tx_block_limited = (bs != 0u);
        ctx->tx_bs_remaining = bs;
        ctx->tx_stmin_us = isotp_stmin_to_us(stmin);
        ctx->tx_next_cf_at = now_us; /* первый CF блока можно слать сразу */
        ctx->tx_wft_count = 0u;
        ctx->tx_state = ISOTP_TX_SENDING_CF;
        break;

    case ISOTP_FS_WAIT:
        ctx->stats.fc_wait_count++;
        ctx->tx_wft_count++;
        if (ctx->cfg.wft_max != 0u && ctx->tx_wft_count > ctx->cfg.wft_max) {
            tx_finish(ctx, J2534_ERR_TIMEOUT);
            return;
        }
        ctx->tx_state = ISOTP_TX_WAIT_FC;
        ctx->tx_deadline = now_us + ctx->cfg.n_bs_us;
        break;

    case ISOTP_FS_OVFLW:
    default:
        ctx->stats.fc_overflow_count++;
        tx_finish(ctx, J2534_ERR_BUFFER_OVERFLOW);
        break;
    }
}

bool isotp_on_can_frame(isotp_ctx_t *ctx, uint32_t id, bool ext_id, const uint8_t *data,
                        uint8_t dlc, vci_time_us_t now_us)
{
    if (ctx == NULL || data == NULL) {
        return false;
    }
    if (ext_id != ctx->cfg.extended_can_id) {
        return false;
    }
    if (id != ctx->cfg.rx_id) {
        return false;
    }

    const uint8_t off = addr_offset(ctx);
    if (dlc <= off) {
        return false;
    }
    if (ctx->cfg.extended_addr && data[0] != ctx->cfg.addr_ext_rx) {
        return false;
    }

    const uint8_t *pci = &data[off];
    const uint8_t avail = (uint8_t)(dlc - off);
    const uint8_t type = (uint8_t)(pci[0] >> 4);

    ctx->stats.rx_frames++;
    ctx->rx_status_flags = base_rx_status(ctx);

    switch (type) {
    case ISOTP_PCI_SF: {
        const uint8_t len = (uint8_t)(pci[0] & 0x0Fu);
        if (len == 0u || len > (uint8_t)(avail - 1u)) {
            ctx->stats.err_padding++;
            ctx->rx_status_flags |= J2534_RX_ISO15765_PADDING_ERROR;
            return true;
        }
        rx_abort(ctx);
        memcpy(ctx->rx_buf, &pci[1], len);
        ctx->rx_len = len;
        rx_deliver(ctx);
        return true;
    }

    case ISOTP_PCI_FF: {
        if (avail < 2u) {
            return true;
        }
        const uint32_t total = (uint32_t)(((uint32_t)(pci[0] & 0x0Fu) << 8) | pci[1]);
        if (total <= (uint32_t)(7u - off)) {
            return true; /* FF с длиной, помещающейся в SF — некорректен */
        }
        if (total > VCI_ISOTP_MAX_LEN) {
            ctx->stats.err_overflow++;
            send_flow_control(ctx, ISOTP_FS_OVFLW);
            rx_abort(ctx);
            return true;
        }

        const uint8_t first = (uint8_t)(avail - 2u);
        memcpy(ctx->rx_buf, &pci[2], first);
        ctx->rx_len = total;
        ctx->rx_pos = first;
        ctx->rx_sn = 1u;
        ctx->rx_bs_counter = 0u;
        ctx->rx_state = ISOTP_RX_RECEIVING;
        ctx->rx_deadline = now_us + ctx->cfg.n_cr_us;

        if (ctx->ops.on_rx_start != NULL) {
            ctx->ops.on_rx_start(ctx->ops.user, total,
                                 ctx->rx_status_flags | J2534_RX_START_OF_MESSAGE);
        }
        send_flow_control(ctx, ISOTP_FS_CTS);
        return true;
    }

    case ISOTP_PCI_CF: {
        if (ctx->rx_state != ISOTP_RX_RECEIVING) {
            return true; /* CF без FF — игнорируем */
        }
        const uint8_t sn = (uint8_t)(pci[0] & 0x0Fu);
        if (sn != ctx->rx_sn) {
            ctx->stats.err_wrong_sn++;
            rx_abort(ctx);
            return true;
        }
        ctx->rx_sn = (uint8_t)((ctx->rx_sn + 1u) & 0x0Fu);

        uint32_t remaining = ctx->rx_len - ctx->rx_pos;
        uint8_t chunk = (uint8_t)(avail - 1u);
        if (remaining < chunk) {
            chunk = (uint8_t)remaining;
        }
        memcpy(&ctx->rx_buf[ctx->rx_pos], &pci[1], chunk);
        ctx->rx_pos += chunk;
        ctx->rx_deadline = now_us + ctx->cfg.n_cr_us;

        if (ctx->rx_pos >= ctx->rx_len) {
            rx_deliver(ctx);
            return true;
        }

        ctx->rx_bs_counter++;
        if (ctx->cfg.bs != 0u && ctx->rx_bs_counter >= ctx->cfg.bs) {
            ctx->rx_bs_counter = 0u;
            send_flow_control(ctx, ISOTP_FS_CTS); /* открываем следующий блок */
        }
        return true;
    }

    case ISOTP_PCI_FC:
        handle_fc(ctx, pci, avail, now_us);
        return true;

    default:
        return true;
    }
}

/* --------------------------------------------------------------------------
 * Периодическая обработка
 * ------------------------------------------------------------------------ */

void isotp_poll(isotp_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }

    if (ctx->rx_state == ISOTP_RX_RECEIVING && now_us >= ctx->rx_deadline) {
        ctx->stats.err_timeout_n_cr++;
        rx_abort(ctx);
    }

    switch (ctx->tx_state) {
    case ISOTP_TX_WAIT_FC:
        if (now_us >= ctx->tx_deadline) {
            ctx->stats.err_timeout_n_bs++;
            tx_finish(ctx, J2534_ERR_TIMEOUT);
        }
        break;

    case ISOTP_TX_SENDING_CF:
        while (ctx->tx_state == ISOTP_TX_SENDING_CF && now_us >= ctx->tx_next_cf_at) {
            if (!send_next_cf(ctx, now_us)) {
                tx_finish(ctx, J2534_ERR_FAILED);
                break;
            }
            if (ctx->tx_pos >= ctx->tx_len) {
                tx_finish(ctx, J2534_STATUS_NOERROR);
                break;
            }
            /* Блок исчерпан — ждём очередной FC. При BS=0 блок бесконечный,
             * поэтому счётчик не используется (tx_block_limited == false). */
            if (ctx->tx_block_limited && ctx->tx_bs_remaining == 0u) {
                ctx->tx_state = ISOTP_TX_WAIT_FC;
                ctx->tx_deadline = now_us + ctx->cfg.n_bs_us;
                break;
            }
            if (ctx->tx_stmin_us != 0u) {
                break; /* следующий CF отправим по истечении STmin */
            }
        }
        break;

    case ISOTP_TX_IDLE:
    default:
        break;
    }
}
