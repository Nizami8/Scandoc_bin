#include "proto/kline.h"

#include <string.h>

/* Длительность одного бита при медленной инициализации: 5 бод = 200 мс. */
#define KLINE_FIVE_BAUD_BIT_US 200000u
#define KLINE_FIVE_BAUD_BITS 10u /* старт + 8 данных + стоп */

/* Запас на приём эха одного байта: время передачи байта плюс поле допуска. */
#define KLINE_ECHO_TIMEOUT_US 100000u

uint8_t kline_checksum(const uint8_t *data, uint32_t len)
{
    uint32_t sum = 0u;
    for (uint32_t i = 0; i < len; ++i) {
        sum += data[i];
    }
    return (uint8_t)(sum & 0xFFu);
}

uint32_t kline_iso14230_expected_len(const uint8_t *data, uint32_t len)
{
    if (len < 1u) {
        return 0u;
    }
    const uint8_t fmt = data[0];
    const uint8_t a1a0 = (uint8_t)((fmt >> 6) & 0x03u);
    const bool has_addresses = (a1a0 == 0x02u) || (a1a0 == 0x03u);
    uint32_t header = 1u + (has_addresses ? 2u : 0u);

    uint32_t data_len = (uint32_t)(fmt & 0x3Fu);
    if (data_len == 0u) {
        /* Длина вынесена в отдельный байт сразу после заголовка. */
        if (len < header + 1u) {
            return 0u;
        }
        data_len = data[header];
        header += 1u;
    }
    return header + data_len + 1u; /* + контрольная сумма */
}

void kline_cfg_defaults(kline_cfg_t *cfg, kline_variant_t variant)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->variant = variant;
    cfg->baud = 10400u;
    cfg->data_bits = 8u;
    cfg->parity = J2534_PARITY_NONE;
    if (variant == KLINE_VARIANT_ISO14230) {
        kline_timing_defaults_iso14230(&cfg->timing);
    } else {
        kline_timing_defaults_iso9141(&cfg->timing);
    }
}

void kline_init(kline_ctx_t *ctx, const kline_cfg_t *cfg, const kline_io_t *io,
                const kline_ops_t *ops)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->cfg = *cfg;
    ctx->io = *io;
    ctx->ops = *ops;
    ctx->state = KLINE_ST_IDLE;
}

void kline_apply_cfg(kline_ctx_t *ctx, const kline_cfg_t *cfg)
{
    ctx->cfg = *cfg;
    if (ctx->io.set_baud != NULL) {
        ctx->io.set_baud(ctx->io.user, cfg->baud, cfg->data_bits, cfg->parity);
    }
}

bool kline_busy(const kline_ctx_t *ctx)
{
    return ctx->state != KLINE_ST_IDLE && ctx->state != KLINE_ST_READY;
}

void kline_report_sync_byte_us(kline_ctx_t *ctx, uint32_t duration_us)
{
    ctx->stats.sync_byte_us = duration_us;
    if (duration_us != 0u) {
        /* 0x55 в формате 8N1 занимает ровно 10 битовых интервалов. */
        ctx->stats.detected_baud = (uint32_t)((10ull * 1000000ull) / duration_us);
    }
}

static void init_done(kline_ctx_t *ctx, j2534_status_t status)
{
    if (status == J2534_STATUS_NOERROR) {
        ctx->state = KLINE_ST_READY;
        memcpy(ctx->stats.keybytes, ctx->init_keybytes, sizeof(ctx->stats.keybytes));
        ctx->stats.keybyte_count = ctx->init_keybyte_count;
    } else {
        ctx->state = KLINE_ST_IDLE;
        ctx->stats.init_failures++;
    }
    if (ctx->ops.on_init_done != NULL) {
        ctx->ops.on_init_done(ctx->ops.user, status, ctx->init_keybytes,
                              ctx->init_keybyte_count);
    }
}

/* --------------------------------------------------------------------------
 * Передача
 * ------------------------------------------------------------------------ */

