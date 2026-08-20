/*
 * j2534_api.c -- реализация стандартных функций SAE J2534-1 v04.04.
 *
 * Общая схема каждой функции:
 *   1) dll_ensure_started() -- поднять транспорт/трейсер при первом вызове;
 *   2) vci_call_begin, затем vci_call_arg_xxx, затем vci_call_in -- записать
 *      ENTER с входными аргументами;
 *   3) собрать запрос по docs/protocol/vci_link_v1.md, вызвать wire_call();
 *   4) разобрать ответ, обновить локальные таблицы устройств/каналов;
 *   5) vci_call_arg_xxx для выходных параметров, last_error_set, vci_call_end.
 */
#include "dll_internal.h"
#include "j2534_ext.h"
#include "vci_symbols.h"

#include <stdio.h>
#include <string.h>

#define WIRE_RESP_BODY_MAX 8192u

/* ------------------------------------------------------------------ */
/* Общий помощник запрос/ответ                                         */
/* ------------------------------------------------------------------ */

static uint32_t wire_call(uint8_t msg_type, const uint8_t *req, size_t req_len,
                          uint8_t *resp_body, size_t *resp_body_len)
{
    uint8_t resp[WIRE_RESP_BODY_MAX + 4];
    size_t resp_len = sizeof(resp);
    int timed_out = 0;
    int trc;
    vci_reader rd;
    uint32_t status;

    if (!g_dll.rpc) return ERR_DEVICE_NOT_CONNECTED;

    trc = rpc_call(g_dll.rpc, msg_type, req, req_len, resp, &resp_len,
                   g_dll.cfg.rpc_timeout_ms ? g_dll.cfg.rpc_timeout_ms : 2000u, &timed_out);
    if (trc != VCI_T_OK) {
        return timed_out ? ERR_TIMEOUT : ERR_DEVICE_NOT_CONNECTED;
    }
    if (resp_len < 4) return ERR_FAILED;

    vci_reader_init(&rd, resp, resp_len);
    status = vci_reader_u32(&rd);

    if (resp_body && resp_body_len) {
        size_t remaining = vci_reader_remaining(&rd);
        size_t n = remaining;
        if (n > *resp_body_len) n = *resp_body_len;
        if (n) memcpy(resp_body, resp + (resp_len - remaining), n);
        *resp_body_len = n;
    } else if (resp_body_len) {
        *resp_body_len = 0;
    }
    return status;
}

static size_t serialize_msg(uint8_t *out, size_t out_size, const PASSTHRU_MSG *m)
{
    vci_wire_msg w;
    w.protocol_id = m->ProtocolID;
    w.rx_status = m->RxStatus;
    w.tx_flags = m->TxFlags;
    w.timestamp_us = m->Timestamp;
    w.data_size = m->DataSize;
    w.extra_data_index = m->ExtraDataIndex;
    w.data = m->Data;
    return vci_msg_serialize(out, out_size, &w);
}

static size_t deserialize_msg(const uint8_t *in, size_t in_size, PASSTHRU_MSG *m)
{
    vci_wire_msg w;
    size_t n = vci_msg_parse(in, in_size, &w);
    if (!n) return 0;
    memset(m, 0, sizeof(*m));
    m->ProtocolID = w.protocol_id;
    m->RxStatus = w.rx_status;
    m->TxFlags = w.tx_flags;
    m->Timestamp = w.timestamp_us;
    m->DataSize = w.data_size;
    m->ExtraDataIndex = w.extra_data_index;
    if (w.data_size && w.data_size <= sizeof(m->Data)) memcpy(m->Data, w.data, w.data_size);
    return n;
}

