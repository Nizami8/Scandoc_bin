#include "diag/vbatt.h"

#include <string.h>

void vbatt_cfg_defaults(vbatt_cfg_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->vref_mv = 3300u;
    cfg->adc_max_code = 4095u;
    /* Делитель ~5.7:1 (4.7к сверху, 1к снизу): 24 В -> ~3.29 В на входе АЦП. */
    cfg->divider_num = 57u;
    cfg->divider_den = 10u;
    cfg->warn_low_mv = 11000u;
    cfg->crit_low_mv = 9500u;
    cfg->warn_high_mv = 16000u;
    cfg->filter_shift = 3u; /* alpha = 1/8 */
}

void vbatt_init(vbatt_ctx_t *ctx, const vbatt_cfg_t *cfg)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->cfg = *cfg;
    ctx->alarm = VBATT_ALARM_NONE;
    ctx->min_mv = 0xFFFFu;
    ctx->max_mv = 0u;
}

uint16_t vbatt_code_to_mv(const vbatt_cfg_t *cfg, uint16_t adc_code)
{
    if (cfg == NULL || cfg->adc_max_code == 0u || cfg->divider_den == 0u) {
        return 0u;
    }
    const uint64_t at_pin_mv = ((uint64_t)adc_code * cfg->vref_mv) / cfg->adc_max_code;
    const uint64_t batt_mv = (at_pin_mv * cfg->divider_num) / cfg->divider_den;
    return (batt_mv > 0xFFFFu) ? 0xFFFFu : (uint16_t)batt_mv;
}

static vbatt_alarm_t classify(const vbatt_cfg_t *cfg, uint16_t mv)
{
    if (mv <= cfg->crit_low_mv) {
        return VBATT_ALARM_CRITICAL_LOW;
    }
    if (mv <= cfg->warn_low_mv) {
        return VBATT_ALARM_LOW;
    }
    if (mv >= cfg->warn_high_mv) {
        return VBATT_ALARM_HIGH;
    }
    return VBATT_ALARM_NONE;
}

void vbatt_on_sample(vbatt_ctx_t *ctx, uint16_t adc_code)
{
    if (ctx == NULL) {
        return;
    }
    const uint16_t mv = vbatt_code_to_mv(&ctx->cfg, adc_code);

    /* EMA: filtered += (new - filtered) / 2^shift, в Q16 для точности. */
    const uint32_t sample_q16 = (uint32_t)mv << 16;
    if (ctx->filtered_mv_q16 == 0u) {
        ctx->filtered_mv_q16 = sample_q16;
    } else {
        const int64_t diff = (int64_t)sample_q16 - (int64_t)ctx->filtered_mv_q16;
        ctx->filtered_mv_q16 = (uint32_t)((int64_t)ctx->filtered_mv_q16 +
                                          (diff >> ctx->cfg.filter_shift));
    }
    ctx->last_mv = (uint16_t)(ctx->filtered_mv_q16 >> 16);

    if (ctx->last_mv < ctx->min_mv) {
        ctx->min_mv = ctx->last_mv;
    }
    if (ctx->last_mv > ctx->max_mv) {
        ctx->max_mv = ctx->last_mv;
    }

    const vbatt_alarm_t new_alarm = classify(&ctx->cfg, ctx->last_mv);
    if (new_alarm != ctx->alarm) {
        ctx->alarm_transitions++;
        ctx->alarm = new_alarm;
    }
}

void vbatt_on_prog_voltage_sample(vbatt_ctx_t *ctx, uint16_t adc_code)
{
    if (ctx == NULL) {
        return;
    }
    ctx->prog_voltage_mv = vbatt_code_to_mv(&ctx->cfg, adc_code);
}

uint16_t vbatt_get_mv(const vbatt_ctx_t *ctx)
{
    return (ctx != NULL) ? ctx->last_mv : 0u;
}

uint16_t vbatt_get_prog_voltage_mv(const vbatt_ctx_t *ctx)
{
    return (ctx != NULL) ? ctx->prog_voltage_mv : 0u;
}

vbatt_alarm_t vbatt_get_alarm(const vbatt_ctx_t *ctx)
{
    return (ctx != NULL) ? ctx->alarm : VBATT_ALARM_NONE;
}
