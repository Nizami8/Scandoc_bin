/*
 * vci_config.c -- разбор vci.ini и переменных среды.
 * Минимальный ini: секции [name], строки key=value, комментарии ; и #.
 */
#include "vci_config.h"
#include "vci_platform.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void str_copy(char *dst, size_t dst_size, const char *src)
{
    size_t n;
    if (!dst || dst_size == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    n = strlen(src);
    if (n >= dst_size) n = dst_size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void str_trim(char *s)
{
    size_t len, start = 0;
    if (!s) return;
    len = strlen(s);
    while (len > 0 && (unsigned char)s[len - 1] <= ' ') s[--len] = '\0';
    while (s[start] && (unsigned char)s[start] <= ' ') start++;
    if (start) memmove(s, s + start, strlen(s + start) + 1);
}

static int str_ieq(const char *a, const char *b)
{
    if (!a || !b) return 0;
    for (; *a && *b; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    }
    return *a == '\0' && *b == '\0';
}

static int parse_bool(const char *v, int def)
{
    if (!v || !*v) return def;
    if (str_ieq(v, "1") || str_ieq(v, "yes") || str_ieq(v, "true") || str_ieq(v, "on")) return 1;
    if (str_ieq(v, "0") || str_ieq(v, "no") || str_ieq(v, "false") || str_ieq(v, "off")) return 0;
    return def;
}

static vci_log_level parse_level(const char *v, vci_log_level def)
{
    if (!v || !*v) return def;
    if (str_ieq(v, "off"))   return VCI_LOG_OFF;
    if (str_ieq(v, "error")) return VCI_LOG_ERROR;
    if (str_ieq(v, "info"))  return VCI_LOG_INFO;
    if (str_ieq(v, "debug")) return VCI_LOG_DEBUG;
    if (str_ieq(v, "trace")) return VCI_LOG_TRACE;
    return def;
}

const char *vci_log_level_name(vci_log_level lvl)
{
    switch (lvl) {
    case VCI_LOG_OFF:   return "off";
    case VCI_LOG_ERROR: return "error";
    case VCI_LOG_INFO:  return "info";
    case VCI_LOG_DEBUG: return "debug";
    case VCI_LOG_TRACE: return "trace";
    default:            return "?";
    }
}

/* "host:port" -> transport TCP */
static void set_tcp_spec(vci_config *cfg, const char *spec)
{
    const char *colon;
    if (!spec || !*spec) return;
    colon = strrchr(spec, ':');
    cfg->transport.kind = VCI_TRANSPORT_TCP;
    if (colon) {
        size_t hlen = (size_t)(colon - spec);
        if (hlen >= sizeof(cfg->transport.host)) hlen = sizeof(cfg->transport.host) - 1;
        memcpy(cfg->transport.host, spec, hlen);
        cfg->transport.host[hlen] = '\0';
        cfg->transport.tcp_port = (uint16_t)strtoul(colon + 1, NULL, 10);
    } else {
        str_copy(cfg->transport.host, sizeof(cfg->transport.host), spec);
        if (cfg->transport.tcp_port == 0) cfg->transport.tcp_port = 35000;
    }
}

void vci_config_apply_kv(vci_config *cfg, const char *section,
                         const char *key, const char *value)
{
    if (!cfg || !key) return;

    if (str_ieq(section, "transport")) {
        if (str_ieq(key, "type")) {
            if (str_ieq(value, "serial")) cfg->transport.kind = VCI_TRANSPORT_SERIAL;
            else if (str_ieq(value, "tcp")) cfg->transport.kind = VCI_TRANSPORT_TCP;
        } else if (str_ieq(key, "port")) {
            str_copy(cfg->transport.port, sizeof(cfg->transport.port), value);
        } else if (str_ieq(key, "baud")) {
            cfg->transport.baud = (uint32_t)strtoul(value, NULL, 10);
        } else if (str_ieq(key, "host")) {
            str_copy(cfg->transport.host, sizeof(cfg->transport.host), value);
        } else if (str_ieq(key, "tcp_port")) {
            cfg->transport.tcp_port = (uint16_t)strtoul(value, NULL, 10);
        } else if (str_ieq(key, "timeout_ms")) {
            cfg->rpc_timeout_ms = (uint32_t)strtoul(value, NULL, 10);
        } else if (str_ieq(key, "open_retries")) {
            cfg->open_retries = (uint32_t)strtoul(value, NULL, 10);
        }
        return;
    }

    if (str_ieq(section, "log")) {
        if (str_ieq(key, "enable"))          cfg->log_enable = parse_bool(value, cfg->log_enable);
        else if (str_ieq(key, "text"))       cfg->log_text = parse_bool(value, cfg->log_text);
        else if (str_ieq(key, "binary"))     cfg->log_binary = parse_bool(value, cfg->log_binary);
        else if (str_ieq(key, "device"))     cfg->log_device = parse_bool(value, cfg->log_device);
        else if (str_ieq(key, "raw_frames")) cfg->log_raw_frames = parse_bool(value, cfg->log_raw_frames);
        else if (str_ieq(key, "level"))      cfg->log_level = parse_level(value, cfg->log_level);
        else if (str_ieq(key, "dir"))        str_copy(cfg->log_dir, sizeof(cfg->log_dir), value);
        else if (str_ieq(key, "prefix"))     str_copy(cfg->log_prefix, sizeof(cfg->log_prefix), value);
        return;
    }

    if (str_ieq(section, "device")) {
        if (str_ieq(key, "name")) str_copy(cfg->device_name, sizeof(cfg->device_name), value);
        return;
    }

    if (str_ieq(section, "shim")) {
        if (str_ieq(key, "vendor_dll")) str_copy(cfg->vendor_dll, sizeof(cfg->vendor_dll), value);
        return;
    }
}

static int load_ini_file(vci_config *cfg, const char *path)
{
    FILE *f;
    char line[1024];
    char section[64];

    f = fopen(path, "rb");
    if (!f) return -1;
    section[0] = '\0';
    while (fgets(line, sizeof(line), f)) {
        char *eq;
        str_trim(line);
        if (line[0] == '\0' || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            char *close = strchr(line, ']');
            if (close) {
                *close = '\0';
                str_copy(section, sizeof(section), line + 1);
                str_trim(section);
            }
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        str_trim(line);
        str_trim(eq + 1);
        vci_config_apply_kv(cfg, section, line, eq + 1);
    }
    fclose(f);
    str_copy(cfg->ini_path, sizeof(cfg->ini_path), path);
    return 0;
}

static const char *env_or_null(const char *name)
{
    const char *v = getenv(name);
    return (v && *v) ? v : NULL;
}

void vci_config_load(vci_config *cfg)
{
    const char *env;
    char dir[512];
    char path[600];

    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));

    /* --- значения по умолчанию --- */
    cfg->transport.kind = VCI_TRANSPORT_SERIAL;
#if defined(_WIN32)
    str_copy(cfg->transport.port, sizeof(cfg->transport.port), "COM3");
#else
    str_copy(cfg->transport.port, sizeof(cfg->transport.port), "/dev/ttyACM0");
#endif
    cfg->transport.baud = 921600;
    str_copy(cfg->transport.host, sizeof(cfg->transport.host), "192.168.4.1");
    cfg->transport.tcp_port = 35000;
    cfg->rpc_timeout_ms = 2000;
    cfg->open_retries = 2;
    cfg->log_enable = 1;
    cfg->log_text = 1;
    cfg->log_binary = 1;
    cfg->log_device = 1;
    cfg->log_raw_frames = 1;
    cfg->log_level = VCI_LOG_TRACE;
    str_copy(cfg->log_prefix, sizeof(cfg->log_prefix), "vci");
    str_copy(cfg->device_name, sizeof(cfg->device_name), "VCI STM32F105");
#if defined(_WIN32)
    {
        const char *pd = env_or_null("PROGRAMDATA");
        if (pd) snprintf(cfg->log_dir, sizeof(cfg->log_dir), "%s\\VCI\\logs", pd);
        else str_copy(cfg->log_dir, sizeof(cfg->log_dir), "C:\\VCI\\logs");
    }
#else
    {
        const char *home = env_or_null("HOME");
        if (home) snprintf(cfg->log_dir, sizeof(cfg->log_dir), "%s/.local/share/vci/logs", home);
        else str_copy(cfg->log_dir, sizeof(cfg->log_dir), "/tmp/vci-logs");
    }
#endif

    /* --- ini --- */
    env = env_or_null("VCI_INI");
    if (env && load_ini_file(cfg, env) == 0) {
        /* прочитано */
    } else if (vci_module_dir(dir, sizeof(dir)) == 0 &&
               (snprintf(path, sizeof(path), "%s%svci.ini", dir,
#if defined(_WIN32)
                         "\\"
#else
                         "/"
#endif
                         ), load_ini_file(cfg, path) == 0)) {
        /* прочитано рядом с библиотекой */
    } else if (load_ini_file(cfg, "vci.ini") == 0) {
        /* прочитано из текущего каталога */
    } else {
#if defined(_WIN32)
        const char *pd = env_or_null("PROGRAMDATA");
        if (pd) {
            snprintf(path, sizeof(path), "%s\\VCI\\vci.ini", pd);
            load_ini_file(cfg, path);
        }
#else
        const char *home = env_or_null("HOME");
        if (home) {
            snprintf(path, sizeof(path), "%s/.config/vci/vci.ini", home);
            load_ini_file(cfg, path);
        }
#endif
    }

    /* --- переменные среды (высший приоритет) --- */
    env = env_or_null("VCI_PORT");
    if (env) {
        cfg->transport.kind = VCI_TRANSPORT_SERIAL;
        str_copy(cfg->transport.port, sizeof(cfg->transport.port), env);
    }
    env = env_or_null("VCI_BAUD");
    if (env) cfg->transport.baud = (uint32_t)strtoul(env, NULL, 10);

    env = env_or_null("VCI_TCP");
    if (env) set_tcp_spec(cfg, env);

    env = env_or_null("VCI_LOG");
    if (env) {
        if (str_ieq(env, "0") || str_ieq(env, "off") || str_ieq(env, "no")) {
            cfg->log_enable = 0;
        } else if (str_ieq(env, "1") || str_ieq(env, "on") || str_ieq(env, "yes")) {
            cfg->log_enable = 1;
        } else {
            cfg->log_enable = 1;
            str_copy(cfg->log_dir, sizeof(cfg->log_dir), env);
        }
    }
    env = env_or_null("VCI_LOG_LEVEL");
    if (env) cfg->log_level = parse_level(env, cfg->log_level);

    env = env_or_null("VCI_LOG_PREFIX");
    if (env) str_copy(cfg->log_prefix, sizeof(cfg->log_prefix), env);

    env = env_or_null("VCI_VENDOR_DLL");
    if (env) str_copy(cfg->vendor_dll, sizeof(cfg->vendor_dll), env);

    env = env_or_null("VCI_TIMEOUT_MS");
    if (env) cfg->rpc_timeout_ms = (uint32_t)strtoul(env, NULL, 10);

    if (cfg->rpc_timeout_ms == 0) cfg->rpc_timeout_ms = 2000;
}