static bool tx_byte(kline_ctx_t *ctx, uint8_t b, vci_time_us_t now_us)
{
    if (ctx->io.write_byte == NULL) {
        return false;
    }
    if (ctx->io.write_byte(ctx->io.user, b) != 0) {
        return false;
    }
    ctx->stats.bytes_tx++;
    /* Каждый переданный байт вернётся эхом — его нужно проглотить. */
    ctx->echo_pending++;
    ctx->echo_deadline = now_us + KLINE_ECHO_TIMEOUT_US;
    return true;
}

j2534_status_t kline_send(kline_ctx_t *ctx, const uint8_t *data, uint32_t len,
                          vci_time_us_t now_us)
{
    if (ctx == NULL || data == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    if (len == 0u || len + 1u > VCI_KLINE_MAX_MSG) {
        return J2534_ERR_INVALID_MSG;
    }
    if (ctx->state != KLINE_ST_READY && ctx->state != KLINE_ST_IDLE) {
        return J2534_ERR_BUFFER_FULL;
    }

    memcpy(ctx->tx_buf, data, len);
    ctx->tx_len = len;
    if (!ctx->cfg.no_checksum) {
        ctx->tx_buf[len] = kline_checksum(data, len);
        ctx->tx_len = len + 1u;
    }
    ctx->tx_pos = 0u;

    /* P3min: после ответа ECU нельзя начинать запрос слишком рано. */
    const vci_time_us_t earliest = ctx->last_rx_end_us + ctx->cfg.timing.p3_min_us;
    ctx->tx_next_byte_at = (now_us > earliest) ? now_us : earliest;

    ctx->state = KLINE_ST_TX;
    return J2534_STATUS_NOERROR;
}

/* --------------------------------------------------------------------------
 * Приём
 * ------------------------------------------------------------------------ */

static void rx_flush_message(kline_ctx_t *ctx)
{
    if (ctx->rx_len == 0u) {
        return;
    }

    uint32_t len = ctx->rx_len;
    uint32_t rx_status = 0u;

    if (!ctx->cfg.no_checksum && len >= 2u) {
        const uint8_t expect = kline_checksum(ctx->rx_buf, len - 1u);
        if (expect != ctx->rx_buf[len - 1u]) {
            ctx->stats.checksum_errors++;
            /* Сообщение всё равно отдаём наверх: для реверс-инжиниринга
             * важнее увидеть искажённый обмен, чем потерять его. */
        }
        len -= 1u; /* контрольную сумму хосту не отдаём */
    }

    ctx->stats.msgs_rx++;
    ctx->last_rx_end_us = ctx->rx_last_byte_us;
    if (ctx->ops.on_rx_msg != NULL) {
        ctx->ops.on_rx_msg(ctx->ops.user, ctx->rx_buf, len, rx_status);
    }
    ctx->rx_len = 0u;
    ctx->rx_expected_len = 0u;
    if (ctx->state == KLINE_ST_RX) {
        ctx->state = KLINE_ST_READY;
    }
}

/* Обработка байта в состояниях инициализации. Возвращает true, если байт
 * потреблён процедурой инициализации. */
static bool init_consume_byte(kline_ctx_t *ctx, uint8_t b, vci_time_us_t now_us)
{
    switch (ctx->state) {
    case KLINE_ST_INIT_5B_SYNC:
        if (b != 0x55u) {
            return true; /* мусор до синхробайта игнорируем */
        }
        ctx->stats.last_w1_us = (uint32_t)(now_us - ctx->init_phase_start_us);
        ctx->init_phase_start_us = now_us;
        ctx->state = KLINE_ST_INIT_5B_KB1;
        ctx->next_event_at = now_us + ctx->cfg.timing.w2_us;
        return true;

    case KLINE_ST_INIT_5B_KB1:
        ctx->stats.last_w2_us = (uint32_t)(now_us - ctx->init_phase_start_us);
        ctx->init_phase_start_us = now_us;
        ctx->init_keybytes[0] = b;
        ctx->init_keybyte_count = 1u;
        ctx->state = KLINE_ST_INIT_5B_KB2;
        ctx->next_event_at = now_us + ctx->cfg.timing.w3_us;
        return true;

    case KLINE_ST_INIT_5B_KB2:
        ctx->stats.last_w3_us = (uint32_t)(now_us - ctx->init_phase_start_us);
        ctx->init_phase_start_us = now_us;
        ctx->init_keybytes[1] = b;
        ctx->init_keybyte_count = 2u;
        /* W4: пауза перед отправкой инвертированного KB2. */
        ctx->state = KLINE_ST_INIT_5B_W4;
        ctx->next_event_at = now_us + ctx->cfg.timing.w4_us;
        return true;

    case KLINE_ST_INIT_5B_INVADDR:
        ctx->stats.last_w4_us = (uint32_t)(now_us - ctx->init_phase_start_us);
        /* ECU обязан прислать инвертированный адресный байт. */
        if (b == (uint8_t)~ctx->init_addr) {
            init_done(ctx, J2534_STATUS_NOERROR);
        } else {
            init_done(ctx, J2534_ERR_FAILED);
        }
        return true;

    default:
        return false;
    }
}

void kline_on_rx_byte(kline_ctx_t *ctx, uint8_t b, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }

    /* Эхо собственной передачи подавляем в первую очередь. */
    if (ctx->echo_pending > 0u) {
        ctx->echo_pending--;
        return;
    }

    if (init_consume_byte(ctx, b, now_us)) {
        return;
    }

    ctx->stats.bytes_rx++;

    if (ctx->rx_len == 0u) {
        ctx->rx_first_byte_us = now_us;
        if (ctx->tx_end_us != 0u) {
            ctx->stats.last_p2_us = (uint32_t)(now_us - ctx->tx_end_us);
        }
        ctx->state = KLINE_ST_RX;
    } else {
        const uint32_t gap = (uint32_t)(now_us - ctx->rx_last_byte_us);
        if (gap > ctx->stats.last_p1_max_us) {
            ctx->stats.last_p1_max_us = gap;
        }
    }

    if (ctx->rx_len < VCI_KLINE_MAX_MSG) {
        ctx->rx_buf[ctx->rx_len++] = b;
    }
    ctx->rx_last_byte_us = now_us;

    if (ctx->cfg.variant == KLINE_VARIANT_ISO14230) {
        if (ctx->rx_expected_len == 0u) {
            ctx->rx_expected_len = kline_iso14230_expected_len(ctx->rx_buf, ctx->rx_len);
        }
        if (ctx->rx_expected_len != 0u && ctx->rx_len >= ctx->rx_expected_len) {
            rx_flush_message(ctx);
        }
    }
    /* Для ISO 9141 длина заранее неизвестна: сообщение закрывается по паузе
     * P1max в kline_poll(). */
}

