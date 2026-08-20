/*
 * isotp.h — транспортный уровень ISO 15765-2 (ISO-TP) поверх CAN.
 *
 * Реализовано:
 *  - одиночные кадры (SF), первый кадр (FF), последовательные (CF),
 *    кадр управления потоком (FC) с FS = CTS / WAIT / OVFLW;
 *  - нормальная и расширенная (1 байт адреса) адресация;
 *  - 11- и 29-битные идентификаторы CAN;
 *  - дополнение кадров до 8 байт (padding) с настраиваемым байтом;
 *  - соблюдение BS и STmin, полученных от ECU, и выдача собственных BS/STmin
 *    в FC при приёме;
 *  - ограничение числа FC.WAIT (WFT_MAX);
 *  - таймауты N_Bs (ожидание FC) и N_Cr (ожидание CF).
 *
 * Модуль не зависит от железа: кадры уходят через колбэк ops->send_frame,
 * время передаётся снаружи. Это позволяет прогонять полный набор сценариев
 * на хосте (tests/test_isotp.c) на симулированной шине.
 */
#ifndef VCI_PROTO_ISOTP_H
#define VCI_PROTO_ISOTP_H

#include "core/j2534_defs.h"
#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Максимальная длина сообщения ISO-TP. Классический ISO 15765-2 ограничен
 * 4095 байтами (12-битное поле длины в FF). Значение можно уменьшить
 * (-DVCI_ISOTP_MAX_LEN=...) ради экономии ОЗУ: два контекста по 4095 байт
 * на приём и передачу занимают ~16 КиБ из 64 КиБ STM32F105RCT6. */
#ifndef VCI_ISOTP_MAX_LEN
#define VCI_ISOTP_MAX_LEN 4095u
#endif

/* Коды PCI. */
#define ISOTP_PCI_SF 0x0u
#define ISOTP_PCI_FF 0x1u
#define ISOTP_PCI_CF 0x2u
#define ISOTP_PCI_FC 0x3u

/* FlowStatus в FC. */
#define ISOTP_FS_CTS 0x0u
#define ISOTP_FS_WAIT 0x1u
#define ISOTP_FS_OVFLW 0x2u

/* Таймауты по умолчанию (ISO 15765-2), микросекунды. */
#define ISOTP_DEFAULT_N_BS_US 1000000u /* ожидание FC после FF/блока */
#define ISOTP_DEFAULT_N_CR_US 1000000u /* ожидание очередного CF */
#define ISOTP_DEFAULT_N_AS_US 1000000u /* подтверждение передачи кадра */

typedef struct {
    uint32_t tx_id; /* CAN ID, которым передаём (из FlowControl-фильтра) */
    uint32_t rx_id; /* CAN ID, который принимаем (из pattern фильтра) */
    bool extended_can_id; /* 29-битные идентификаторы */
    bool extended_addr;   /* расширенная адресация ISO-TP */
    uint8_t addr_ext_tx;  /* байт адреса при передаче */
    uint8_t addr_ext_rx;  /* ожидаемый байт адреса при приёме */
    bool padding;         /* дополнять кадры до DLC=8 */
    uint8_t pad_byte;

    uint8_t bs;      /* BS, который мы объявляем в своём FC */
    uint8_t stmin;   /* STmin, который мы объявляем в своём FC */
    uint16_t wft_max; /* сколько FC.WAIT примем прежде чем сдаться; 0 = без лимита */

    uint32_t n_bs_us;
    uint32_t n_cr_us;
    uint32_t n_as_us;
} isotp_cfg_t;

typedef struct {
    /* Отправка одного CAN-кадра. Возвращает 0 при успехе. */
    int (*send_frame)(void *user, uint32_t id, bool ext_id, const uint8_t *data, uint8_t dlc);
    /* Полностью собранное входящее сообщение. */
    void (*on_rx_msg)(void *user, const uint8_t *data, uint32_t len, uint32_t rx_status);
    /* Индикация начала многокадрового приёма (J2534 RX_START_OF_MESSAGE). */
    void (*on_rx_start)(void *user, uint32_t total_len, uint32_t rx_status);
    /* Итог передачи: NOERROR либо код ошибки J2534. */
    void (*on_tx_done)(void *user, j2534_status_t status);
    void *user;
} isotp_ops_t;

typedef enum {
    ISOTP_TX_IDLE = 0,
    ISOTP_TX_WAIT_FC,   /* отправлен FF, ждём FC */
    ISOTP_TX_SENDING_CF, /* передаём блок CF */
} isotp_tx_state_t;

