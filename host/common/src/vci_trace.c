/*
 * vci_trace.c -- реализация слоя трассировки полной точности.
 *
 * Формат бинарного лога -- docs/protocol/log_format.md. Текстовый лог --
 * тот же документ, §5. Оба синка пишутся синхронно под одним мьютексом,
 * чтобы порядок записей в файле совпадал с порядком фактических вызовов
 * при многопоточном клиенте (дилерское ПО иногда дёргает API из нескольких
 * потоков).
 */
#include "vci_trace.h"

#include "vci_platform.h"
#include "vci_symbols.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct vci_trace {
    uint32_t   source;
    char       component[32];
    uint64_t   t0_mono_us;
    uint64_t   t0_wall_ns;
    uint32_t   pid;
    vci_mutex *mutex;

    int            text_on;
    int            bin_on;
    int            dev_on;
    int            raw_frames;
    vci_log_level  level;

    FILE *text_f;
    FILE *bin_f;
    FILE *dev_f;

    char text_path[600];
    char bin_path[600];
    char dev_path[600];

    uint32_t next_call_seq;
};

/* ------------------------------------------------------------------ */
/* Вспомогательные функции путей/файлов                                */
/* ------------------------------------------------------------------ */

static void wall_to_filename_stamp(uint64_t wall_ns, char *buf, size_t buf_size)
{
    char full[64];
    size_t i, j;
    vci_format_wall(wall_ns, full, sizeof(full));
    /* "YYYY-MM-DD HH:MM:SS.mmm" -> "YYYYMMDD-HHMMSS-mmm" (безопасно для имён файлов) */
    j = 0;
    for (i = 0; full[i] && j + 1 < buf_size; i++) {
        char c = full[i];
        if (c == '-' || c == ':' || c == ' ' || c == '.') {
            if (c == ' ') { buf[j++] = '-'; continue; }
            if (c == '.') { buf[j++] = '-'; continue; }
            continue; /* пропускаем '-' и ':' внутри даты/времени */
        }
        buf[j++] = c;
    }
    buf[j] = '\0';
}

static FILE *open_log_file(const char *dir, const char *name, char *out_path, size_t out_size)
{
    FILE *f;
    if (dir && dir[0]) {
        vci_mkpath(dir);
        snprintf(out_path, out_size, "%s%s%s", dir,
#if defined(_WIN32)
                 "\\",
#else
                 "/",
#endif
                 name);
    } else {
        snprintf(out_path, out_size, "%s", name);
    }
    f = fopen(out_path, "wb");
    return f;
}

/* ------------------------------------------------------------------ */
/* Заголовок бинарного файла (см. log_format.md §2)                    */
/* ------------------------------------------------------------------ */

static void write_bin_header(FILE *f, uint32_t source, uint64_t t0_mono_us,
                             uint64_t t0_wall_ns, uint32_t pid, const char *producer)
{
    uint8_t hdr[VCI_LOG_HEADER_SIZE];
    size_t plen;
    memset(hdr, 0, sizeof(hdr));
    memcpy(hdr + 0, VCI_LOG_MAGIC, 8); /* "VCILOG1" + NUL уже 8 байт по strlen+1 */
    /* offset 8: version */
    hdr[8] = (uint8_t)(VCI_LOG_VERSION & 0xFF); hdr[9] = 0; hdr[10] = 0; hdr[11] = 0;
    /* offset 12: endian mark */
    hdr[12] = 0x01; hdr[13] = 0x02; hdr[14] = 0x03; hdr[15] = 0x04;
    /* offset 16: source */
    hdr[16] = (uint8_t)(source & 0xFF);
    /* offset 20: header_len */
    hdr[20] = (uint8_t)(VCI_LOG_HEADER_SIZE & 0xFF);
    /* offset 24: t0_mono_us (u64 LE) */
    {
        int i;
        for (i = 0; i < 8; i++) hdr[24 + i] = (uint8_t)((t0_mono_us >> (8 * i)) & 0xFF);
        for (i = 0; i < 8; i++) hdr[32 + i] = (uint8_t)((t0_wall_ns >> (8 * i)) & 0xFF);
    }
    /* offset 40: pid */
    hdr[40] = (uint8_t)(pid & 0xFF);
    hdr[41] = (uint8_t)((pid >> 8) & 0xFF);
    hdr[42] = (uint8_t)((pid >> 16) & 0xFF);
    hdr[43] = (uint8_t)((pid >> 24) & 0xFF);
    /* offset 48: producer[16] */
    plen = strlen(producer);
    if (plen > 15) plen = 15;
    memcpy(hdr + 48, producer, plen);

    fwrite(hdr, 1, sizeof(hdr), f);
    fflush(f);
}

