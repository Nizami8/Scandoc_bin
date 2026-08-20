#include "test_harness.h"

#include "host_time.h"
#include "log/logger.h"

static uint8_t s_sink_buf[4096];
static size_t s_sink_len;

static void test_sink(void *user, const uint8_t *data, size_t len)
{
    (void)user;
    if (s_sink_len + len <= sizeof(s_sink_buf)) {
        memcpy(s_sink_buf + s_sink_len, data, len);
        s_sink_len += len;
    }
}

TEST(test_logger_ring_drain)
{
    uint8_t storage[1024];
    logger_t lg;
    logger_sinks_t sinks = {.usb_cdc_write = test_sink, .user = NULL};
    ASSERT_TRUE(logger_init(&lg, storage, sizeof(storage), &sinks));

    host_time_reset(1000u);
    const uint8_t payload[] = {0x11, 0x22, 0x33};
    ASSERT_TRUE(logger_log_bus_frame(&lg, 0u, VCI_DIR_RX, 0u, host_time_now(), payload, 3u));
    ASSERT_TRUE(logger_pending_bytes(&lg) > 0u);

    s_sink_len = 0u;
    ASSERT_TRUE(logger_drain_one(&lg));
    ASSERT_EQ(logger_pending_bytes(&lg), 0u);
    ASSERT_TRUE(s_sink_len > LOG_RECORD_OVERHEAD);

    log_record_hdr_t hdr;
    const uint8_t *out_payload = NULL;
    ASSERT_EQ(log_record_decode(s_sink_buf, s_sink_len, &hdr, &out_payload), s_sink_len);
    ASSERT_EQ(hdr.type, (uint8_t)LOG_REC_BUS_FRAME);
    ASSERT_EQ(hdr.payload_len, 3u);
    ASSERT_MEMEQ(out_payload, payload, 3u);
}

TEST(test_logger_drop_on_overflow)
{
    uint8_t storage[64];
    logger_t lg;
    ASSERT_TRUE(logger_init(&lg, storage, sizeof(storage), NULL));

    host_time_reset(0u);
    const uint8_t big[32];
    ASSERT_TRUE(logger_log(&lg, LOG_REC_TEXT, 0u, 0u, 0u, 0u, big, 32u));
    ASSERT_FALSE(logger_log(&lg, LOG_REC_TEXT, 0u, 0u, 0u, 0u, big, 32u));
    ASSERT_EQ(lg.records_dropped, 1u);
}

void test_logger_register(void)
{
    RUN_TEST(test_logger_ring_drain);
    RUN_TEST(test_logger_drop_on_overflow);
}
