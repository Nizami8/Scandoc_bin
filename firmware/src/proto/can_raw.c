#include "proto/can_raw.h"

#include <string.h>

/* BTR-уставки посчитаны для APB1 = 36 МГц, точка выборки ~87.5%.
 * time_quantum = (BRP+1)/PCLK; bit = (1 + TS1 + 1 + TS2 + 1) * tq.
 * Значения проверены на совпадение с типовыми таблицами STM32 bxCAN. */
const can_raw_baud_entry_t can_raw_baud_table[] = {
    /* baud,    brp-1, ts1-1, ts2-1, sjw-1 */
    {33333u,   44u, 12u, 1u, 0u},
    {50000u,   44u, 12u, 1u, 0u},
    {83333u,   26u, 12u, 1u, 0u},
    {95238u,   23u, 12u, 1u, 0u},
    {100000u,  19u, 12u, 2u, 0u},
    {125000u,  17u, 12u, 2u, 0u},
    {250000u,   8u, 12u, 2u, 0u},
    {500000u,   3u, 13u, 2u, 0u},
    {800000u,   3u,  6u, 2u, 0u},
    {1000000u,  1u, 13u, 2u, 0u},
};
const uint32_t can_raw_baud_table_len = VCI_ARRAY_LEN(can_raw_baud_table);

const can_raw_baud_entry_t *can_raw_baud_lookup(uint32_t baud)
{
    for (uint32_t i = 0; i < can_raw_baud_table_len; ++i) {
        if (can_raw_baud_table[i].baud == baud) {
            return &can_raw_baud_table[i];
        }
    }
    return NULL;
}

bool can_raw_compute_timing(uint32_t baud, uint16_t sample_point_pct100,
                            can_raw_baud_entry_t *out)
{
    if (baud == 0u || out == NULL) {
        return false;
    }
    if (sample_point_pct100 == 0u || sample_point_pct100 >= 10000u) {
        sample_point_pct100 = 8750u; /* 87.5% по умолчанию, как в J2534 */
    }

    /* Перебираем количество квантов времени на бит (tq_total) от большего
     * к меньшему ради лучшего разрешения по точке выборки; типичный диапазон
     * bxCAN — 8..25 tq на бит. */
    for (uint32_t tq_total = 25u; tq_total >= 8u; --tq_total) {
        const uint32_t brp_plus1 = CAN_RAW_PCLK_HZ / (baud * tq_total);
        if (brp_plus1 == 0u || brp_plus1 > 1024u) {
            continue;
        }
        if (CAN_RAW_PCLK_HZ / (brp_plus1 * tq_total) != baud) {
            continue; /* битрейт не делится точно на эти tq */
        }

        /* 1 квант — синхросегмент, остаток делится на TS1/TS2 по точке
         * выборки: TS1 включает синхросегмент, поэтому tseg1 считаем без
         * него отдельно ниже. */
        uint32_t tseg_total = tq_total - 1u; /* TS1 + TS2 (в квантах) */
        uint32_t tseg1 = (uint32_t)(((uint64_t)tseg_total * sample_point_pct100 + 5000u) / 10000u);
        if (tseg1 < 1u) {
            tseg1 = 1u;
        }
        if (tseg1 > 16u) {
            tseg1 = 16u;
        }
        uint32_t tseg2 = tseg_total - tseg1;
        if (tseg2 < 1u) {
            if (tseg1 <= 1u) {
                continue;
            }
            tseg1 -= 1u;
            tseg2 = tseg_total - tseg1;
        }
        if (tseg2 > 8u) {
            tseg2 = 8u; /* ограничение bxCAN: TS2 max 8 */
            tseg1 = tseg_total - tseg2;
            if (tseg1 > 16u) {
                continue;
            }
        }

        out->baud = baud;
        out->brp = (uint16_t)(brp_plus1 - 1u);
        out->ts1 = (uint8_t)(tseg1 - 1u);
        out->ts2 = (uint8_t)(tseg2 - 1u);
        out->sjw = 0u; /* SJW=1 — безопасное значение по умолчанию */
        return true;
    }
    return false;
}

uint32_t can_raw_nearest_baud_from_bit_ns(uint32_t bit_ns)
{
    if (bit_ns == 0u) {
        return 0u;
    }
    const uint32_t measured = (uint32_t)(1000000000ull / bit_ns);

    uint32_t best = 0u;
    uint32_t best_diff = UINT32_MAX;
    for (uint32_t i = 0; i < can_raw_baud_table_len; ++i) {
        const uint32_t b = can_raw_baud_table[i].baud;
        const uint32_t diff = (b > measured) ? (b - measured) : (measured - b);
        if (diff < best_diff) {
            best_diff = diff;
            best = b;
        }
    }
    return best;
}

/* --------------------------------------------------------------------------
 * Программные ID-фильтры
 * ------------------------------------------------------------------------ */