/* ------------------------------------------------------------------ */
/* Жизненный цикл                                                      */
/* ------------------------------------------------------------------ */

vci_trace *vci_trace_create(const vci_config *cfg, const char *component, uint32_t source)
{
    vci_trace *tr;
    char stamp[32];
    char base[192];

    tr = (vci_trace *)calloc(1, sizeof(*tr));
    if (!tr) return NULL;

    tr->source = source;
    snprintf(tr->component, sizeof(tr->component), "%s", component ? component : "vci");
    tr->t0_mono_us = vci_mono_us();
    tr->t0_wall_ns = vci_wall_ns();
    tr->pid = vci_process_id();
    tr->mutex = vci_mutex_create();
    tr->next_call_seq = 1;

    if (!cfg || !cfg->log_enable) {
        return tr; /* полностью выключенный трейсер: безопасные no-op вызовы */
    }

    tr->level = cfg->log_level;
    tr->raw_frames = cfg->log_raw_frames;
    tr->text_on = cfg->log_text;
    tr->bin_on = cfg->log_binary;
    tr->dev_on = cfg->log_device;

    wall_to_filename_stamp(tr->t0_wall_ns, stamp, sizeof(stamp));
    snprintf(base, sizeof(base), "%s-%s-%u-%s",
             (cfg->log_prefix[0] ? cfg->log_prefix : "vci"),
             tr->component, (unsigned)tr->pid, stamp);

    if (tr->text_on) {
        char name[224];
        snprintf(name, sizeof(name), "%s.log", base);
        tr->text_f = open_log_file(cfg->log_dir, name, tr->text_path, sizeof(tr->text_path));
        tr->text_on = (tr->text_f != NULL);
    }
    if (tr->bin_on) {
        char name[224];
        snprintf(name, sizeof(name), "%s.vlog", base);
        tr->bin_f = open_log_file(cfg->log_dir, name, tr->bin_path, sizeof(tr->bin_path));
        if (tr->bin_f) {
            write_bin_header(tr->bin_f, source, tr->t0_mono_us, tr->t0_wall_ns, tr->pid, tr->component);
        }
        tr->bin_on = (tr->bin_f != NULL);
    }
    if (tr->dev_on) {
        char name[224];
        snprintf(name, sizeof(name), "%s.dev.vlog", base);
        tr->dev_f = open_log_file(cfg->log_dir, name, tr->dev_path, sizeof(tr->dev_path));
        if (tr->dev_f) {
            write_bin_header(tr->dev_f, VCI_LOG_SOURCE_DEVICE, tr->t0_mono_us, tr->t0_wall_ns,
                             tr->pid, "vci-device");
        }
        tr->dev_on = (tr->dev_f != NULL);
    }
    return tr;
}

void vci_trace_destroy(vci_trace *tr)
{
    if (!tr) return;
    if (tr->text_f) fclose(tr->text_f);
    if (tr->bin_f) fclose(tr->bin_f);
    if (tr->dev_f) fclose(tr->dev_f);
    vci_mutex_destroy(tr->mutex);
    free(tr);
}

uint64_t vci_trace_t0_us(const vci_trace *tr) { return tr ? tr->t0_mono_us : 0; }

const char *vci_trace_text_path(const vci_trace *tr) { return (tr && tr->text_on) ? tr->text_path : ""; }
const char *vci_trace_binary_path(const vci_trace *tr) { return (tr && tr->bin_on) ? tr->bin_path : ""; }
const char *vci_trace_device_path(const vci_trace *tr) { return (tr && tr->dev_on) ? tr->dev_path : ""; }

int vci_trace_enabled(const vci_trace *tr, vci_log_level lvl)
{
    if (!tr) return 0;
    return (tr->text_on || tr->bin_on) && (int)lvl <= (int)tr->level && lvl != VCI_LOG_OFF;
}

