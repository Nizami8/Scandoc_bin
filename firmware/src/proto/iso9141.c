#include "proto/iso9141.h"

void iso9141_cfg_defaults(kline_cfg_t *cfg)
{
    kline_cfg_defaults(cfg, KLINE_VARIANT_ISO9141);
}

j2534_status_t iso9141_five_baud_init(kline_ctx_t *ctx, vci_time_us_t now_us)
{
    return kline_start_five_baud_init(ctx, ISO9141_INIT_ADDRESS, now_us);
}

uint32_t iso9141_build_header(uint8_t *out, uint8_t fmt, uint8_t target, uint8_t source)
{
    out[0] = fmt;
    out[1] = target;
    out[2] = source;
    return 3u;
}

bool iso9141_keybytes_valid(const uint8_t *kb, uint32_t count)
{
    return count == 2u && kb[0] == ISO9141_KEYBYTE1 && kb[1] == ISO9141_KEYBYTE2;
}