/* ------------------------------------------------------------------ */
/* PassThruOpen / PassThruClose                                        */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruOpen(const void *pName, uint32_t *pDeviceID)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;
    uint32_t local_id = 0;
    int first_open;
    char err[256];

    err[0] = '\0';
    vci_mutex_lock(g_dll.mutex);
    first_open = (g_dll.open_count == 0);
    vci_mutex_unlock(g_dll.mutex);

    if (dll_ensure_started(err, sizeof(err)) != 0) {
        last_error_set("PassThruOpen", ERR_DEVICE_NOT_CONNECTED, err);
        if (pDeviceID) *pDeviceID = 0;
        return ERR_DEVICE_NOT_CONNECTED;
    }

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_OPEN);
    vci_call_arg_ptr(&call, "pName", pName);
    vci_call_arg_ptr(&call, "pDeviceID", pDeviceID);
    vci_call_in(&call);

    if (!pDeviceID) {
        rc = ERR_NULL_PARAMETER;
    } else if (first_open) {
        uint8_t req[2 + 128];
        vci_writer w;
        uint8_t body[256];
        size_t body_len = sizeof(body);

        vci_writer_init(&w, req, sizeof(req));
        vci_writer_str(&w, pName ? (const char *)pName : "");

        rc = wire_call(VCI_MSG_OPEN, req, w.pos, body, &body_len);
        if (rc == STATUS_NOERROR) {
            vci_reader rd;
            uint16_t fwlen;
            const uint8_t *fwbytes;
            size_t n;

            vci_reader_init(&rd, body, body_len);
            g_dll.wire_device_id = vci_reader_u32(&rd);
            fwlen = vci_reader_u16(&rd);
            fwbytes = vci_reader_bytes(&rd, fwlen);
            n = fwlen;
            if (n >= sizeof(g_dll.firmware_version)) n = sizeof(g_dll.firmware_version) - 1;
            if (fwbytes && n) memcpy(g_dll.firmware_version, fwbytes, n);
            g_dll.firmware_version[n] = '\0';
        }
    }

    if (rc == STATUS_NOERROR) {
        uint32_t i;
        int placed = 0;
        vci_mutex_lock(g_dll.mutex);
        for (i = 0; i < RPC_MAX_DEVICES; i++) {
            if (!g_dll.devices[i].used) {
                g_dll.devices[i].used = 1;
                local_id = g_dll.next_device_id++;
                g_dll.devices[i].device_id = local_id;
                g_dll.open_count++;
                placed = 1;
                break;
            }
        }
        vci_mutex_unlock(g_dll.mutex);
        if (!placed) rc = ERR_EXCEEDED_LIMIT;
    }

    if (rc == STATUS_NOERROR) {
        *pDeviceID = local_id;
        vci_call_arg_u32(&call, "*pDeviceID", local_id);
        last_error_clear();
    } else {
        last_error_set("PassThruOpen", rc, err[0] ? err : NULL);
    }

    if (rc != STATUS_NOERROR) dll_maybe_stop();
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruClose(uint32_t DeviceID)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;
    int last_close = 0;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_CLOSE);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    vci_call_in(&call);

    if (!dll_find_device(DeviceID)) {
        rc = ERR_INVALID_DEVICE_ID;
    } else {
        vci_mutex_lock(g_dll.mutex);
        {
            uint32_t i;
            for (i = 0; i < RPC_MAX_DEVICES; i++) {
                if (g_dll.devices[i].used && g_dll.devices[i].device_id == DeviceID) {
                    g_dll.devices[i].used = 0;
                    g_dll.open_count--;
                    break;
                }
            }
            last_close = (g_dll.open_count <= 0);
        }
        vci_mutex_unlock(g_dll.mutex);

        if (last_close) {
            uint8_t req[4];
            vci_put_u32(req, g_dll.wire_device_id);
            rc = wire_call(VCI_MSG_CLOSE, req, sizeof(req), NULL, NULL);
        }
    }

    if (rc == STATUS_NOERROR) last_error_clear();
    else last_error_set("PassThruClose", rc, NULL);

    if (last_close) dll_maybe_stop();
    return vci_call_end(&call, rc);
}

/* ------------------------------------------------------------------ */
/* PassThruConnect / PassThruDisconnect                                */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruConnect(uint32_t DeviceID, uint32_t ProtocolID,
                                                uint32_t Flags, uint32_t BaudRate,
                                                uint32_t *pChannelID)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;
    uint32_t channel_id = 0;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_CONNECT);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    vci_call_arg_protocol(&call, "ProtocolID", ProtocolID);
    vci_call_arg_connect_flags(&call, "Flags", Flags);
    vci_call_arg_u32(&call, "BaudRate", BaudRate);
    vci_call_arg_ptr(&call, "pChannelID", pChannelID);
    vci_call_in(&call);

    if (!dll_find_device(DeviceID)) {
        rc = ERR_INVALID_DEVICE_ID;
    } else if (!pChannelID) {
        rc = ERR_NULL_PARAMETER;
    } else {
        uint8_t req[16];
        uint8_t body[8];
        size_t body_len = sizeof(body);
        vci_put_u32(req + 0, g_dll.wire_device_id);
        vci_put_u32(req + 4, ProtocolID);
        vci_put_u32(req + 8, Flags);
        vci_put_u32(req + 12, BaudRate);

        rc = wire_call(VCI_MSG_CONNECT, req, sizeof(req), body, &body_len);
        if (rc == STATUS_NOERROR && body_len >= 4) {
            channel_id = vci_get_u32(body);
        } else if (rc == STATUS_NOERROR) {
            rc = ERR_FAILED;
        }
    }

    if (rc == STATUS_NOERROR) {
        uint32_t i;
        int placed = 0;
        vci_mutex_lock(g_dll.mutex);
        for (i = 0; i < RPC_MAX_CHANNELS; i++) {
            if (!g_dll.channels[i].used) {
                g_dll.channels[i].used = 1;
                g_dll.channels[i].channel_id = channel_id;
                g_dll.channels[i].device_id = DeviceID;
                g_dll.channels[i].protocol_id = ProtocolID;
                placed = 1;
                break;
            }
        }
        vci_mutex_unlock(g_dll.mutex);
        if (!placed) rc = ERR_EXCEEDED_LIMIT;
        else rpc_channel_open(g_dll.rpc, channel_id);
    }

    if (rc == STATUS_NOERROR) {
        *pChannelID = channel_id;
        vci_call_arg_u32(&call, "*pChannelID", channel_id);
        last_error_clear();
    } else {
        last_error_set("PassThruConnect", rc, NULL);
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruDisconnect(uint32_t ChannelID)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_DISCONNECT);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_in(&call);

    if (!dll_find_channel(ChannelID)) {
        rc = ERR_INVALID_CHANNEL_ID;
    } else {
        uint8_t req[4];
        vci_put_u32(req, ChannelID);
        rc = wire_call(VCI_MSG_DISCONNECT, req, sizeof(req), NULL, NULL);

        vci_mutex_lock(g_dll.mutex);
        {
            uint32_t i;
            for (i = 0; i < RPC_MAX_CHANNELS; i++) {
                if (g_dll.channels[i].used && g_dll.channels[i].channel_id == ChannelID) {
                    g_dll.channels[i].used = 0;
                    break;
                }
            }
        }
        vci_mutex_unlock(g_dll.mutex);
        rpc_channel_close(g_dll.rpc, ChannelID);
    }

    if (rc == STATUS_NOERROR) last_error_clear();
    else last_error_set("PassThruDisconnect", rc, NULL);
    return vci_call_end(&call, rc);
}

