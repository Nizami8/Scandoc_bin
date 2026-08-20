#include "core/passthru_msg.h"

#include <string.h>

size_t vci_passthru_msg_encode(uint8_t *out, size_t out_cap, const vci_passthru_msg_t *msg)
{
    if (out == NULL || msg == NULL) {
        return 0u;
    }
    if (msg->data_size > VCI_MSG_MAX_DATA) {
        return 0u;
    }
    const size_t need = vci_passthru_msg_wire_len(msg->data_size);
    if (out_cap < need) {
        return 0u;
    }
    if (msg->data_size != 0u && msg->data == NULL) {
        return 0u;
    }

    vci_wr_u32(&out[0], msg->protocol_id);
    vci_wr_u32(&out[4], msg->rx_status);
    vci_wr_u32(&out[8], msg->tx_flags);
    vci_wr_u32(&out[12], msg->timestamp_us);
    vci_wr_u32(&out[16], msg->data_size);
    vci_wr_u32(&out[20], msg->extra_data_index);
    if (msg->data_size != 0u) {
        memcpy(&out[VCI_PASSTHRU_MSG_HDR_LEN], msg->data, msg->data_size);
    }
    return need;
}

size_t vci_passthru_msg_decode(const uint8_t *in, size_t in_len, vci_passthru_msg_t *msg)
{
    if (in == NULL || msg == NULL || in_len < VCI_PASSTHRU_MSG_HDR_LEN) {
        return 0u;
    }
    const uint32_t data_size = vci_rd_u32(&in[16]);
    if (data_size > VCI_MSG_MAX_DATA) {
        return 0u;
    }
    const size_t need = vci_passthru_msg_wire_len(data_size);
    if (in_len < need) {
        return 0u;
    }

    msg->protocol_id = vci_rd_u32(&in[0]);
    msg->rx_status = vci_rd_u32(&in[4]);
    msg->tx_flags = vci_rd_u32(&in[8]);
    msg->timestamp_us = vci_rd_u32(&in[12]);
    msg->data_size = data_size;
    msg->extra_data_index = vci_rd_u32(&in[20]);
    msg->data = (data_size != 0u) ? &in[VCI_PASSTHRU_MSG_HDR_LEN] : NULL;
    return need;
}