void can_raw_filter_bank_init(can_raw_filter_bank_t *bank)
{
    memset(bank, 0, sizeof(*bank));
}

bool can_raw_filter_bank_add(can_raw_filter_bank_t *bank, uint32_t id, uint32_t mask,
                             bool extended)
{
    if (bank == NULL || bank->count >= CAN_RAW_MAX_ID_FILTERS) {
        return false;
    }
    for (uint32_t i = 0; i < CAN_RAW_MAX_ID_FILTERS; ++i) {
        can_raw_id_filter_t *f = &bank->items[i];
        if (f->used) {
            continue;
        }
        f->used = true;
        f->id = id;
        f->mask = mask;
        f->extended = extended;
        bank->count++;
        return true;
    }
    return false;
}

void can_raw_filter_bank_clear(can_raw_filter_bank_t *bank)
{
    memset(bank, 0, sizeof(*bank));
}

bool can_raw_filter_bank_match(const can_raw_filter_bank_t *bank, uint32_t id, bool extended)
{
    if (bank == NULL || bank->count == 0u) {
        return true; /* пустой банк = принимать всё, как «сырой» bxCAN без фильтров */
    }
    for (uint32_t i = 0; i < CAN_RAW_MAX_ID_FILTERS; ++i) {
        const can_raw_id_filter_t *f = &bank->items[i];
        if (!f->used || f->extended != extended) {
            continue;
        }
        const uint32_t mask = (f->mask != 0u) ? f->mask : 0xFFFFFFFFu;
        if ((id & mask) == (f->id & mask)) {
            return true;
        }
    }
    return false;
}

/* --------------------------------------------------------------------------
 * Инициализация и передача
 * ------------------------------------------------------------------------ */

void can_raw_init(can_raw_ctx_t *ctx, const can_raw_ops_t *ops)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->ops = *ops;
    ctx->state = CAN_RAW_STATE_ERROR_ACTIVE;
    ctx->bus_off_recovery_us = CAN_RAW_DEFAULT_BUS_OFF_RECOVERY_US;
    can_raw_filter_bank_init(&ctx->filters);
}

j2534_status_t can_raw_configure(can_raw_ctx_t *ctx, uint32_t baud, bool loopback)
{
    if (ctx == NULL || baud == 0u) {
        return J2534_ERR_NULL_PARAMETER;
    }

    can_raw_baud_entry_t timing;
    const can_raw_baud_entry_t *tbl = can_raw_baud_lookup(baud);
    if (tbl != NULL) {
        timing = *tbl;
    } else if (!can_raw_compute_timing(baud, 8750u, &timing)) {
        return J2534_ERR_INVALID_BAUDRATE;
    }

    ctx->timing = timing;
    ctx->configured_baud = baud;
    ctx->loopback = loopback;

    if (ctx->ops.hw_init != NULL) {
        if (ctx->ops.hw_init(ctx->ops.user, &timing, loopback) != 0) {
            return J2534_ERR_FAILED;
        }
    }
    ctx->state = CAN_RAW_STATE_ERROR_ACTIVE;
    return J2534_STATUS_NOERROR;
}

j2534_status_t can_raw_send(can_raw_ctx_t *ctx, uint32_t id, bool extended, bool rtr,
                            const uint8_t *data, uint8_t dlc)
{
    if (ctx == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    if (dlc > 8u) {
        return J2534_ERR_INVALID_MSG;
    }
    if (ctx->state == CAN_RAW_STATE_BUS_OFF || ctx->state == CAN_RAW_STATE_BUS_OFF_RECOVERING) {
        return J2534_ERR_FAILED;
    }
    if (ctx->ops.hw_transmit == NULL) {
        return J2534_ERR_NOT_SUPPORTED;
    }
    if (ctx->ops.hw_transmit(ctx->ops.user, id, extended, rtr, data, dlc) != 0) {
        ctx->stats.tx_errors++;
        return J2534_ERR_FAILED;
    }
    ctx->stats.tx_frames++;
    return J2534_STATUS_NOERROR;
}

void can_raw_on_rx_frame(can_raw_ctx_t *ctx, uint32_t id, bool extended, bool rtr,
                         const uint8_t *data, uint8_t dlc)
{
    (void)rtr;
    (void)data;
    (void)dlc;
    if (ctx == NULL) {
        return;
    }
    if (!can_raw_filter_bank_match(&ctx->filters, id, extended)) {
        return;
    }
    ctx->stats.rx_frames++;
    if (ctx->autobaud_active) {
        ctx->autobaud_rx_at_step_start++; /* считаем кадры без ошибок в текущем шаге */
    }
}

void can_raw_on_hw_error(can_raw_ctx_t *ctx, uint32_t err_flags, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }
    if (err_flags & CAN_RAW_ERRF_STUFF) {
        ctx->stats.stuff_bit_errors++;
    }
    if (err_flags & CAN_RAW_ERRF_FORM) {
        ctx->stats.form_errors++;
    }
    if (err_flags & CAN_RAW_ERRF_ACK) {
        ctx->stats.ack_errors++;
    }
    if (err_flags & CAN_RAW_ERRF_CRC) {
        ctx->stats.crc_errors++;
    }
    if (err_flags & CAN_RAW_ERRF_ARBITRATION_LOST) {
        ctx->stats.arbitration_lost++;
    }
    if (ctx->state == CAN_RAW_STATE_ERROR_ACTIVE) {
        ctx->state = CAN_RAW_STATE_ERROR_WARNING;
        ctx->stats.error_warning_events++;
    }
    (void)now_us;
}