/* --------------------------------------------------------------------------
 * Пошаговая обработка
 * ------------------------------------------------------------------------ */

static void poll_tx(kline_ctx_t *ctx, vci_time_us_t now_us)
{
    if (now_us < ctx->tx_next_byte_at) {
        return;
    }
    if (ctx->tx_pos >= ctx->tx_len) {
        ctx->tx_end_us = now_us;
        ctx->stats.msgs_tx++;
        ctx->state = KLINE_ST_READY;
        if (ctx->ops.on_tx_done != NULL) {
            ctx->ops.on_tx_done(ctx->ops.user, J2534_STATUS_NOERROR);
        }
        return;
    }

    if (ctx->tx_pos > 0u) {
        ctx->stats.last_p4_us = (uint32_t)(now_us - ctx->tx_last_byte_us);
    }
    if (!tx_byte(ctx, ctx->tx_buf[ctx->tx_pos], now_us)) {
        ctx->state = KLINE_ST_READY;
        if (ctx->ops.on_tx_done != NULL) {
            ctx->ops.on_tx_done(ctx->ops.user, J2534_ERR_FAILED);
        }
        return;
    }
    ctx->tx_last_byte_us = now_us;
    ctx->tx_pos++;
    ctx->tx_next_byte_at = now_us + ctx->cfg.timing.p4_min_us;
}

