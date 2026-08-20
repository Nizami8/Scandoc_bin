#include "test_harness.h"

#include "host_time.h"
#include "proto/filters.h"

TEST(test_pass_filter_match)
{
    vci_filter_set_t set;
    vci_filter_set_init(&set);

    const uint8_t mask[] = {0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t pattern[] = {0x00, 0x00, 0x07, 0xE0};
    uint32_t id = 0u;
    ASSERT_EQ(vci_filter_add(&set, J2534_FILTER_PASS, 0u, mask, 4u, pattern, 4u, NULL, 0u,
                             &id),
              J2534_STATUS_NOERROR);

    const uint8_t msg[] = {0x00, 0x00, 0x07, 0xE0, 0x10, 0x03};
    const vci_filter_t *fc = NULL;
    ASSERT_EQ(vci_filter_match(&set, msg, sizeof(msg), &fc), VCI_FILTER_RESULT_PASS);
}

TEST(test_block_overrides_pass)
{
    vci_filter_set_t set;
    vci_filter_set_init(&set);

    const uint8_t mask[] = {0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t pass_pat[] = {0x00, 0x00, 0x07, 0xE0};
    const uint8_t block_pat[] = {0x00, 0x00, 0x07, 0xE8};
    uint32_t id = 0u;

    ASSERT_EQ(vci_filter_add(&set, J2534_FILTER_PASS, 0u, mask, 4u, pass_pat, 4u, NULL, 0u,
                             &id),
              J2534_STATUS_NOERROR);
    ASSERT_EQ(vci_filter_add(&set, J2534_FILTER_BLOCK, 0u, mask, 4u, block_pat, 4u, NULL, 0u,
                             &id),
              J2534_STATUS_NOERROR);

    const uint8_t blocked[] = {0x00, 0x00, 0x07, 0xE8, 0x10, 0x03};
    ASSERT_EQ(vci_filter_match(&set, blocked, sizeof(blocked), NULL), VCI_FILTER_RESULT_BLOCK);

    const uint8_t allowed[] = {0x00, 0x00, 0x07, 0xE0, 0x10, 0x03};
    ASSERT_EQ(vci_filter_match(&set, allowed, sizeof(allowed), NULL), VCI_FILTER_RESULT_PASS);
}

TEST(test_flow_control_filter)
{
    vci_filter_set_t set;
    vci_filter_set_init(&set);

    const uint8_t mask[] = {0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t pattern[] = {0x00, 0x00, 0x07, 0xE0};
    const uint8_t fc[] = {0x00, 0x00, 0x07, 0xE8};
    uint32_t id = 0u;

    ASSERT_EQ(vci_filter_add(&set, J2534_FILTER_FLOW_CONTROL, J2534_TX_ISO15765_FRAME_PAD, mask,
                             4u, pattern, 4u, fc, 4u, &id),
              J2534_STATUS_NOERROR);

    const uint8_t msg[] = {0x00, 0x00, 0x07, 0xE0, 0x02, 0x10, 0x03};
    const vci_filter_t *out = NULL;
    ASSERT_EQ(vci_filter_match(&set, msg, sizeof(msg), &out), VCI_FILTER_RESULT_FLOW_CONTROL);
    ASSERT_TRUE(out != NULL);
    ASSERT_EQ(out->id, id);

    const vci_filter_t *tx_fc = vci_filter_find_flow_control_for_tx(&set, msg, sizeof(msg));
    ASSERT_TRUE(tx_fc != NULL);
    ASSERT_EQ(tx_fc->id, id);
}

TEST(test_no_filter_no_match)
{
    vci_filter_set_t set;
    vci_filter_set_init(&set);
    const uint8_t msg[] = {0x01, 0x02, 0x03};
    ASSERT_EQ(vci_filter_match(&set, msg, sizeof(msg), NULL), VCI_FILTER_RESULT_NO_MATCH);
}

void test_filters_register(void)
{
    RUN_TEST(test_pass_filter_match);
    RUN_TEST(test_block_overrides_pass);
    RUN_TEST(test_flow_control_filter);
    RUN_TEST(test_no_filter_no_match);
}