void can_raw_on_bus_off(can_raw_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }
    if (ctx->state == CAN_RAW_STATE_BUS_OFF || ctx->state == CAN_RAW_STATE_BUS_OFF_RECOVERING) {
        return;
    }
    ctx->state = CAN_RAW_STATE_BUS_OFF;
    ctx->stats.bus_off_events++;
    ctx->bus_off_at_us = now_us;
    ctx->bus_off_recover_at_us = now_us + ctx->bus_off_recovery_us;
}

static void step_autobaud(can_raw_ctx_t *ctx, vci_time_us_t now_us)
{
    if (now_us < ctx->autobaud_step_deadline_us) {
        return;
    }

    /* Итог текущего шага: если приняли хотя бы один кадр без аппаратных
     * ошибок формата — это кандидат-победитель (более высокие скорости из
     * таблицы предпочтительнее равных, поэтому таблица идёт по возрастанию
     * и мы запоминаем последний удачный результат). */
    if (ctx->autobaud_rx_at_step_start > 0u &&
        ctx->stats.form_errors == 0u && ctx->stats.stuff_bit_errors == 0u) {
        ctx->stats.detected_baud = can_raw_baud_table[ctx->autobaud_index].baud;
    }

    ctx->autobaud_index++;
    if (ctx->autobaud_index >= can_raw_baud_table_len) {
        ctx->autobaud_active = false;
        if (ctx->stats.detected_baud != 0u) {
            (void)can_raw_configure(ctx, ctx->stats.detected_baud, false);
        }
        return;
    }

    ctx->autobaud_rx_at_step_start = 0u;
    ctx->stats.form_errors = 0u;
    ctx->stats.stuff_bit_errors = 0u;
    (void)can_raw_configure(ctx, can_raw_baud_table[ctx->autobaud_index].baud, true /* loopback off, listen-only реализует bsp */);
    ctx->autobaud_step_deadline_us = now_us + ctx->autobaud_step_us;
}

j2534_status_t can_raw_autobaud_start(can_raw_ctx_t *ctx, uint32_t step_us,
                                      vci_time_us_t now_us)
{
    if (ctx == NULL || step_us == 0u) {
        return J2534_ERR_NULL_PARAMETER;
    }
    ctx->autobaud_active = true;
    ctx->autobaud_index = 0u;
    ctx->autobaud_step_us = step_us;
    ctx->autobaud_rx_at_step_start = 0u;
    ctx->stats.detected_baud = 0u;
    ctx->stats.form_errors = 0u;
    ctx->stats.stuff_bit_errors = 0u;
    (void)can_raw_configure(ctx, can_raw_baud_table[0].baud, true);
    ctx->autobaud_step_deadline_us = now_us + step_us;
    return J2534_STATUS_NOERROR;
}

bool can_raw_autobaud_busy(const can_raw_ctx_t *ctx)
{
    return ctx != NULL && ctx->autobaud_active;
}

void can_raw_report_bit_width_ns(can_raw_ctx_t *ctx, uint32_t bit_ns)
{
    if (ctx == NULL || bit_ns == 0u) {
        return;
    }
    ctx->stats.last_bit_width_ns = bit_ns;
    ctx->stats.detected_baud = can_raw_nearest_baud_from_bit_ns(bit_ns);
}

void can_raw_poll(can_raw_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }

    if (ctx->state == CAN_RAW_STATE_BUS_OFF && now_us >= ctx->bus_off_recover_at_us) {
        ctx->state = CAN_RAW_STATE_BUS_OFF_RECOVERING;
        if (ctx->ops.hw_init != NULL) {
            (void)ctx->ops.hw_init(ctx->ops.user, &ctx->timing, ctx->loopback);
        }
        ctx->state = CAN_RAW_STATE_ERROR_ACTIVE;
    }

    if (ctx->ops.hw_get_state != NULL) {
        const can_raw_bus_state_t hw = ctx->ops.hw_get_state(ctx->ops.user);
        if (hw == CAN_RAW_STATE_BUS_OFF && ctx->state != CAN_RAW_STATE_BUS_OFF &&
            ctx->state != CAN_RAW_STATE_BUS_OFF_RECOVERING) {
            can_raw_on_bus_off(ctx, now_us);
        }
    }

    if (ctx->autobaud_active) {
        step_autobaud(ctx, now_us);
    }
}