/* ------------------------------------------------------------------ */
/* Запись бинарной записи (заголовок 16 байт + тело)                   */
/* ------------------------------------------------------------------ */

static void bin_write_record(vci_trace *tr, FILE *f, uint16_t rec_type,
                             const uint8_t *body, size_t body_len)
{
    uint8_t hdr[16];
    uint64_t t_us;
    if (!f) return;
    t_us = vci_mono_us();
    vci_put_u16(hdr + 0, rec_type);
    vci_put_u16(hdr + 2, 0);
    vci_put_u32(hdr + 4, (uint32_t)body_len);
    vci_put_u64(hdr + 8, t_us);
    fwrite(hdr, 1, sizeof(hdr), f);
    if (body_len && body) fwrite(body, 1, body_len, f);
    fflush(f);
    (void)tr;
}

/* ------------------------------------------------------------------ */
/* Текстовый лог: вспомогательные функции времени/уровня                */
/* ------------------------------------------------------------------ */

static const char *level_name_short(vci_log_level lvl)
{
    switch (lvl) {
    case VCI_LOG_ERROR: return "ERROR";
    case VCI_LOG_INFO:  return "INFO ";
    case VCI_LOG_DEBUG: return "DEBUG";
    case VCI_LOG_TRACE: return "TRACE";
    default:            return "?????";
    }
}

static void text_write_prefix(vci_trace *tr, vci_log_level lvl, uint32_t thread_id)
{
    char stamp[40];
    vci_format_wall(vci_wall_ns(), stamp, sizeof(stamp));
    fprintf(tr->text_f, "%s [tid=%u] %s ", stamp, (unsigned)thread_id, level_name_short(lvl));
}

/* ------------------------------------------------------------------ */
/* Аргументы вызова                                                     */
/* ------------------------------------------------------------------ */

static void call_text_append(vci_call *c, const char *fmt, ...)
{
    va_list ap;
    int n;
    if (c->text_len >= sizeof(c->text) - 1) return;
    va_start(ap, fmt);
    n = vsnprintf(c->text + c->text_len, sizeof(c->text) - c->text_len, fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t add = (size_t)n;
        if (add > sizeof(c->text) - 1 - c->text_len) add = sizeof(c->text) - 1 - c->text_len;
        c->text_len += add;
    }
}

/* Пишет один TLV-аргумент (см. docs/protocol/log_format.md §3.1) в c->args. */
static void arg_tlv(vci_call *c, uint16_t tag, const char *name,
                    const void *value, size_t value_len)
{
    size_t name_len = name ? strlen(name) : 0;
    size_t need;
    uint8_t *p;
    if (name_len > 255) name_len = 255;
    need = 2 + 1 + name_len + 4 + value_len;
    if (c->args_len + need > sizeof(c->args)) return; /* бюджет исчерпан, тихо пропускаем */
    p = c->args + c->args_len;
    vci_put_u16(p, tag); p += 2;
    *p++ = (uint8_t)name_len;
    if (name_len) memcpy(p, name, name_len);
    p += name_len;
    vci_put_u32(p, (uint32_t)value_len); p += 4;
    if (value_len && value) memcpy(p, value, value_len);
    c->args_len += need;
    c->arg_count++;
}

static void text_kv_prefix(vci_call *c, const char *name)
{
    if (c->arg_count > 1) call_text_append(c, ", ");
    call_text_append(c, "%s=", name);
}

void vci_call_begin(vci_trace *tr, vci_call *c, uint32_t api_id)
{
    memset(c, 0, sizeof(*c));
    c->tr = tr;
    c->api_id = api_id;
    c->thread_id = vci_thread_id();
    c->t_enter_ns = vci_mono_ns();
    if (tr) {
        vci_mutex_lock(tr->mutex);
        c->call_seq = tr->next_call_seq++;
        vci_mutex_unlock(tr->mutex);
    }
    call_text_append(c, "%s(", vci_sym_api(api_id));
}

void vci_call_arg_u32(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "%u", (unsigned)v);
    arg_tlv(c, VCI_ARG_U32, name, b, 4);
}

void vci_call_arg_hex32(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "0x%08X", (unsigned)v);
    arg_tlv(c, VCI_ARG_HEX32, name, b, 4);
}

