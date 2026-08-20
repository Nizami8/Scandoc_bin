#ifndef VCI_TASKS_APP_H
#define VCI_TASKS_APP_H

#include "core/vci_link.h"
#include "diag/analyzer.h"
#include "diag/vbatt.h"
#include "diag/watchdog.h"
#include "log/logger.h"
#include "os/os.h"
#include "proto/channel.h"
#include "storage/flash_log_ring.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VCI_FIRMWARE_VERSION "1.0.0-dev"

/* Кадр VCI-Link для межзадачных очередей (payload копируется целиком). */
typedef struct {
    uint8_t flags;
    uint16_t seq;
    uint8_t msg_type;
    uint16_t payload_len;
    uint8_t payload[VCI_LINK_MAX_PAYLOAD];
} vci_link_msg_t;

typedef struct {
    bool device_open;
    uint32_t device_id;
    uint16_t event_seq;

    vci_link_decoder_t usb_decoder;
    vci_channel_t channels[VCI_MAX_CHANNELS];

    logger_t logger;
    watchdog_ctx_t watchdog;
    vbatt_ctx_t vbatt;
    analyzer_channel_t analyzer[VCI_MAX_CHANNELS];

    os_queue_t *q_usb_to_proto;
    os_queue_t *q_proto_to_usb;

    os_mutex_t *logger_mutex;

    int wd_usb;
    int wd_protocol;
    int wd_logger;
    int wd_analyzer;
    int wd_supervisor;

    vci_time_us_t boot_time_us;
    bool log_usb_sink;

    /* Сток лога в SPI NOR MX25L3233F (см. storage/flash_log_ring.h,
     * bsp/board_sigma_v2_s204.h). flash_sink_ready становится true в main()
     * только после успешной проверки JEDEC ID чипа — если flash не
     * отвечает (не распаяна/не подтверждена распиновка), сток остаётся
     * выключенным, а не пишет в никуда молча. */
    flash_log_ring_t flash_log;
    bool flash_sink_ready;
} vci_app_t;

vci_app_t *vci_app(void);

void vci_app_init(vci_app_t *app);

#ifdef __cplusplus
}
#endif

#endif /* VCI_TASKS_APP_H */
