/*
 * test_vci_config.c -- юнит-тесты разбора vci.ini (host/common/src/vci_config.c).
 */
#include "vci_config.h"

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

static void test_defaults(void)
{
    vci_config cfg;
    vci_config_load(&cfg);
    check(cfg.transport.kind == VCI_TRANSPORT_SERIAL, "serial по умолчанию");
    check(cfg.transport.baud == 921600, "baud по умолчанию");
    check(cfg.rpc_timeout_ms == 2000, "rpc_timeout_ms по умолчанию");
    check(cfg.log_enable == 1, "log_enable по умолчанию");
}

static void test_apply_kv(void)
{
    vci_config cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.transport.baud = 115200;
    cfg.rpc_timeout_ms = 1000;

    vci_config_apply_kv(&cfg, "transport", "type", "tcp");
    check(cfg.transport.kind == VCI_TRANSPORT_TCP, "type=tcp");

    vci_config_apply_kv(&cfg, "transport", "host", "127.0.0.1");
    vci_config_apply_kv(&cfg, "transport", "tcp_port", "35001");
    check(strcmp(cfg.transport.host, "127.0.0.1") == 0, "host");
    check(cfg.transport.tcp_port == 35001, "tcp_port");

    vci_config_apply_kv(&cfg, "transport", "timeout_ms", "5000");
    check(cfg.rpc_timeout_ms == 5000, "timeout_ms");

    vci_config_apply_kv(&cfg, "log", "enable", "0");
    vci_config_apply_kv(&cfg, "log", "level", "debug");
    check(cfg.log_enable == 0, "log enable off");
    check(cfg.log_level == VCI_LOG_DEBUG, "log level debug");

    vci_config_apply_kv(&cfg, "device", "name", "Test VCI");
    check(strcmp(cfg.device_name, "Test VCI") == 0, "device name");
}

int main(void)
{
    test_defaults();
    test_apply_kv();

    if (g_failures) {
        fprintf(stderr, "%d проверок провалено\n", g_failures);
        return 1;
    }
    printf("test_vci_config: OK\n");
    return 0;
}
