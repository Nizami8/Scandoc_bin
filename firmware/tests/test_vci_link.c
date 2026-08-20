#include "test_harness.h"

#include "core/crc16.h"
#include "core/vci_link.h"

TEST(test_crc16_known_vector)
{
    const char *s = "123456789";
    ASSERT_EQ(crc16_ccitt_false(s, 9u), 0x29B1u);
}

TEST(test_vci_link_roundtrip)
{
    const uint8_t payload[] = {0xDE, 0xAD, 0xBE, 0xEF};
    uint8_t frame[VCI_LINK_MAX_FRAME];
    const size_t len =
        vci_link_encode(frame, sizeof(frame), 0u, 42u, VCI_MSG_OPEN, payload, 4u);
    ASSERT_TRUE(len > 0u);
    ASSERT_EQ(frame[0], VCI_LINK_SYNC0);
    ASSERT_EQ(frame[1], VCI_LINK_SYNC1);

    vci_link_decoder_t dec;
    vci_link_decoder_init(&dec);
    vci_link_frame_t out;
    bool got = false;
    for (size_t i = 0; i < len; ++i) {
        if (vci_link_decoder_feed(&dec, frame[i], &out)) {
            got = true;
        }
    }
    ASSERT_TRUE(got);
    ASSERT_EQ(out.seq, 42u);
    ASSERT_EQ(out.msg_type, (uint8_t)VCI_MSG_OPEN);
    ASSERT_EQ(out.payload_len, 4u);
    ASSERT_MEMEQ(out.payload, payload, 4u);
    ASSERT_EQ(dec.stat_frames_ok, 1u);
}

TEST(test_vci_link_resync_after_garbage)
{
    const uint8_t good[] = {0x00, 0xFF, 0x55, 0xAA, 0x00, 0x01, 0x00, 0x0C, 0x00, 0x00,
                            0x00, 0x00, 0x00, 0x00};
    uint8_t frame[32];
    const size_t len = vci_link_encode(frame, sizeof(frame), 0u, 1u, VCI_MSG_READ_VERSION,
                                       NULL, 0u);
    ASSERT_TRUE(len > 0u);

    uint8_t stream[64];
    memcpy(stream, good, sizeof(good));
    memcpy(stream + sizeof(good), frame, len);

    vci_link_decoder_t dec;
    vci_link_decoder_init(&dec);
    vci_link_frame_t out;
    size_t frames = 0u;
    for (size_t i = 0; i < sizeof(stream); ++i) {
        if (vci_link_decoder_feed(&dec, stream[i], &out)) {
            frames++;
        }
    }
    ASSERT_EQ(frames, 1u);
    ASSERT_EQ(out.msg_type, (uint8_t)VCI_MSG_READ_VERSION);
    ASSERT_TRUE(dec.stat_resyncs >= 1u);
}

void test_vci_link_register(void)
{
    RUN_TEST(test_crc16_known_vector);
    RUN_TEST(test_vci_link_roundtrip);
    RUN_TEST(test_vci_link_resync_after_garbage);
}