void vci_call_arg_ptr(vci_call *c, const char *name, const void *p)
{
    uint8_t b[8];
    uint64_t v = (uint64_t)(uintptr_t)p;
    vci_put_u64(b, v);
    text_kv_prefix(c, name);
    if (!p) call_text_append(c, "NULL");
    else call_text_append(c, "0x%llX", (unsigned long long)v);
    arg_tlv(c, VCI_ARG_PTR, name, b, 8);
}

void vci_call_arg_str(vci_call *c, const char *name, const char *s)
{
    size_t n = s ? strlen(s) : 0;
    text_kv_prefix(c, name);
    call_text_append(c, "\"%s\"", s ? s : "");
    arg_tlv(c, VCI_ARG_STR, name, s, n);
}

void vci_call_arg_bytes(vci_call *c, const char *name, const uint8_t *d, size_t n)
{
    char hex[256];
    text_kv_prefix(c, name);
    call_text_append(c, "[%u] %s", (unsigned)n, vci_hex_line(d, n, 32, hex, sizeof(hex)));
    arg_tlv(c, VCI_ARG_BYTES, name, d, n);
}

void vci_call_arg_protocol(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "%s", vci_sym_protocol(v));
    arg_tlv(c, VCI_ARG_PROTOCOL, name, b, 4);
}

void vci_call_arg_error(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "%s", vci_sym_error(v));
    arg_tlv(c, VCI_ARG_ERROR, name, b, 4);
}

void vci_call_arg_ioctl(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "%s", vci_sym_ioctl(v));
    arg_tlv(c, VCI_ARG_IOCTL, name, b, 4);
}

void vci_call_arg_filter_type(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "%s", vci_sym_filter_type(v));
    arg_tlv(c, VCI_ARG_FILTER_TYPE, name, b, 4);
}

void vci_call_arg_connect_flags(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    char buf[192];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "%s", vci_sym_connect_flags(v, buf, sizeof(buf)));
    arg_tlv(c, VCI_ARG_CONNECT_FLAGS, name, b, 4);
}

void vci_call_arg_voltage(vci_call *c, const char *name, uint32_t v)
{
    uint8_t b[4];
    char buf[64];
    vci_put_u32(b, v);
    text_kv_prefix(c, name);
    call_text_append(c, "%s", vci_sym_voltage(v, buf, sizeof(buf)));
    arg_tlv(c, VCI_ARG_VOLTAGE, name, b, 4);
}

void vci_call_arg_timeout(vci_call *c, const char *name, uint32_t ms)
{
    uint8_t b[4];
    vci_put_u32(b, ms);
    text_kv_prefix(c, name);
    call_text_append(c, "%ums", (unsigned)ms);
    arg_tlv(c, VCI_ARG_TIMEOUT, name, b, 4);
}

void vci_call_arg_num_msgs(vci_call *c, const char *name, uint32_t n)
{
    uint8_t b[4];
    vci_put_u32(b, n);
    text_kv_prefix(c, name);
    call_text_append(c, "%u", (unsigned)n);
    arg_tlv(c, VCI_ARG_NUM_MSGS, name, b, 4);
}

/* Сериализует одно wire-сообщение во временный буфер (см. vci_link_v1.md §3). */
static size_t serialize_one_msg(uint8_t *out, size_t out_size, const PASSTHRU_MSG *m)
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

static void format_msg_text(vci_call *c, const PASSTHRU_MSG *m)
{
    char hex[160];
    char rxb[128];
    char txb[128];
    call_text_append(c, "{proto=%s rx=%s tx=%s data[%u]=%s}",
                     vci_sym_protocol(m->ProtocolID),
                     vci_sym_rx_status(m->RxStatus, rxb, sizeof(rxb)),
                     vci_sym_tx_flags(m->TxFlags, txb, sizeof(txb)),
                     (unsigned)m->DataSize,
                     vci_hex_line(m->Data, m->DataSize, 24, hex, sizeof(hex)));
}

