#include "test_harness.h"

#include "host_time.h"
#include "diag/analyzer.h"

TEST(test_analyzer_latency_and_sid)
{
    analyzer_channel_t ch;
    analyzer_init(&ch);

    host_time_reset(0u);
    const uint8_t req[] = {0x22u, 0xF1, 0x90u};
    analyzer_on_message(&ch, true, req, sizeof(req), host_time_now());

    host_time_advance_ms(15u);
    const uint8_t resp[] = {0x62u, 0xF1, 0x90u, 0x01, 0x02};
    analyzer_on_message(&ch, false, resp, sizeof(resp), host_time_now());

    ASSERT_EQ(ch.requests_total, 1u);
    ASSERT_EQ(ch.responses_total, 1u);
    ASSERT_EQ(ch.latency.count, 1u);
    ASSERT_TRUE(ch.latency.min_us >= 14000u);
    ASSERT_TRUE(ch.sid_count >= 1u);
    ASSERT_EQ(ch.sids[0].sid, 0x22u);
    ASSERT_TRUE(ch.sids[0].has_did);
    ASSERT_EQ(ch.sids[0].did, 0xF190u);
    ASSERT_EQ(ch.sids[0].pos_count, 1u);
}

TEST(test_analyzer_negative_response_nrc)
{
    analyzer_channel_t ch;
    analyzer_init(&ch);

    host_time_reset(0u);
    const uint8_t req[] = {0x10u, 0x03u};
    analyzer_on_message(&ch, true, req, 2u, host_time_now());
    host_time_advance_ms(5u);
    const uint8_t nrc[] = {0x7Fu, 0x10u, 0x11u};
    analyzer_on_message(&ch, false, nrc, sizeof(nrc), host_time_now());

    ASSERT_EQ(ch.sids[0].sid, 0x10u);
    ASSERT_EQ(ch.sids[0].neg_count, 1u);
    ASSERT_TRUE(ch.sids[0].nrc_counts[1] >= 1u); /* NRC_SERVICE_NOT_SUPPORTED */
}

TEST(test_analyzer_serialize_tlv)
{
    analyzer_channel_t ch;
    analyzer_init(&ch);
    analyzer_feed_bus_baud(&ch, 500000u);
    analyzer_feed_isotp_fc(&ch, true, 8u, 1000u);

    uint8_t buf[512];
    const size_t n = analyzer_serialize(&ch, 2u, buf, sizeof(buf));
    ASSERT_TRUE(n > 1u);
    ASSERT_EQ(buf[0], 2u); /* channel_id prefix */
}

TEST(test_analyzer_tester_present_period)
{
    analyzer_channel_t ch;
    analyzer_init(&ch);

    host_time_reset(0u);
    const uint8_t tp[] = {0x3Eu, 0x00u};
    analyzer_on_message(&ch, true, tp, sizeof(tp), host_time_now());
    host_time_advance_ms(2000u);
    analyzer_on_message(&ch, true, tp, sizeof(tp), host_time_now());

    ASSERT_TRUE(ch.tester_present_seen);
    ASSERT_EQ(ch.tester_present_period_ms, 2000u);
}

void test_analyzer_register(void)
{
    RUN_TEST(test_analyzer_latency_and_sid);
    RUN_TEST(test_analyzer_negative_response_nrc);
    RUN_TEST(test_analyzer_serialize_tlv);
    RUN_TEST(test_analyzer_tester_present_period);
}
