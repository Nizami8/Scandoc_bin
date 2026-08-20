#include "test_harness.h"

#include "proto/kline_timing.h"

TEST(test_kline_defaults_iso9141)
{
    kline_timing_t t;
    kline_timing_defaults_iso9141(&t);
    ASSERT_EQ(t.p2_min_us, 25000u);
    ASSERT_EQ(t.p3_max_us, 5000000u);
    ASSERT_EQ(t.w5_us, 300000u);
}

TEST(test_kline_set_get_param_ms)
{
    kline_timing_t t;
    kline_timing_defaults_iso14230(&t);

    ASSERT_EQ(kline_timing_set_param(&t, J2534_PARAM_P2_MAX, 75u), J2534_STATUS_NOERROR);
    uint32_t ms = 0u;
    ASSERT_EQ(kline_timing_get_param(&t, J2534_PARAM_P2_MAX, &ms), J2534_STATUS_NOERROR);
    ASSERT_EQ(ms, 75u);
    ASSERT_EQ(t.p2_max_us, 75000u);
}

TEST(test_kline_invalid_param)
{
    kline_timing_t t;
    kline_timing_defaults_iso9141(&t);
    ASSERT_EQ(kline_timing_set_param(&t, J2534_PARAM_DATA_RATE, 10400u),
              J2534_ERR_INVALID_IOCTL_ID);
}

void test_kline_timing_register(void)
{
    RUN_TEST(test_kline_defaults_iso9141);
    RUN_TEST(test_kline_set_get_param_ms);
    RUN_TEST(test_kline_invalid_param);
}