/* ------------------------------------------------------------------ */
/* PassThruReadMsgs / PassThruWriteMsgs                                 */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruReadMsgs(uint32_t ChannelID, PASSTHRU_MSG *pMsg,
                                                 uint32_t *pNumMsgs, uint32_t Timeout)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;
    uint32_t got = 0;
    uint32_t requested;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_READ_MSGS);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_ptr(&call, "pMsg", pMsg);
    vci_call_arg_ptr(&call, "pNumMsgs", pNumMsgs);
    vci_call_arg_timeout(&call, "Timeout", Timeout);
    vci_call_in(&call);

    if (!dll_find_channel(ChannelID)) {
        rc = ERR_INVALID_CHANNEL_ID;
    } else if (!pMsg || !pNumMsgs) {
        rc = ERR_NULL_PARAMETER;
    } else {
        rx_queue_t *q = rpc_channel_find(g_dll.rpc, ChannelID);
        requested = *pNumMsgs;
        if (requested == 0) requested = 1;

        if (q) {
            uint64_t deadline_us = vci_mono_us() + (uint64_t)Timeout * 1000ull;
            for (;;) {
                got = rxq_pop_many(q, pMsg, requested);
                if (got > 0 || Timeout == 0) break;
                if (vci_mono_us() >= deadline_us) break;
                vci_sleep_ms(2);
            }
            if (rxq_take_overflow(q)) {
                rc = ERR_BUFFER_OVERFLOW;
            } else if (got == 0) {
                rc = (Timeout == 0) ? ERR_BUFFER_EMPTY : ERR_TIMEOUT;
            }
        } else {
            rc = ERR_INVALID_CHANNEL_ID;
        }
        *pNumMsgs = got;
    }

    if (got > 0) vci_call_arg_msg_array(&call, "*pMsg", pMsg, got);
    if (pNumMsgs) vci_call_arg_num_msgs(&call, "*pNumMsgs", got);

    if (rc == STATUS_NOERROR || rc == ERR_BUFFER_OVERFLOW) {
        if (rc == STATUS_NOERROR) last_error_clear();
        else last_error_set("PassThruReadMsgs", rc, NULL);
    } else {
        last_error_set("PassThruReadMsgs", rc, NULL);
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruWriteMsgs(uint32_t ChannelID, const PASSTHRU_MSG *pMsg,
                                                  uint32_t *pNumMsgs, uint32_t Timeout)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;
    uint32_t sent = 0;
    uint32_t count;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_WRITE_MSGS);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    count = pNumMsgs ? *pNumMsgs : 0;
    vci_call_arg_msg_array(&call, "pMsg", pMsg, count);
    vci_call_arg_ptr(&call, "pNumMsgs", pNumMsgs);
    vci_call_arg_timeout(&call, "Timeout", Timeout);
    vci_call_in(&call);

    if (!dll_find_channel(ChannelID)) {
        rc = ERR_INVALID_CHANNEL_ID;
    } else if (!pMsg || !pNumMsgs) {
        rc = ERR_NULL_PARAMETER;
    } else {
        uint8_t req[65536];
        vci_writer w;
        uint8_t body[8];
        size_t body_len = sizeof(body);
        uint32_t i;

        vci_writer_init(&w, req, sizeof(req));
        vci_writer_u32(&w, ChannelID);
        vci_writer_u32(&w, Timeout);
        vci_writer_u32(&w, count);
        for (i = 0; i < count; i++) {
            uint8_t one[VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
            size_t n = serialize_msg(one, sizeof(one), &pMsg[i]);
            vci_writer_bytes(&w, one, n);
        }
        if (w.overflow) {
            rc = ERR_EXCEEDED_LIMIT;
        } else {
            rc = wire_call(VCI_MSG_WRITE_MSGS, req, w.pos, body, &body_len);
            if (body_len >= 4) sent = vci_get_u32(body);
        }
    }

    if (pNumMsgs) *pNumMsgs = sent;
    if (sent > 0 && sent <= count) {
        uint32_t i;
        for (i = 0; i < sent; i++) {
            vci_wire_msg wm;
            wm.protocol_id = pMsg[i].ProtocolID;
            wm.rx_status = pMsg[i].RxStatus;
            wm.tx_flags = pMsg[i].TxFlags;
            wm.timestamp_us = pMsg[i].Timestamp;
            wm.data_size = pMsg[i].DataSize;
            wm.extra_data_index = pMsg[i].ExtraDataIndex;
            wm.data = pMsg[i].Data;
            vci_trace_bus_msg(g_dll.trace, 1, ChannelID, &wm);
        }
    }
    vci_call_arg_num_msgs(&call, "*pNumMsgs", sent);

    if (rc == STATUS_NOERROR) last_error_clear();
    else last_error_set("PassThruWriteMsgs", rc, NULL);
    return vci_call_end(&call, rc);
}