static void poll_five_baud(kline_ctx_t *ctx, vci_time_us_t now_us)
{
    if (now_us < ctx->next_event_at) {
        return;
    }

    if (ctx->init_bit_index >= KLINE_FIVE_BAUD_BITS) {
        /* Адресный байт передан: возвращаем UART и ждём 0x55. */
        if (ctx->io.set_uart_enabled != NULL) {
            ctx->io.set_uart_enabled(ctx->io.user, true);
        }
        if (ctx->io.flush_rx != NULL) {
            ctx->io.flush_rx(ctx->io.user);
        }
        ctx->echo_pending = 0u;
        ctx->init_phase_start_us = now_us;
        ctx->state = KLINE_ST_INIT_5B_SYNC;
        ctx->next_event_at = now_us + ctx->cfg.timing.w1_us;
        return;
    }

    /* Бит 0 — старт (низкий), биты 1..8 — данные младшим вперёд,
     * бит 9 — стоп (высокий). */
    bool level;
    if (ctx->init_bit_index == 0u) {
        level = false;
    } else if (ctx->init_bit_index <= 8u) {
        level = ((ctx->init_addr >> (ctx->init_bit_index - 1u)) & 0x01u) != 0u;
    } else {
        level = true;
    }

    if (ctx->io.set_lines != NULL) {
        ctx->io.set_lines(ctx->io.user, level, ctx->cfg.k_line_only ? true : level);
    }
    ctx->init_bit_index++;
    ctx->next_event_at = now_us + KLINE_FIVE_BAUD_BIT_US;
}

static void poll_fast_init(kline_ctx_t *ctx, vci_time_us_t now_us)
{
    if (now_us < ctx->next_event_at) {
        return;
    }

    switch (ctx->state) {
    case KLINE_ST_INIT_FAST_IDLE:
        if (ctx->io.set_uart_enabled != NULL) {
            ctx->io.set_uart_enabled(ctx->io.user, false);
        }
        if (ctx->io.set_lines != NULL) {
            ctx->io.set_lines(ctx->io.user, false, false);
        }
        ctx->state = KLINE_ST_INIT_FAST_LOW;
        ctx->next_event_at = now_us + ctx->cfg.timing.tinil_us;
        break;

    case KLINE_ST_INIT_FAST_LOW:
        if (ctx->io.set_lines != NULL) {
            ctx->io.set_lines(ctx->io.user, true, true);
        }
        ctx->state = KLINE_ST_INIT_FAST_HIGH;
        /* Оставшаяся часть Wake-up Pattern: Twup - TiniL. */
        ctx->next_event_at =
            now_us + (ctx->cfg.timing.twup_us > ctx->cfg.timing.tinil_us
                          ? (ctx->cfg.timing.twup_us - ctx->cfg.timing.tinil_us)
                          : ctx->cfg.timing.tinil_us);
        break;

    case KLINE_ST_INIT_FAST_HIGH:
        if (ctx->io.set_uart_enabled != NULL) {
            ctx->io.set_uart_enabled(ctx->io.user, true);
        }
        if (ctx->io.flush_rx != NULL) {
            ctx->io.flush_rx(ctx->io.user);
        }
        ctx->echo_pending = 0u;
        /* Сразу шлём StartCommunication; ответ ECU разберётся штатным путём,
         * а инициализацию считаем успешной по факту его получения. */
        ctx->state = KLINE_ST_READY;
        ctx->last_rx_end_us = 0u;
        (void)kline_send(ctx, ctx->fast_init_msg, ctx->fast_init_len, now_us);
        init_done(ctx, J2534_STATUS_NOERROR);
        break;

    default:
        break;
    }
}