void vci_call_arg_msg(vci_call *c, const char *name, const PASSTHRU_MSG *m)
{
    uint8_t buf[VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
    size_t n = 0;
    text_kv_prefix(c, name);
    if (m) {
        format_msg_text(c, m);
        n = serialize_one_msg(buf, sizeof(buf), m);
    } else {
        call_text_append(c, "NULL");
    }
    arg_tlv(c, VCI_ARG_MSG, name, m ? buf : NULL, n);
}

void vci_call_arg_msg_array(vci_call *c, const char *name,
                            const PASSTHRU_MSG *m, uint32_t count)
{
    uint8_t tmp[8192];
    size_t pos = 4;
    uint32_t i;
    text_kv_prefix(c, name);
    call_text_append(c, "[%u]", (unsigned)count);
    vci_put_u32(tmp, count);
    for (i = 0; i < count && m; i++) {
        size_t n = serialize_one_msg(tmp + pos, sizeof(tmp) - pos, &m[i]);
        if (n == 0) break;
        pos += n;
        if (i < 4) { call_text_append(c, " "); format_msg_text(c, &m[i]); }
    }
    if (count > 4) call_text_append(c, " ...(+%u)", (unsigned)(count - 4));
    arg_tlv(c, VCI_ARG_MSG_ARRAY, name, tmp, pos);
}

void vci_call_arg_sconfig_list(vci_call *c, const char *name, const SCONFIG_LIST *l)
{
    uint8_t tmp[4096];
    size_t pos = 4;
    uint32_t i, n;
    text_kv_prefix(c, name);
    n = l ? l->NumOfParams : 0;
    vci_put_u32(tmp, n);
    call_text_append(c, "{");
    for (i = 0; i < n && l->ConfigPtr; i++) {
        if (pos + 8 > sizeof(tmp)) break;
        vci_put_u32(tmp + pos, l->ConfigPtr[i].Parameter); pos += 4;
        vci_put_u32(tmp + pos, l->ConfigPtr[i].Value); pos += 4;
        if (i) call_text_append(c, ", ");
        call_text_append(c, "%s=%u", vci_sym_config_param(l->ConfigPtr[i].Parameter),
                         (unsigned)l->ConfigPtr[i].Value);
    }
    call_text_append(c, "}");
    arg_tlv(c, VCI_ARG_SCONFIG_LIST, name, tmp, pos);
}

void vci_call_arg_sbyte_array(vci_call *c, const char *name, const SBYTE_ARRAY *a)
{
    uint8_t tmp[4096];
    size_t pos = 4;
    uint32_t n = a ? a->NumOfBytes : 0;
    char hex[160];
    if (n > sizeof(tmp) - 4) n = (uint32_t)(sizeof(tmp) - 4);
    vci_put_u32(tmp, n);
    if (n && a->BytePtr) memcpy(tmp + 4, a->BytePtr, n);
    pos += n;
    text_kv_prefix(c, name);
    call_text_append(c, "[%u] %s", (unsigned)n,
                     vci_hex_line(a ? a->BytePtr : NULL, n, 32, hex, sizeof(hex)));
    arg_tlv(c, VCI_ARG_SBYTE_ARRAY, name, tmp, pos);
}

/* ------------------------------------------------------------------ */
/* ENTER / EXIT                                                        */
/* ------------------------------------------------------------------ */

void vci_call_in(vci_call *c)
{
    call_text_append(c, ")");
    c->text_in_len = c->text_len;

    if (c->tr && c->tr->bin_on) {
        uint8_t body[8192 + 32];
        size_t pos = 0;
        vci_put_u32(body + pos, c->api_id); pos += 4;
        vci_put_u32(body + pos, c->thread_id); pos += 4;
        vci_put_u32(body + pos, c->call_seq); pos += 4;
        vci_put_u16(body + pos, c->arg_count); pos += 2;
        vci_put_u16(body + pos, 0); pos += 2;
        if (pos + c->args_len <= sizeof(body)) {
            memcpy(body + pos, c->args, c->args_len);
            pos += c->args_len;
        }
        vci_mutex_lock(c->tr->mutex);
        bin_write_record(c->tr, c->tr->bin_f, VCI_REC_API_ENTER, body, pos);
        vci_mutex_unlock(c->tr->mutex);
    }

    c->entered = 1;
    c->arg_count = 0;
    c->args_len = 0;
}

uint32_t vci_call_end(vci_call *c, uint32_t rc)
{
    uint64_t t_exit_ns = vci_mono_ns();
    uint64_t duration_ns = (t_exit_ns >= c->t_enter_ns) ? (t_exit_ns - c->t_enter_ns) : 0;

    if (!c->entered) {
        /* Разработчик забыл вызвать vci_call_in(): закрываем список входных
         * аргументов сами, чтобы бинарный лог не оказался пустым. */
        vci_call_in(c);
    }

    if (c->tr && c->tr->bin_on) {
        uint8_t body[8192 + 32];
        size_t pos = 0;
        vci_put_u32(body + pos, c->api_id); pos += 4;
        vci_put_u32(body + pos, c->thread_id); pos += 4;
        vci_put_u32(body + pos, c->call_seq); pos += 4;
        vci_put_u32(body + pos, rc); pos += 4;
        vci_put_u64(body + pos, duration_ns); pos += 8;
        vci_put_u16(body + pos, c->arg_count); pos += 2;
        vci_put_u16(body + pos, 0); pos += 2;
        if (pos + c->args_len <= sizeof(body)) {
            memcpy(body + pos, c->args, c->args_len);
            pos += c->args_len;
        }
        vci_mutex_lock(c->tr->mutex);
        bin_write_record(c->tr, c->tr->bin_f, VCI_REC_API_EXIT, body, pos);
        vci_mutex_unlock(c->tr->mutex);
    }

    if (c->tr && c->tr->text_on) {
        vci_mutex_lock(c->tr->mutex);
        text_write_prefix(c->tr, VCI_LOG_TRACE, c->thread_id);
        fwrite(c->text, 1, c->text_in_len, c->tr->text_f);
        fprintf(c->tr->text_f, " => %s", vci_sym_error(rc));
        if (c->text_len > c->text_in_len) {
            fprintf(c->tr->text_f, " ");
            fwrite(c->text + c->text_in_len, 1, c->text_len - c->text_in_len, c->tr->text_f);
        }
        fprintf(c->tr->text_f, "  (duration=%.3f ms)\n", (double)duration_ns / 1.0e6);
        fflush(c->tr->text_f);
        vci_mutex_unlock(c->tr->mutex);
    }

    return rc;
}

/* ------------------------------------------------------------------ */
/* Прочие записи                                                       */
/* ------------------------------------------------------------------ */

void vci_trace_textf(vci_trace *tr, vci_log_level lvl, const char *fmt, ...)
{
    char buf[VCI_TRACE_TEXT_MAX];
    int n;
    va_list ap;
    if (!tr) return;
    if ((int)lvl > (int)tr->level || lvl == VCI_LOG_OFF) return;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof(buf)) n = (int)sizeof(buf) - 1;

    vci_mutex_lock(tr->mutex);
    if (tr->text_on) {
        text_write_prefix(tr, lvl, vci_thread_id());
        fwrite(buf, 1, (size_t)n, tr->text_f);
        fputc('\n', tr->text_f);
        fflush(tr->text_f);
    }
    if (tr->bin_on) {
        uint8_t body[8 + VCI_TRACE_TEXT_MAX];
        vci_put_u32(body, (uint32_t)lvl);
        vci_put_u32(body + 4, (uint32_t)n);
        memcpy(body + 8, buf, (size_t)n);
        bin_write_record(tr, tr->bin_f, VCI_REC_TEXT, body, 8 + (size_t)n);
    }
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_link_frame(vci_trace *tr, int is_tx, const uint8_t *frame, size_t len)
{
    if (!tr || !tr->bin_on || !tr->raw_frames) return;
    vci_mutex_lock(tr->mutex);
    bin_write_record(tr, tr->bin_f, is_tx ? VCI_REC_LINK_TX : VCI_REC_LINK_RX, frame, len);
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_bus_msg(vci_trace *tr, int is_tx, uint32_t channel_id, const vci_wire_msg *m)
{
    uint8_t body[8 + VCI_MSG_HDR_SIZE + J2534_MAX_MSG_DATA];
    size_t pos = 4;
    size_t n;
    if (!tr || !tr->bin_on) return;
    vci_put_u32(body, channel_id);
    n = vci_msg_serialize(body + pos, sizeof(body) - pos, m);
    pos += n;
    vci_mutex_lock(tr->mutex);
    bin_write_record(tr, tr->bin_f, is_tx ? VCI_REC_MSG_TX : VCI_REC_MSG_RX, body, pos);
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_time_sync(vci_trace *tr, uint64_t host_t0_us, uint64_t dev_rx_us,
                         uint64_t dev_tx_us, uint64_t host_t3_us,
                         int64_t offset_us, uint64_t rtt_us)
{
    uint8_t body[48];
    if (!tr) return;
    vci_put_u64(body + 0, host_t0_us);
    vci_put_u64(body + 8, dev_rx_us);
    vci_put_u64(body + 16, dev_tx_us);
    vci_put_u64(body + 24, host_t3_us);
    vci_put_u64(body + 32, (uint64_t)offset_us);
    vci_put_u64(body + 40, rtt_us);
    vci_mutex_lock(tr->mutex);
    if (tr->bin_on) bin_write_record(tr, tr->bin_f, VCI_REC_TIME_SYNC, body, sizeof(body));
    if (tr->text_on) {
        text_write_prefix(tr, VCI_LOG_DEBUG, vci_thread_id());
        fprintf(tr->text_f, "TIME_SYNC offset=%lld us rtt=%llu us\n",
               (long long)offset_us, (unsigned long long)rtt_us);
        fflush(tr->text_f);
    }
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_config(vci_trace *tr, uint32_t channel_id, uint32_t ioctl_id,
                      const SCONFIG *params, uint32_t count)
{
    uint8_t body[4096];
    size_t pos = 12;
    uint32_t i;
    if (!tr || !tr->bin_on) return;
    vci_put_u32(body + 0, channel_id);
    vci_put_u32(body + 4, ioctl_id);
    vci_put_u32(body + 8, count);
    for (i = 0; i < count && params; i++) {
        if (pos + 8 > sizeof(body)) break;
        vci_put_u32(body + pos, params[i].Parameter); pos += 4;
        vci_put_u32(body + pos, params[i].Value); pos += 4;
    }
    vci_mutex_lock(tr->mutex);
    bin_write_record(tr, tr->bin_f, VCI_REC_CONFIG, body, pos);
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_vbatt(vci_trace *tr, uint32_t device_id, uint32_t millivolts)
{
    uint8_t body[8];
    if (!tr || !tr->bin_on) return;
    vci_put_u32(body + 0, device_id);
    vci_put_u32(body + 4, millivolts);
    vci_mutex_lock(tr->mutex);
    bin_write_record(tr, tr->bin_f, VCI_REC_VBATT, body, sizeof(body));
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_error(vci_trace *tr, uint32_t code, const char *text)
{
    size_t n = text ? strlen(text) : 0;
    uint8_t body[8 + 512];
    if (!tr) return;
    if (n > 512) n = 512;
    vci_put_u32(body + 0, code);
    vci_put_u32(body + 4, (uint32_t)n);
    if (n) memcpy(body + 8, text, n);
    vci_mutex_lock(tr->mutex);
    if (tr->bin_on) bin_write_record(tr, tr->bin_f, VCI_REC_ERROR, body, 8 + n);
    if (tr->text_on) {
        text_write_prefix(tr, VCI_LOG_ERROR, vci_thread_id());
        fprintf(tr->text_f, "ERROR %s: %s\n", vci_sym_error(code), text ? text : "");
        fflush(tr->text_f);
    }
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_analyzer(vci_trace *tr, uint32_t channel_id, const uint8_t *tlv, size_t n)
{
    uint8_t body[8 + 4096];
    size_t pos = 8;
    if (!tr || !tr->bin_on) return;
    if (n > 4096) n = 4096;
    vci_put_u32(body + 0, channel_id);
    vci_put_u32(body + 4, (uint32_t)n);
    if (n && tlv) memcpy(body + pos, tlv, n);
    pos += n;
    vci_mutex_lock(tr->mutex);
    bin_write_record(tr, tr->bin_f, VCI_REC_ANALYZER, body, pos);
    vci_mutex_unlock(tr->mutex);
}

void vci_trace_device_records(vci_trace *tr, const uint8_t *data, size_t len)
{
    if (!tr || !tr->dev_on || !data || len == 0) return;
    vci_mutex_lock(tr->mutex);
    fwrite(data, 1, len, tr->dev_f);
    fflush(tr->dev_f);
    vci_mutex_unlock(tr->mutex);
}