/* ------------------------------------------------------------------ */
/* Периодические сообщения                                             */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruStartPeriodicMsg(uint32_t ChannelID,
                                                         const PASSTHRU_MSG *pMsg,
                                                         uint32_t *pMsgID, uint32_t TimeInterval)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;
    uint32_t msg_id = 0;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_START_PERIODIC_MSG);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_msg(&call, "pMsg", pMsg);
    vci_call_arg_ptr(&call, "pMsgID", pMsgID);
    vci_call_arg_u32(&call, "TimeInterval", TimeInterval);
    vci_call_in(&call);

    if (!dll_find_channel(ChannelID)) {
        rc = ERR_INVALID_CHANNEL_ID;
    } else if (!pMsg || !pMsgID) {
        rc = ERR_NULL_PARAMETER;
    } else {
        uint8_t req[8 + VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
        vci_writer w;
        uint8_t body[4];
        size_t body_len = sizeof(body);
        uint8_t one[VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
        size_t n = serialize_msg(one, sizeof(one), pMsg);

        vci_writer_init(&w, req, sizeof(req));
        vci_writer_u32(&w, ChannelID);
        vci_writer_u32(&w, TimeInterval);
        vci_writer_bytes(&w, one, n);

        rc = wire_call(VCI_MSG_START_PERIODIC, req, w.pos, body, &body_len);
        if (rc == STATUS_NOERROR && body_len >= 4) msg_id = vci_get_u32(body);
    }

    if (rc == STATUS_NOERROR) {
        *pMsgID = msg_id;
        vci_call_arg_u32(&call, "*pMsgID", msg_id);
        last_error_clear();
    } else {
        last_error_set("PassThruStartPeriodicMsg", rc, NULL);
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruStopPeriodicMsg(uint32_t ChannelID, uint32_t MsgID)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_STOP_PERIODIC_MSG);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_u32(&call, "MsgID", MsgID);
    vci_call_in(&call);

    if (!dll_find_channel(ChannelID)) {
        rc = ERR_INVALID_CHANNEL_ID;
    } else {
        uint8_t req[8];
        vci_put_u32(req + 0, ChannelID);
        vci_put_u32(req + 4, MsgID);
        rc = wire_call(VCI_MSG_STOP_PERIODIC, req, sizeof(req), NULL, NULL);
    }

    if (rc == STATUS_NOERROR) last_error_clear();
    else last_error_set("PassThruStopPeriodicMsg", rc, NULL);
    return vci_call_end(&call, rc);
}

/* ------------------------------------------------------------------ */
/* Фильтры                                                              */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruStartMsgFilter(uint32_t ChannelID, uint32_t FilterType,
                                                       const PASSTHRU_MSG *pMaskMsg,
                                                       const PASSTHRU_MSG *pPatternMsg,
                                                       const PASSTHRU_MSG *pFlowControlMsg,
                                                       uint32_t *pFilterID)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;
    uint32_t filter_id = 0;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_START_MSG_FILTER);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_filter_type(&call, "FilterType", FilterType);
    vci_call_arg_msg(&call, "pMaskMsg", pMaskMsg);
    vci_call_arg_msg(&call, "pPatternMsg", pPatternMsg);
    vci_call_arg_msg(&call, "pFlowControlMsg", pFlowControlMsg);
    vci_call_arg_ptr(&call, "pFilterID", pFilterID);
    vci_call_in(&call);

    if (!dll_find_channel(ChannelID)) {
        rc = ERR_INVALID_CHANNEL_ID;
    } else if (!pMaskMsg || !pPatternMsg || !pFilterID) {
        rc = ERR_NULL_PARAMETER;
    } else if (FilterType == FLOW_CONTROL_FILTER && !pFlowControlMsg) {
        rc = ERR_NULL_PARAMETER;
    } else {
        uint8_t req[8 + 3 * (VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA) + 1];
        vci_writer w;
        uint8_t body[4];
        size_t body_len = sizeof(body);
        uint8_t one[VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
        size_t n;

        vci_writer_init(&w, req, sizeof(req));
        vci_writer_u32(&w, ChannelID);
        vci_writer_u32(&w, FilterType);
        n = serialize_msg(one, sizeof(one), pMaskMsg);
        vci_writer_bytes(&w, one, n);
        n = serialize_msg(one, sizeof(one), pPatternMsg);
        vci_writer_bytes(&w, one, n);
        if (FilterType == FLOW_CONTROL_FILTER) {
            vci_writer_u8(&w, 1);
            n = serialize_msg(one, sizeof(one), pFlowControlMsg);
            vci_writer_bytes(&w, one, n);
        } else {
            vci_writer_u8(&w, 0);
        }

        rc = wire_call(VCI_MSG_START_FILTER, req, w.pos, body, &body_len);
        if (rc == STATUS_NOERROR && body_len >= 4) filter_id = vci_get_u32(body);
    }

    if (rc == STATUS_NOERROR) {
        *pFilterID = filter_id;
        vci_call_arg_u32(&call, "*pFilterID", filter_id);
        last_error_clear();
    } else {
        last_error_set("PassThruStartMsgFilter", rc, NULL);
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruStopMsgFilter(uint32_t ChannelID, uint32_t FilterID)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_STOP_MSG_FILTER);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_u32(&call, "FilterID", FilterID);
    vci_call_in(&call);

    if (!dll_find_channel(ChannelID)) {
        rc = ERR_INVALID_CHANNEL_ID;
    } else {
        uint8_t req[8];
        vci_put_u32(req + 0, ChannelID);
        vci_put_u32(req + 4, FilterID);
        rc = wire_call(VCI_MSG_STOP_FILTER, req, sizeof(req), NULL, NULL);
    }

    if (rc == STATUS_NOERROR) last_error_clear();
    else last_error_set("PassThruStopMsgFilter", rc, NULL);
    return vci_call_end(&call, rc);
}

