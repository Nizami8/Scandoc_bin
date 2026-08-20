/*
 * j1850.c — реализация скелета SAE J1850 VPW/PWM.
 *
 * ВНИМАНИЕ: см. предупреждение в j1850.h — тайминги и автомат НЕ проверены
 * на реальном трансивере. Перед использованием на живой шине обязательно
 * снять реальные осциллограммы и сверить с таблицами ниже.
 */
#include "proto/j1850.h"

#include <string.h>

void j1850_vpw_timing_defaults(j1850_vpw_timing_t *t)
{
    memset(t, 0, sizeof(*t));
    t->bit_nominal_us = 64u;
    t->short_pulse_us = 64u;
    t->long_pulse_us = 128u;
    t->sof_us = 200u;
    t->eod_us = 200u;
    t->eof_us = 280u;
    t->ifs_min_us = 300u;
    t->break_us = 300u;
}

void j1850_pwm_timing_defaults(j1850_pwm_timing_t *t)
{
    memset(t, 0, sizeof(*t));
    t->bit_us = 24u;     /* 1/41.6 кбит/с ≈ 24 мкс */
    t->tp1_us = 8u;       /* активная фаза «0» — треть битового интервала */
    t->tp2_us = 16u;      /* активная фаза «1» — две трети */
    t->sof_us = 48u;      /* SOF: 2 битовых интервала активного уровня */
    t->eod_us = 24u;
    t->eof_us = 48u;
    t->ifs_min_us = 96u;
}

uint8_t j1850_crc8(const uint8_t *data, uint32_t len)
{
    /* SAE J1850: полином 0x1D, init 0xFF, результат инвертируется (~crc). */
    uint8_t crc = 0xFFu;
    for (uint32_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x80u) {
                crc = (uint8_t)((crc << 1) ^ 0x1Du);
            } else {
                crc = (uint8_t)(crc << 1);
            }
        }
    }
    return (uint8_t)~crc;
}

void j1850_init(j1850_ctx_t *ctx, j1850_variant_t variant, const j1850_io_t *io,
                const j1850_ops_t *ops)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->variant = variant;
    j1850_vpw_timing_defaults(&ctx->vpw);
    j1850_pwm_timing_defaults(&ctx->pwm);
    ctx->io = *io;
    ctx->ops = *ops;
    ctx->state = J1850_ST_IDLE;
    ctx->rx_level = false; /* пассивный (низкий) уровень в покое */
}

bool j1850_busy(const j1850_ctx_t *ctx)
{
    return ctx->state != J1850_ST_IDLE && ctx->state != J1850_ST_RX_ACTIVE;
}

/* --------------------------------------------------------------------------
 * Передача
 *
 * VPW: бит кодируется длительностью импульса текущего уровня, уровень
 * переключается на каждый бит (см. j1850.h). PWM: битовый интервал
 * фиксирован, кодирует значение длительностью активной фазы в начале
 * интервала (упрощённая однопроводная модель — дифференциальная пара
 * Bus+/Bus- формируется в bsp).
 * ------------------------------------------------------------------------ */

static uint32_t vpw_bit_duration(const j1850_vpw_timing_t *t, bool level_active, bool bit)
{
    const bool want_short = (level_active && bit) || (!level_active && !bit);
    return want_short ? t->short_pulse_us : t->long_pulse_us;
}

static bool get_tx_bit(const j1850_ctx_t *ctx, uint32_t bit_index)
{
    const uint32_t byte_i = bit_index / 8u;
    const uint8_t mask = (uint8_t)(0x80u >> (bit_index % 8u));
    return (ctx->tx_buf[byte_i] & mask) != 0u;
}

