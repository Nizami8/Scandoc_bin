#include "test_harness.h"

#include <string.h>

#include "host_time.h"
#include "proto/isotp.h"

#define BUS_MAX 32u

typedef struct {
    uint32_t id;
    bool ext;
    uint8_t data[8];
    uint8_t dlc;
} bus_frame_t;

static bus_frame_t s_bus[BUS_MAX];
static uint32_t s_bus_count;

static void bus_reset(void)
{
    s_bus_count = 0u;
}

static int bus_send(void *user, uint32_t id, bool ext_id, const uint8_t *data, uint8_t dlc)
{
    (void)user;
    if (s_bus_count >= BUS_MAX) {
        return -1;
    }
    bus_frame_t *f = &s_bus[s_bus_count++];
    f->id = id;
    f->ext = ext_id;
    f->dlc = dlc;
    memcpy(f->data, data, dlc);
    return 0;
}

static uint8_t s_rx_msg[256];
static uint32_t s_rx_len;
static bool s_rx_done;

static void on_rx(void *user, const uint8_t *data, uint32_t len, uint32_t rx_status)
{
    (void)user;
    (void)rx_status;
    s_rx_len = len;
    memcpy(s_rx_msg, data, len);
    s_rx_done = true;
}

TEST(test_isotp_stmin_conversion)
{
    ASSERT_EQ(isotp_stmin_to_us(0x05u), 5000u);
    ASSERT_EQ(isotp_stmin_to_us(0xF3u), 300u);
    ASSERT_EQ(isotp_us_to_stmin(500u), 0xF5u);
}

TEST(test_isotp_single_frame_tx)
{
    bus_reset();
    isotp_cfg_t cfg;
    isotp_cfg_defaults(&cfg);
    cfg.tx_id = 0x7E0u;
    cfg.rx_id = 0x7E8u;

    isotp_ops_t ops = {.send_frame = bus_send, .on_rx_msg = on_rx};
    isotp_ctx_t ctx;
    isotp_init(&ctx, &cfg, &ops);

    host_time_reset(0u);
    const uint8_t msg[] = {0x10u, 0x03u};
    ASSERT_EQ(isotp_send(&ctx, msg, sizeof(msg), host_time_now()), J2534_STATUS_NOERROR);
    ASSERT_EQ(s_bus_count, 1u);
    ASSERT_EQ(s_bus[0].id, 0x7E0u);
    ASSERT_EQ((s_bus[0].data[0] >> 4) & 0xFu, ISOTP_PCI_SF);
}

TEST(test_isotp_multiframe_rx)
{
    bus_reset();
    s_rx_done = false;
    s_rx_len = 0u;

    isotp_cfg_t cfg;
    isotp_cfg_defaults(&cfg);
    cfg.tx_id = 0x7E0u;
    cfg.rx_id = 0x7E8u;
    cfg.bs = 0u;

    isotp_ops_t ops = {.send_frame = bus_send, .on_rx_msg = on_rx};
    isotp_ctx_t ctx;
    isotp_init(&ctx, &cfg, &ops);

    host_time_reset(0u);
    const uint8_t payload[20];
    memset((void *)payload, 0xABu, sizeof(payload));

    uint8_t ff[8] = {0x10, 0x14, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB};
    ASSERT_TRUE(isotp_on_can_frame(&ctx, 0x7E8u, false, ff, 8u, host_time_now()));
    ASSERT_EQ(s_bus_count, 1u); /* наш FC */

    uint8_t cf1[8] = {0x21, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB};
    ASSERT_TRUE(isotp_on_can_frame(&ctx, 0x7E8u, false, cf1, 8u, host_time_now()));
    uint8_t cf2[8] = {0x22, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB};
    ASSERT_TRUE(isotp_on_can_frame(&ctx, 0x7E8u, false, cf2, 8u, host_time_now()));

    ASSERT_TRUE(s_rx_done);
    ASSERT_EQ(s_rx_len, 20u);
}

TEST(test_isotp_multiframe_tx_with_fc)
{
    bus_reset();
    isotp_cfg_t cfg;
    isotp_cfg_defaults(&cfg);
    cfg.tx_id = 0x7E0u;
    cfg.rx_id = 0x7E8u;

    isotp_ops_t ops = {.send_frame = bus_send};
    isotp_ctx_t ctx;
    isotp_init(&ctx, &cfg, &ops);

    host_time_reset(0u);
    uint8_t payload[20];
    memset(payload, 0xCDu, sizeof(payload));
    ASSERT_EQ(isotp_send(&ctx, payload, sizeof(payload), host_time_now()), J2534_STATUS_NOERROR);
    ASSERT_EQ(s_bus_count, 1u);
    ASSERT_EQ((s_bus[0].data[0] >> 4) & 0xFu, ISOTP_PCI_FF);

    uint8_t fc[8] = {0x30, 0x00, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55};
    ASSERT_TRUE(isotp_on_can_frame(&ctx, 0x7E8u, false, fc, 8u, host_time_now()));

    isotp_poll(&ctx, host_time_now());
    ASSERT_TRUE(s_bus_count >= 2u);
    ASSERT_EQ((s_bus[1].data[0] >> 4) & 0xFu, ISOTP_PCI_CF);
}

void test_isotp_register(void)
{
    RUN_TEST(test_isotp_stmin_conversion);
    RUN_TEST(test_isotp_single_frame_tx);
    RUN_TEST(test_isotp_multiframe_rx);
    RUN_TEST(test_isotp_multiframe_tx_with_fc);
}