/* ------------------------------------------------------------------ */
/* Программирующее напряжение / версия / последняя ошибка               */
/* ------------------------------------------------------------------ */

J2534_EXPORT uint32_t J2534_API PassThruSetProgrammingVoltage(uint32_t DeviceID,
                                                              uint32_t PinNumber,
                                                              uint32_t Voltage)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_SET_PROG_VOLTAGE);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    vci_call_arg_u32(&call, "PinNumber", PinNumber);
    vci_call_arg_voltage(&call, "Voltage", Voltage);
    vci_call_in(&call);

    if (!dll_find_device(DeviceID)) {
        rc = ERR_INVALID_DEVICE_ID;
    } else {
        uint8_t req[12];
        vci_put_u32(req + 0, g_dll.wire_device_id);
        vci_put_u32(req + 4, PinNumber);
        vci_put_u32(req + 8, Voltage);
        rc = wire_call(VCI_MSG_SET_PROG_VOLTAGE, req, sizeof(req), NULL, NULL);
    }

    if (rc == STATUS_NOERROR) last_error_clear();
    else last_error_set("PassThruSetProgrammingVoltage", rc, NULL);
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruReadVersion(uint32_t DeviceID, char *pFirmwareVersion,
                                                    char *pDllVersion, char *pApiVersion)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_READ_VERSION);
    vci_call_arg_u32(&call, "DeviceID", DeviceID);
    vci_call_arg_ptr(&call, "pFirmwareVersion", pFirmwareVersion);
    vci_call_arg_ptr(&call, "pDllVersion", pDllVersion);
    vci_call_arg_ptr(&call, "pApiVersion", pApiVersion);
    vci_call_in(&call);

    if (!dll_find_device(DeviceID)) {
        rc = ERR_INVALID_DEVICE_ID;
    } else {
        uint8_t req[4];
        uint8_t body[128];
        size_t body_len = sizeof(body);
        vci_put_u32(req, g_dll.wire_device_id);
        rc = wire_call(VCI_MSG_READ_VERSION, req, sizeof(req), body, &body_len);
        if (rc == STATUS_NOERROR) {
            vci_reader rd;
            uint16_t n;
            const uint8_t *s;
            vci_reader_init(&rd, body, body_len);
            n = vci_reader_u16(&rd);
            s = vci_reader_bytes(&rd, n);
            if (s && n) {
                size_t cn = n;
                if (cn > sizeof(g_dll.firmware_version) - 1) cn = sizeof(g_dll.firmware_version) - 1;
                memcpy(g_dll.firmware_version, s, cn);
                g_dll.firmware_version[cn] = '\0';
            }
        }
    }

    if (rc == STATUS_NOERROR) {
        if (pFirmwareVersion) snprintf(pFirmwareVersion, 80, "%s", g_dll.firmware_version);
        if (pDllVersion) snprintf(pDllVersion, 80, "%s", VCI_DLL_VERSION);
        if (pApiVersion) snprintf(pApiVersion, 80, "%s", VCI_DLL_API_VERSION);
        if (pFirmwareVersion) vci_call_arg_str(&call, "*pFirmwareVersion", pFirmwareVersion);
        if (pDllVersion) vci_call_arg_str(&call, "*pDllVersion", pDllVersion);
        if (pApiVersion) vci_call_arg_str(&call, "*pApiVersion", pApiVersion);
        last_error_clear();
    } else {
        last_error_set("PassThruReadVersion", rc, NULL);
    }
    return vci_call_end(&call, rc);
}

