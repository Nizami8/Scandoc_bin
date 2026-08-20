/*
 * test_vci_link.c -- юнит-тесты кодека VCI-Link v1 (host/common/src/vci_link.c).
 */
#include "vci_link.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int g_failures;

static void check(int cond, const char *msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        g_failures++;
    }
}

static void test_crc16(void)
{
    const uint8_t empty[] = {0};
    const uint8_t abc[] = {'a', 'b', 'c'};
    check(vci_crc16_ccitt_false(empty, 0) == 0xFFFFu, "CRC пустого буфера");
    check(vci_crc16_ccitt_false(abc, 3) == 0x514Au, "CRC 'abc'");
}

static void test_frame_roundtrip(void)
{
    uint8_t out[VCI_MAX_FRAME];
    uint8_t payload[] = {0x01, 0x02, 0x03, 0x04};
    size_t flen;
    vci_parser parser;
    vci_frame frame;
    vci_parse_result pr;

    flen = vci_frame_build(out, sizeof(out), 0, 42, VCI_MSG_OPEN, payload, sizeof(payload));
    check(flen == sizeof(payload) + VCI_FRAME_OVERHEAD, "длина собранного кадра");

    vci_parser_init(&parser);
    check(vci_parser_push(&parser, out, flen) == 0, "push кадра");
    pr = vci_parser_next(&parser, &frame);
    check(pr == VCI_PARSE_FRAME, "разбор кадра");
    check(frame.flags == 0 && frame.seq == 42 && frame.msg_type == VCI_MSG_OPEN, "поля заголовка");
    check(frame.payload_len == sizeof(payload), "длина payload");
    check(memcmp(frame.payload, payload, sizeof(payload)) == 0, "содержимое payload");
}

static void test_bad_crc_resync(void)
{
    uint8_t out[VCI_MAX_FRAME];
    size_t flen;
    vci_parser parser;
    vci_frame frame;
    vci_parse_result pr;

    flen = vci_frame_build(out, sizeof(out), VCI_FLAG_IS_RESPONSE, 1, VCI_MSG_CLOSE, NULL, 0);
    check(flen > 0, "сборка кадра");
    out[flen - 1] ^= 0xFFu; /* портим CRC */

    vci_parser_init(&parser);
    check(vci_parser_push(&parser, out, flen) == 0, "push битого кадра");
    pr = vci_parser_next(&parser, &frame);
    check(pr == VCI_PARSE_BAD_CRC, "ожидаем BAD_CRC");
    check(parser.stat_crc_errors == 1, "счётчик CRC");
}

static void test_fragmentation(void)
{
    uint8_t big[5000];
    uint8_t frame[VCI_MAX_FRAME];
    size_t i, sent = 0, seq = 7;
    vci_parser parser;
    uint8_t reasm_buf[8192];
    size_t reasm_len = 0;
    int reasm_active = 0;
    uint8_t reasm_type = 0;
    uint16_t reasm_seq = 0;

    for (i = 0; i < sizeof(big); i++) big[i] = (uint8_t)(i & 0xFF);

    vci_parser_init(&parser);
    while (sent < sizeof(big)) {
        size_t chunk = sizeof(big) - sent;
        uint8_t flags = 0;
        size_t flen;
        if (chunk > VCI_MAX_PAYLOAD) chunk = VCI_MAX_PAYLOAD;
        if (sent + chunk < sizeof(big)) flags |= VCI_FLAG_MORE_FRAGMENTS;
        flen = vci_frame_build(frame, sizeof(frame), flags, seq, VCI_MSG_WRITE_MSGS,
                               big + sent, chunk);
        check(flen > 0, "сборка фрагмента");
        check(vci_parser_push(&parser, frame, flen) == 0, "push фрагмента");

        for (;;) {
            vci_frame f;
            vci_parse_result pr = vci_parser_next(&parser, &f);
            if (pr == VCI_PARSE_NEED_MORE) break;
            check(pr == VCI_PARSE_FRAME, "разбор фрагмента");
            if (f.flags & VCI_FLAG_MORE_FRAGMENTS) {
                if (!reasm_active || reasm_type != f.msg_type || reasm_seq != f.seq) {
                    reasm_active = 1;
                    reasm_type = f.msg_type;
                    reasm_seq = f.seq;
                    reasm_len = 0;
                }
                memcpy(reasm_buf + reasm_len, f.payload, f.payload_len);
                reasm_len += f.payload_len;
            } else if (reasm_active && reasm_type == f.msg_type && reasm_seq == f.seq) {
                memcpy(reasm_buf + reasm_len, f.payload, f.payload_len);
                reasm_len += f.payload_len;
                check(reasm_len == sizeof(big), "полная длина после реассемблинга");
                check(memcmp(reasm_buf, big, sizeof(big)) == 0, "содержимое после реассемблинга");
                reasm_active = 0;
                reasm_len = 0;
            }
        }
        sent += chunk;
    }
}

static void test_wire_msg(void)
{
    uint8_t buf[VCI_MSG_HDR_SIZE + 8];
    vci_wire_msg in, out;
    size_t n;

    in.protocol_id = 6; /* ISO15765 */
    in.rx_status = 0;
    in.tx_flags = 0x40; /* ISO15765_FRAME_PAD */
    in.timestamp_us = 12345;
    in.data_size = 4;
    in.extra_data_index = 0;
    in.data = (const uint8_t *)"\x00\x00\x07\xE0";

    n = vci_msg_serialize(buf, sizeof(buf), &in);
    check(n == VCI_MSG_HDR_SIZE + 4, "serialize длина");
    n = vci_msg_parse(buf, n, &out);
    check(n == VCI_MSG_HDR_SIZE + 4, "parse длина");
    check(out.protocol_id == in.protocol_id && out.data_size == 4, "parse поля");
    check(out.data && out.data[3] == 0xE0, "parse data");
}

static void test_writer_reader(void)
{
    uint8_t buf[64];
    vci_writer w;
    vci_reader r;

    vci_writer_init(&w, buf, sizeof(buf));
    vci_writer_u8(&w, 0xAB);
    vci_writer_u16(&w, 0x1234);
    vci_writer_u32(&w, 0xDEADBEEFu);
    vci_writer_str(&w, "VCI");
    check(!w.overflow && w.pos > 0, "writer без overflow");

    vci_reader_init(&r, buf, w.pos);
    check(vci_reader_u8(&r) == 0xAB, "reader u8");
    check(vci_reader_u16(&r) == 0x1234, "reader u16");
    check(vci_reader_u32(&r) == 0xDEADBEEFu, "reader u32");
    {
        uint16_t slen = vci_reader_u16(&r);
        const uint8_t *s = vci_reader_bytes(&r, slen);
        check(slen == 3 && s && memcmp(s, "VCI", 3) == 0, "reader str");
    }
    check(!r.underflow, "reader без underflow");
}

int main(void)
{
    test_crc16();
    test_frame_roundtrip();
    test_bad_crc_resync();
    test_fragmentation();
    test_wire_msg();
    test_writer_reader();

    if (g_failures) {
        fprintf(stderr, "%d проверок провалено\n", g_failures);
        return 1;
    }
    printf("test_vci_link: OK\n");
    return 0;
}