j2534_status_t j1850_send(j1850_ctx_t *ctx, const uint8_t *data, uint32_t len, bool append_crc,
                          vci_time_us_t now_us)
{
    if (ctx == NULL || data == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    const uint32_t total = len + (append_crc ? 1u : 0u);
    if (len == 0u || total > VCI_J1850_MAX_MSG) {
        return J2534_ERR_INVALID_MSG;
    }
    if (j1850_busy(ctx)) {
        return J2534_ERR_BUFFER_FULL;
    }

    memcpy(ctx->tx_buf, data, len);
    if (append_crc) {
        ctx->tx_buf[len] = j1850_crc8(data, len);
    }
    ctx->tx_len = total;
    ctx->tx_pos_bit = 0u;
    ctx->state = J1850_ST_TX_SOF;
    ctx->tx_level = true; /* SOF — активный уровень */
    if (ctx->io.set_line != NULL) {
        ctx->io.set_line(ctx->io.user, true);
    }
    const uint32_t sof_us =
        (ctx->variant == J1850_VARIANT_VPW) ? ctx->vpw.sof_us : ctx->pwm.sof_us;
    ctx->next_event_at = now_us + sof_us;
    if (ctx->io.schedule_event != NULL) {
        ctx->io.schedule_event(ctx->io.user, sof_us);
    }
    return J2534_STATUS_NOERROR;
}

/* Отправляет очередной бит данных либо переходит к EOD, если данные
 * исчерпаны. Вынесено отдельно, чтобы J1850_ST_TX_SOF мог сразу отправить
 * первый бит без предупреждений компилятора о «сквозном» case. */
static void vpw_tx_send_next_bit(j1850_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx->tx_pos_bit >= ctx->tx_len * 8u) {
        ctx->state = J1850_ST_TX_EOD;
        ctx->tx_level = false;
        if (ctx->io.set_line != NULL) {
            ctx->io.set_line(ctx->io.user, false);
        }
        ctx->next_event_at = now_us + ctx->vpw.eod_us;
        if (ctx->io.schedule_event != NULL) {
            ctx->io.schedule_event(ctx->io.user, ctx->vpw.eod_us);
        }
        return;
    }
    const bool bit = get_tx_bit(ctx, ctx->tx_pos_bit);
    ctx->tx_level = !ctx->tx_level;
    const uint32_t dur = vpw_bit_duration(&ctx->vpw, ctx->tx_level, bit);
    if (ctx->io.set_line != NULL) {
        ctx->io.set_line(ctx->io.user, ctx->tx_level);
    }
    ctx->tx_pos_bit++;
    ctx->next_event_at = now_us + dur;
    if (ctx->io.schedule_event != NULL) {
        ctx->io.schedule_event(ctx->io.user, dur);
    }
}

/* Продвигает VPW-передачу на один шаг конечного автомата. now_us — текущее
 * время; вызывающий код (j1850_poll) гарантирует, что next_event_at достигнут. */
static void vpw_tx_step(j1850_ctx_t *ctx, vci_time_us_t now_us)
{
    switch (ctx->state) {
    case J1850_ST_TX_SOF:
        ctx->state = J1850_ST_TX_BITS;
        vpw_tx_send_next_bit(ctx, now_us);
        return;

    case J1850_ST_TX_BITS:
        vpw_tx_send_next_bit(ctx, now_us);
        return;

    case J1850_ST_TX_EOD:
        ctx->stats.frames_tx++;
        ctx->state = J1850_ST_IDLE;
        if (ctx->ops.on_tx_done != NULL) {
            ctx->ops.on_tx_done(ctx->ops.user, J2534_STATUS_NOERROR);
        }
        return;

    default:
        return;
    }
}

/* --------------------------------------------------------------------------
 * Приём (декодирование фронтов)
 * ------------------------------------------------------------------------ */

static void rx_reset(j1850_ctx_t *ctx)
{
    ctx->rx_len = 0u;
    ctx->rx_bit_count = 0u;
    ctx->rx_shift = 0u;
}

static void rx_push_bit(j1850_ctx_t *ctx, bool bit)
{
    ctx->rx_shift = (uint8_t)((ctx->rx_shift << 1) | (bit ? 1u : 0u));
    ctx->rx_bit_count++;
    if (ctx->rx_bit_count == 8u) {
        if (ctx->rx_len < VCI_J1850_MAX_MSG) {
            ctx->rx_buf[ctx->rx_len++] = ctx->rx_shift;
        }
        ctx->rx_shift = 0u;
        ctx->rx_bit_count = 0u;
    }
}