J2534_EXPORT uint32_t J2534_API PassThruGetLastError(char *pErrorDescription)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_GET_LAST_ERROR);
    vci_call_arg_ptr(&call, "pErrorDescription", pErrorDescription);
    vci_call_in(&call);

    if (!pErrorDescription) {
        rc = ERR_NULL_PARAMETER;
    } else {
        snprintf(pErrorDescription, 80, "%s", last_error_get());
        vci_call_arg_str(&call, "*pErrorDescription", pErrorDescription);
    }
    return vci_call_end(&call, rc);
}

/* ------------------------------------------------------------------ */
/* PassThruIoctl                                                        */
/* ------------------------------------------------------------------ */

static uint32_t ioctl_get_config(uint32_t ChannelID, SCONFIG_LIST *list)
{
    uint8_t req[4 + 4 * 64];
    vci_writer w;
    uint8_t body[4 + 8 * 64];
    size_t body_len = sizeof(body);
    uint32_t i, rc;

    if (!list || !list->ConfigPtr || list->NumOfParams == 0) return ERR_NULL_PARAMETER;
    if (list->NumOfParams > 64) return ERR_EXCEEDED_LIMIT;

    vci_writer_init(&w, req, sizeof(req));
    vci_writer_u32(&w, list->NumOfParams);
    for (i = 0; i < list->NumOfParams; i++) vci_writer_u32(&w, list->ConfigPtr[i].Parameter);

    {
        uint8_t ioreq[4 + 4 + 4 + sizeof(req)];
        vci_writer iw;
        vci_writer_init(&iw, ioreq, sizeof(ioreq));
        vci_writer_u32(&iw, ChannelID);
        vci_writer_u32(&iw, GET_CONFIG);
        vci_writer_u32(&iw, (uint32_t)w.pos);
        vci_writer_bytes(&iw, req, w.pos);
        rc = wire_call(VCI_MSG_IOCTL, ioreq, iw.pos, body, &body_len);
    }
    if (rc != STATUS_NOERROR) return rc;

    {
        vci_reader rd;
        uint32_t iolen, count, n;
        vci_reader_init(&rd, body, body_len);
        iolen = vci_reader_u32(&rd);
        (void)iolen;
        count = vci_reader_u32(&rd);
        n = count < list->NumOfParams ? count : list->NumOfParams;
        for (i = 0; i < n; i++) {
            list->ConfigPtr[i].Parameter = vci_reader_u32(&rd);
            list->ConfigPtr[i].Value = vci_reader_u32(&rd);
        }
        vci_trace_config(g_dll.trace, ChannelID, GET_CONFIG, list->ConfigPtr, n);
    }
    return STATUS_NOERROR;
}

