/*
 * vci_config.h -- конфигурация без реестра: файл vci.ini + переменные среды.
 *
 * Порядок поиска vci.ini (первый найденный побеждает):
 *   1) $VCI_INI (полный путь к файлу);
 *   2) каталог, где лежит сама DLL/SO;
 *   3) текущий рабочий каталог;
 *   4) Windows: %PROGRAMDATA%\VCI\vci.ini; POSIX: ~/.config/vci/vci.ini.
 *
 * Переменные среды переопределяют значения из файла:
 *   VCI_PORT        -- имя последовательного порта (COM5, /dev/ttyACM0)
 *   VCI_BAUD        -- скорость последовательного порта
 *   VCI_TCP         -- "host:port", включает TCP-транспорт
 *   VCI_LOG         -- "0"/"1", либо каталог, либо путь к файлу-префиксу
 *   VCI_LOG_LEVEL   -- off|error|info|debug|trace
 *   VCI_VENDOR_DLL  -- путь к настоящей вендорской J2534 DLL (для shim)
 *   VCI_INI         -- путь к ini-файлу
 */
#ifndef VCI_CONFIG_H
#define VCI_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include "vci_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    VCI_LOG_OFF   = 0,
    VCI_LOG_ERROR = 1,
    VCI_LOG_INFO  = 2,
    VCI_LOG_DEBUG = 3,
    VCI_LOG_TRACE = 4
} vci_log_level;

typedef struct {
    vci_transport_cfg transport;

    uint32_t rpc_timeout_ms;      /* таймаут ожидания ответа устройства  */
    uint32_t open_retries;        /* попыток при открытии транспорта     */

    int           log_enable;
    int           log_text;       /* писать человекочитаемый .log        */
    int           log_binary;     /* писать бинарный .vlog               */
    int           log_device;     /* писать полученные от устройства     */
                                  /* записи лога в отдельный .dev.vlog   */
    int           log_raw_frames; /* писать сырые кадры VCI-Link         */
    vci_log_level log_level;
    char          log_dir[512];
    char          log_prefix[64];

    char device_name[128];        /* как называем устройство в ReadVersion */
    char vendor_dll[512];         /* для j2534shim                        */

    char ini_path[512];           /* откуда фактически прочитано (диагностика) */
} vci_config;

/* Заполняет cfg значениями по умолчанию, затем ini, затем env. */
void vci_config_load(vci_config *cfg);

/* Разбор одной строки "key=value" в секции section. Экспортировано
 * для юнит-тестов. */
void vci_config_apply_kv(vci_config *cfg, const char *section,
                         const char *key, const char *value);

const char *vci_log_level_name(vci_log_level lvl);

#ifdef __cplusplus
}
#endif

#endif /* VCI_CONFIG_H */
