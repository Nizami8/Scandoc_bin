#include "proto/kline_timing.h"

#include <string.h>

#define MS(x) ((uint32_t)(x) * 1000u)

void kline_timing_defaults_iso9141(kline_timing_t *t)
{
    memset(t, 0, sizeof(*t));
    t->p1_min_us = MS(0);
    t->p1_max_us = MS(20);
    t->p2_min_us = MS(25);
    t->p2_max_us = MS(50);
    t->p3_min_us = MS(55);
    t->p3_max_us = MS(5000);
    t->p4_min_us = MS(5);
    t->p4_max_us = MS(20);

    t->w0_us = MS(300);
    t->w1_us = MS(300);
    t->w2_us = MS(20);
    t->w3_us = MS(20);
    t->w4_us = MS(50);
    t->w5_us = MS(300);

    t->tidle_us = MS(300);
    t->tinil_us = MS(25);
    t->twup_us = MS(50);
}

void kline_timing_defaults_iso14230(kline_timing_t *t)
{
    /* Отличий от ISO9141 по умолчанию нет; ISO 14230-2 допускает изменение
     * P1..P4 через ключевые байты и AccessTimingParameter, поэтому набор
     * заводится отдельной функцией — так его удобнее переопределять. */
    kline_timing_defaults_iso9141(t);
}

j2534_status_t kline_timing_set_param(kline_timing_t *t, uint32_t param, uint32_t value_ms)
{
    if (t == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    switch (param) {
    case J2534_PARAM_P1_MIN: t->p1_min_us = MS(value_ms); break;
    case J2534_PARAM_P1_MAX: t->p1_max_us = MS(value_ms); break;
    case J2534_PARAM_P2_MIN: t->p2_min_us = MS(value_ms); break;
    case J2534_PARAM_P2_MAX: t->p2_max_us = MS(value_ms); break;
    case J2534_PARAM_P3_MIN: t->p3_min_us = MS(value_ms); break;
    case J2534_PARAM_P3_MAX: t->p3_max_us = MS(value_ms); break;
    case J2534_PARAM_P4_MIN: t->p4_min_us = MS(value_ms); break;
    case J2534_PARAM_P4_MAX: t->p4_max_us = MS(value_ms); break;
    case J2534_PARAM_W0: t->w0_us = MS(value_ms); break;
    case J2534_PARAM_W1: t->w1_us = MS(value_ms); break;
    case J2534_PARAM_W2: t->w2_us = MS(value_ms); break;
    case J2534_PARAM_W3: t->w3_us = MS(value_ms); break;
    case J2534_PARAM_W4: t->w4_us = MS(value_ms); break;
    case J2534_PARAM_W5: t->w5_us = MS(value_ms); break;
    case J2534_PARAM_TIDLE: t->tidle_us = MS(value_ms); break;
    case J2534_PARAM_TINIL: t->tinil_us = MS(value_ms); break;
    case J2534_PARAM_TWUP: t->twup_us = MS(value_ms); break;
    default: return J2534_ERR_INVALID_IOCTL_ID;
    }
    return J2534_STATUS_NOERROR;
}

j2534_status_t kline_timing_get_param(const kline_timing_t *t, uint32_t param, uint32_t *value_ms)
{
    if (t == NULL || value_ms == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    uint32_t us;
    switch (param) {
    case J2534_PARAM_P1_MIN: us = t->p1_min_us; break;
    case J2534_PARAM_P1_MAX: us = t->p1_max_us; break;
    case J2534_PARAM_P2_MIN: us = t->p2_min_us; break;
    case J2534_PARAM_P2_MAX: us = t->p2_max_us; break;
    case J2534_PARAM_P3_MIN: us = t->p3_min_us; break;
    case J2534_PARAM_P3_MAX: us = t->p3_max_us; break;
    case J2534_PARAM_P4_MIN: us = t->p4_min_us; break;
    case J2534_PARAM_P4_MAX: us = t->p4_max_us; break;
    case J2534_PARAM_W0: us = t->w0_us; break;
    case J2534_PARAM_W1: us = t->w1_us; break;
    case J2534_PARAM_W2: us = t->w2_us; break;
    case J2534_PARAM_W3: us = t->w3_us; break;
    case J2534_PARAM_W4: us = t->w4_us; break;
    case J2534_PARAM_W5: us = t->w5_us; break;
    case J2534_PARAM_TIDLE: us = t->tidle_us; break;
    case J2534_PARAM_TINIL: us = t->tinil_us; break;
    case J2534_PARAM_TWUP: us = t->twup_us; break;
    default: return J2534_ERR_INVALID_IOCTL_ID;
    }
    *value_ms = us / 1000u;
    return J2534_STATUS_NOERROR;
}