typedef enum {
    ISOTP_RX_IDLE = 0,
    ISOTP_RX_RECEIVING, /* принят FF, собираем CF */
} isotp_rx_state_t;

/* Наблюдаемые параметры канала — источник данных для анализатора. */
typedef struct {
    bool fc_seen;             /* приходил ли хоть один FC от ECU */
    uint8_t last_fc_bs;       /* BS из последнего FC */
    uint8_t last_fc_stmin;    /* STmin (сырое кодирование) из последнего FC */
    uint32_t last_fc_stmin_us; /* он же в микросекундах */
    uint32_t fc_wait_count;   /* сколько раз ECU просил подождать */
    uint32_t fc_overflow_count;
    uint32_t rx_msgs;
    uint32_t tx_msgs;
    uint32_t rx_frames;
    uint32_t tx_frames;
    uint32_t err_timeout_n_bs;
    uint32_t err_timeout_n_cr;
    uint32_t err_wrong_sn;
    uint32_t err_overflow;
    uint32_t err_padding;
} isotp_stats_t;

typedef struct {
    isotp_cfg_t cfg;
    isotp_ops_t ops;

    /* Передача */
    isotp_tx_state_t tx_state;
    uint8_t tx_buf[VCI_ISOTP_MAX_LEN];
    uint32_t tx_len;
    uint32_t tx_pos;
    uint8_t tx_sn;
    bool tx_block_limited;    /* ECU прислал BS != 0, значит блок ограничен */
    uint8_t tx_bs_remaining;  /* сколько CF осталось до следующего FC в блоке */
    uint32_t tx_stmin_us;     /* пауза между CF, назначенная ECU */
    vci_time_us_t tx_next_cf_at;
    vci_time_us_t tx_deadline; /* дедлайн N_Bs */
    uint16_t tx_wft_count;

    /* Приём */
    isotp_rx_state_t rx_state;
    uint8_t rx_buf[VCI_ISOTP_MAX_LEN];
    uint32_t rx_len;
    uint32_t rx_pos;
    uint8_t rx_sn;
    uint8_t rx_bs_counter; /* сколько CF принято в текущем блоке */
    vci_time_us_t rx_deadline; /* дедлайн N_Cr */
    uint32_t rx_status_flags;  /* накопленные флаги (29 бит, расш. адресация) */

    isotp_stats_t stats;
} isotp_ctx_t;

/* Заполняет конфигурацию значениями по умолчанию (11 бит, без padding,
 * BS=0, STmin=0, таймауты ISO). */
void isotp_cfg_defaults(isotp_cfg_t *cfg);

void isotp_init(isotp_ctx_t *ctx, const isotp_cfg_t *cfg, const isotp_ops_t *ops);

/* Сбрасывает обе машины состояний, не трогая конфигурацию и статистику. */
void isotp_reset(isotp_ctx_t *ctx);

/* Начинает передачу сообщения. Возвращает:
 *   NOERROR         — принято в работу (SF отправлен сразу, MF пойдёт по FC);
 *   ERR_BUFFER_FULL — предыдущая передача ещё не завершена;
 *   ERR_INVALID_MSG — длина 0 или больше VCI_ISOTP_MAX_LEN;
 *   ERR_FAILED      — драйвер CAN не принял кадр. */
j2534_status_t isotp_send(isotp_ctx_t *ctx, const uint8_t *data, uint32_t len,
                          vci_time_us_t now_us);

/* Скармливает входящий CAN-кадр. Возвращает true, если кадр относится к
 * этому контексту (совпал rx_id либо это FC на наш tx). */
bool isotp_on_can_frame(isotp_ctx_t *ctx, uint32_t id, bool ext_id, const uint8_t *data,
                        uint8_t dlc, vci_time_us_t now_us);

/* Периодический вызов: отправка очередных CF, отработка таймаутов. */
void isotp_poll(isotp_ctx_t *ctx, vci_time_us_t now_us);

/* true, если идёт передача или приём. */
bool isotp_busy(const isotp_ctx_t *ctx);

/* Декодирование STmin из FC в микросекунды по ISO 15765-2:
 *   0x00..0x7F -> 0..127 мс;
 *   0xF1..0xF9 -> 100..900 мкс;
 *   прочее     -> 127 мс (резерв трактуется как максимум). */
uint32_t isotp_stmin_to_us(uint8_t stmin);

/* Обратное преобразование для выдачи собственного STmin. */
uint8_t isotp_us_to_stmin(uint32_t us);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_ISOTP_H */