static void rx_finish(j1850_ctx_t *ctx)
{
    if (ctx->rx_len == 0u) {
        rx_reset(ctx);
        ctx->state = J1850_ST_IDLE;
        return;
    }

    uint32_t data_len = ctx->rx_len;
    uint32_t rx_status = 0u;
    if (data_len >= 2u) {
        const uint8_t crc = j1850_crc8(ctx->rx_buf, data_len - 1u);
        if (crc != ctx->rx_buf[data_len - 1u]) {
            ctx->stats.crc_errors++;
            /* CRC-ошибка не отбрасывает сообщение — важно видеть искажённый
             * трафик при реверс-инжиниринге, как и в K-line движке. */
        }
        data_len -= 1u;
    }

    ctx->stats.frames_rx++;
    if (ctx->ops.on_rx_msg != NULL) {
        ctx->ops.on_rx_msg(ctx->ops.user, ctx->rx_buf, data_len, rx_status);
    }
    rx_reset(ctx);
    ctx->state = J1850_ST_IDLE;
}

static void vpw_on_edge(j1850_ctx_t *ctx, bool new_level, uint32_t duration_us)
{
    /* duration_us — сколько удерживался уровень ДО этого фронта, то есть
     * уровень !new_level. Классифицируем как короткий/длинный импульс по
     * порогу на середине между short и long. */
    const uint32_t threshold = (ctx->vpw.short_pulse_us + ctx->vpw.long_pulse_us) / 2u;
    const bool prev_level = !new_level;

    if (duration_us >= ctx->vpw.ifs_min_us) {
        /* Слишком долгая пауза — это EOF/IFS предыдущего кадра, начинаем
         * новый приём с этого фронта. */
        rx_reset(ctx);
        ctx->state = J1850_ST_RX_ACTIVE;
        return;
    }

    if (ctx->state != J1850_ST_RX_ACTIVE) {
        /* Первый активный фронт после паузы — это SOF, данные начнутся со
         * следующего фронта. */
        ctx->state = J1850_ST_RX_ACTIVE;
        rx_reset(ctx);
        return;
    }

    if (duration_us > ctx->vpw.eod_us + (ctx->vpw.eod_us / 2u)) {
        /* Длинная пауза похожа на EOD/EOF — закрываем сообщение. */
        rx_finish(ctx);
        return;
    }

    const bool is_short = duration_us < threshold;
    const bool bit = is_short ? prev_level : !prev_level;
    rx_push_bit(ctx, bit);
}

static void pwm_on_edge(j1850_ctx_t *ctx, bool new_level, uint32_t duration_us)
{
    /* Упрощённая модель: интересен только фронт «активный -> пассивный»,
     * его длительность активной фазы сравнивается с tp1 (0) / tp2 (1).
     * ТРЕБУЕТ ПРОВЕРКИ НА ЖЕЛЕЗЕ — реальный PWM использует дифференциальную
     * пару и фиксированную привязку к началу битового интервала. */
    if (new_level) {
        return; /* интересует фронт окончания активной фазы */
    }
    if (ctx->state != J1850_ST_RX_ACTIVE) {
        ctx->state = J1850_ST_RX_ACTIVE;
        rx_reset(ctx);
        return;
    }
    const uint32_t mid = (ctx->pwm.tp1_us + ctx->pwm.tp2_us) / 2u;
    rx_push_bit(ctx, duration_us >= mid);
}

void j1850_on_edge(j1850_ctx_t *ctx, bool new_level, uint32_t duration_us, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }
    ctx->rx_level = new_level;
    ctx->rx_last_edge_us = now_us;

    if (ctx->variant == J1850_VARIANT_VPW) {
        vpw_on_edge(ctx, new_level, duration_us);
    } else {
        pwm_on_edge(ctx, new_level, duration_us);
    }
}

void j1850_poll(j1850_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }

    switch (ctx->state) {
    case J1850_ST_TX_SOF:
    case J1850_ST_TX_BITS:
    case J1850_ST_TX_EOD:
        if (now_us >= ctx->next_event_at) {
            vpw_tx_step(ctx, now_us);
        }
        break;

    case J1850_ST_RX_ACTIVE:
        if (ctx->rx_len != 0u &&
            (now_us - ctx->rx_last_edge_us) > (ctx->vpw.eof_us + ctx->vpw.ifs_min_us)) {
            rx_finish(ctx);
        }
        break;

    case J1850_ST_IDLE:
    default:
        break;
    }
}