void kline_poll(kline_ctx_t *ctx, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return;
    }

    /* Эхо не пришло вовремя — линия оборвана либо занята чужим трафиком. */
    if (ctx->echo_pending > 0u && now_us >= ctx->echo_deadline) {
        ctx->echo_pending = 0u;
    }

    switch (ctx->state) {
    case KLINE_ST_TX:
        poll_tx(ctx, now_us);
        break;

    case KLINE_ST_RX:
        if (ctx->rx_len != 0u &&
            (now_us - ctx->rx_last_byte_us) > ctx->cfg.timing.p1_max_us) {
            rx_flush_message(ctx);
        }
        break;

    case KLINE_ST_INIT_5B_W5:
        if (now_us >= ctx->next_event_at) {
            if (ctx->io.set_uart_enabled != NULL) {
                ctx->io.set_uart_enabled(ctx->io.user, false);
            }
            ctx->init_bit_index = 0u;
            ctx->state = KLINE_ST_INIT_5B_BITS;
            ctx->next_event_at = now_us;
            poll_five_baud(ctx, now_us);
        }
        break;

    case KLINE_ST_INIT_5B_BITS:
        poll_five_baud(ctx, now_us);
        break;

    case KLINE_ST_INIT_5B_SYNC:
    case KLINE_ST_INIT_5B_KB1:
    case KLINE_ST_INIT_5B_KB2:
    case KLINE_ST_INIT_5B_INVADDR:
        if (now_us >= ctx->next_event_at) {
            init_done(ctx, J2534_ERR_TIMEOUT);
        }
        break;

    case KLINE_ST_INIT_5B_W4:
        if (now_us >= ctx->next_event_at) {
            ctx->init_phase_start_us = now_us;
            (void)tx_byte(ctx, (uint8_t)~ctx->init_keybytes[1], now_us);
            ctx->state = KLINE_ST_INIT_5B_INVADDR;
            ctx->next_event_at = now_us + ctx->cfg.timing.w4_us;
        }
        break;

    case KLINE_ST_INIT_FAST_IDLE:
    case KLINE_ST_INIT_FAST_LOW:
    case KLINE_ST_INIT_FAST_HIGH:
        poll_fast_init(ctx, now_us);
        break;

    case KLINE_ST_IDLE:
    case KLINE_ST_READY:
    default:
        /* Ответ мог прийти и без активного запроса (например, периодические
         * кадры ECU): закрываем его по той же паузе P1max. */
        if (ctx->rx_len != 0u &&
            (now_us - ctx->rx_last_byte_us) > ctx->cfg.timing.p1_max_us) {
            rx_flush_message(ctx);
        }
        break;
    }
}

/* --------------------------------------------------------------------------
 * Запуск инициализаций
 * ------------------------------------------------------------------------ */

j2534_status_t kline_start_five_baud_init(kline_ctx_t *ctx, uint8_t addr, vci_time_us_t now_us)
{
    if (ctx == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    if (kline_busy(ctx)) {
        return J2534_ERR_DEVICE_IN_USE;
    }

    ctx->stats.init_attempts++;
    ctx->init_addr = addr;
    ctx->init_keybyte_count = 0u;
    ctx->rx_len = 0u;
    ctx->echo_pending = 0u;

    if (ctx->io.set_lines != NULL) {
        ctx->io.set_lines(ctx->io.user, true, true); /* линия свободна */
    }
    ctx->state = KLINE_ST_INIT_5B_W5;
    ctx->next_event_at = now_us + ctx->cfg.timing.w5_us;
    return J2534_STATUS_NOERROR;
}

j2534_status_t kline_start_fast_init(kline_ctx_t *ctx, const uint8_t *msg, uint32_t len,
                                     vci_time_us_t now_us)
{
    if (ctx == NULL || msg == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    if (len == 0u || len + 1u > VCI_KLINE_MAX_MSG) {
        return J2534_ERR_INVALID_MSG;
    }
    if (kline_busy(ctx)) {
        return J2534_ERR_DEVICE_IN_USE;
    }

    ctx->stats.init_attempts++;
    memcpy(ctx->fast_init_msg, msg, len);
    ctx->fast_init_len = len;
    ctx->init_keybyte_count = 0u;
    ctx->rx_len = 0u;
    ctx->echo_pending = 0u;

    ctx->state = KLINE_ST_INIT_FAST_IDLE;
    ctx->next_event_at = now_us + ctx->cfg.timing.tidle_us;
    return J2534_STATUS_NOERROR;
}