static uint32_t ioctl_set_config(uint32_t ChannelID, const SCONFIG_LIST *list)
{
    uint8_t req[4 + 8 * 64];
    vci_writer w;
    uint32_t i, rc;

    if (!list || !list->ConfigPtr || list->NumOfParams == 0) return ERR_NULL_PARAMETER;
    if (list->NumOfParams > 64) return ERR_EXCEEDED_LIMIT;

    vci_writer_init(&w, req, sizeof(req));
    vci_writer_u32(&w, list->NumOfParams);
    for (i = 0; i < list->NumOfParams; i++) {
        vci_writer_u32(&w, list->ConfigPtr[i].Parameter);
        vci_writer_u32(&w, list->ConfigPtr[i].Value);
    }

    {
        uint8_t ioreq[4 + 4 + 4 + sizeof(req)];
        vci_writer iw;
        vci_writer_init(&iw, ioreq, sizeof(ioreq));
        vci_writer_u32(&iw, ChannelID);
        vci_writer_u32(&iw, SET_CONFIG);
        vci_writer_u32(&iw, (uint32_t)w.pos);
        vci_writer_bytes(&iw, req, w.pos);
        rc = wire_call(VCI_MSG_IOCTL, ioreq, iw.pos, NULL, NULL);
    }
    if (rc == STATUS_NOERROR) {
        vci_trace_config(g_dll.trace, ChannelID, SET_CONFIG, list->ConfigPtr, list->NumOfParams);
    }
    return rc;
}

static uint32_t ioctl_no_payload(uint32_t id_param, uint32_t ioctl_id, uint32_t *out_u32)
{
    uint8_t ioreq[12];
    uint8_t body[4 + 4];
    size_t body_len = sizeof(body);
    vci_writer iw;
    uint32_t rc;

    vci_writer_init(&iw, ioreq, sizeof(ioreq));
    vci_writer_u32(&iw, id_param);
    vci_writer_u32(&iw, ioctl_id);
    vci_writer_u32(&iw, 0);
    rc = wire_call(VCI_MSG_IOCTL, ioreq, iw.pos, body, &body_len);
    if (rc == STATUS_NOERROR && out_u32 && body_len >= 8) {
        vci_reader rd;
        vci_reader_init(&rd, body, body_len);
        (void)vci_reader_u32(&rd); /* io payload_len echoed */
        *out_u32 = vci_reader_u32(&rd);
    }
    return rc;
}

static uint32_t ioctl_sbyte_array(uint32_t ChannelID, uint32_t ioctl_id,
                                  const SBYTE_ARRAY *in, SBYTE_ARRAY *out)
{
    uint8_t req[4 + 4096];
    vci_writer w;
    uint32_t n_in = (in && in->BytePtr) ? in->NumOfBytes : 0;
    uint32_t rc;
    uint8_t body[4 + 4096 + 8];
    size_t body_len = sizeof(body);

    if (n_in > 4096) n_in = 4096;
    vci_writer_init(&w, req, sizeof(req));
    vci_writer_u32(&w, n_in);
    if (n_in) vci_writer_bytes(&w, in->BytePtr, n_in);

    {
        uint8_t ioreq[4 + 4 + 4 + sizeof(req)];
        vci_writer iw;
        vci_writer_init(&iw, ioreq, sizeof(ioreq));
        vci_writer_u32(&iw, ChannelID);
        vci_writer_u32(&iw, ioctl_id);
        vci_writer_u32(&iw, (uint32_t)w.pos);
        vci_writer_bytes(&iw, req, w.pos);
        rc = wire_call(VCI_MSG_IOCTL, ioreq, iw.pos, body, &body_len);
    }
    if (rc == STATUS_NOERROR && out && out->BytePtr) {
        vci_reader rd;
        uint32_t iolen, n_out;
        vci_reader_init(&rd, body, body_len);
        iolen = vci_reader_u32(&rd);
        (void)iolen;
        n_out = vci_reader_u32(&rd);
        {
            const uint8_t *p = vci_reader_bytes(&rd, n_out);
            uint32_t cap = out->NumOfBytes;
            uint32_t cn = (n_out < cap) ? n_out : cap;
            if (p && cn) memcpy(out->BytePtr, p, cn);
            out->NumOfBytes = cn;
        }
    }
    return rc;
}

static uint32_t ioctl_fast_init(uint32_t ChannelID, const PASSTHRU_MSG *in, PASSTHRU_MSG *out)
{
    uint8_t one[VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
    size_t n;
    uint8_t body[8 + VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
    size_t body_len = sizeof(body);
    uint32_t rc;

    if (!in) return ERR_NULL_PARAMETER;
    n = serialize_msg(one, sizeof(one), in);

    {
        uint8_t ioreq[4 + 4 + 4 + sizeof(one)];
        vci_writer iw;
        vci_writer_init(&iw, ioreq, sizeof(ioreq));
        vci_writer_u32(&iw, ChannelID);
        vci_writer_u32(&iw, FAST_INIT);
        vci_writer_u32(&iw, (uint32_t)n);
        vci_writer_bytes(&iw, one, n);
        rc = wire_call(VCI_MSG_IOCTL, ioreq, iw.pos, body, &body_len);
    }
    if (rc == STATUS_NOERROR && out) {
        vci_reader rd;
        uint32_t iolen;
        vci_reader_init(&rd, body, body_len);
        iolen = vci_reader_u32(&rd);
        if (iolen) deserialize_msg(body + 4, body_len - 4, out);
    }
    return rc;
}

J2534_EXPORT uint32_t J2534_API PassThruIoctl(uint32_t ChannelID, uint32_t IoctlID,
                                              const void *pInput, void *pOutput)
{
    vci_call call;
    uint32_t rc = STATUS_NOERROR;

    vci_call_begin(g_dll.trace, &call, VCI_API_PASSTHRU_IOCTL);
    vci_call_arg_u32(&call, "ChannelID", ChannelID);
    vci_call_arg_ioctl(&call, "IoctlID", IoctlID);
    vci_call_arg_ptr(&call, "pInput", pInput);
    vci_call_arg_ptr(&call, "pOutput", pOutput);
    vci_call_in(&call);

    switch (IoctlID) {
    case GET_CONFIG:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        rc = ioctl_get_config(ChannelID, (SCONFIG_LIST *)pInput);
        break;
    case SET_CONFIG:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        rc = ioctl_set_config(ChannelID, (const SCONFIG_LIST *)pInput);
        break;
    case READ_VBATT:
        if (!dll_find_device(ChannelID)) { rc = ERR_INVALID_DEVICE_ID; break; }
        if (!pOutput) { rc = ERR_NULL_PARAMETER; break; }
        rc = ioctl_no_payload(g_dll.wire_device_id, READ_VBATT, (uint32_t *)pOutput);
        if (rc == STATUS_NOERROR) vci_trace_vbatt(g_dll.trace, ChannelID, *(uint32_t *)pOutput);
        break;
    case READ_PROG_VOLTAGE:
        if (!dll_find_device(ChannelID)) { rc = ERR_INVALID_DEVICE_ID; break; }
        if (!pOutput) { rc = ERR_NULL_PARAMETER; break; }
        rc = ioctl_no_payload(g_dll.wire_device_id, READ_PROG_VOLTAGE, (uint32_t *)pOutput);
        break;
    case CLEAR_TX_BUFFER:
    case CLEAR_PERIODIC_MSGS:
    case CLEAR_MSG_FILTERS:
    case CLEAR_FUNCT_MSG_LOOKUP_TABLE:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        {
            uint8_t ioreq[12];
            vci_writer iw;
            vci_writer_init(&iw, ioreq, sizeof(ioreq));
            vci_writer_u32(&iw, ChannelID);
            vci_writer_u32(&iw, IoctlID);
            vci_writer_u32(&iw, 0);
            rc = wire_call(VCI_MSG_IOCTL, ioreq, iw.pos, NULL, NULL);
        }
        break;
    case CLEAR_RX_BUFFER:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        {
            uint8_t ioreq[12];
            vci_writer iw;
            vci_writer_init(&iw, ioreq, sizeof(ioreq));
            vci_writer_u32(&iw, ChannelID);
            vci_writer_u32(&iw, IoctlID);
            vci_writer_u32(&iw, 0);
            rc = wire_call(VCI_MSG_IOCTL, ioreq, iw.pos, NULL, NULL);
        }
        if (rc == STATUS_NOERROR) {
            rx_queue_t *q = rpc_channel_find(g_dll.rpc, ChannelID);
            if (q) {
                PASSTHRU_MSG sink[64];
                while (rxq_pop_many(q, sink, 64) == 64) { /* drain */ }
                rxq_take_overflow(q);
            }
        }
        break;
    case FIVE_BAUD_INIT:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        rc = ioctl_sbyte_array(ChannelID, FIVE_BAUD_INIT, (const SBYTE_ARRAY *)pInput,
                               (SBYTE_ARRAY *)pOutput);
        break;
    case FAST_INIT:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        rc = ioctl_fast_init(ChannelID, (const PASSTHRU_MSG *)pInput, (PASSTHRU_MSG *)pOutput);
        break;
    case ADD_TO_FUNCT_MSG_LOOKUP_TABLE:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        rc = ioctl_sbyte_array(ChannelID, ADD_TO_FUNCT_MSG_LOOKUP_TABLE,
                               (const SBYTE_ARRAY *)pInput, NULL);
        break;
    case DELETE_FROM_FUNCT_MSG_LOOKUP_TABLE:
        if (!dll_find_channel(ChannelID)) { rc = ERR_INVALID_CHANNEL_ID; break; }
        rc = ioctl_sbyte_array(ChannelID, DELETE_FROM_FUNCT_MSG_LOOKUP_TABLE,
                               (const SBYTE_ARRAY *)pInput, NULL);
        break;
    default:
        /* J2534-2 и прочие незнакомые ioctl -- всегда локально, без обращения
         * к устройству (см. docs/protocol/j2534_notes.md §4.3). */
        rc = ERR_NOT_SUPPORTED;
        break;
    }

    if (rc == STATUS_NOERROR) last_error_clear();
    else last_error_set("PassThruIoctl", rc, NULL);
    return vci_call_end(&call, rc);
}
