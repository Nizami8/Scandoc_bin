/*
 * can_raw.h — аппаратно-независимая логика «сырого» CAN-канала.
 *
 * Модуль не знает о регистрах bxCAN: обмен с железом идёт через колбэки
 * can_raw_ops_t (реализация — bsp/bsp_can.c), поэтому конечный автомат
 * восстановления после bus-off, таблица битрейтов и учёт статистики
 * проверяются юнит-тестами на хосте (tests/test_can_raw.c) без STM32.
 *
 * Отвечает за:
 *  - таблицу стандартных битрейтов CAN (BRP/TS1/TS2/SJW) для тактовой
 *    частоты шины CAN (bxCAN) на STM32F105 Connectivity Line;
 *  - приём/передачу кадров с подсчётом статистики (для анализатора);
 *  - восстановление после bus-off по ISO 11898-1 (128×11 рецессивных бит
 *    на шине после ухода в bus-off, затем возврат в Error Active);
 *  - аппаратные фильтры приёма (маска/список ID) уровня bxCAN — это НЕ то
 *    же самое, что J2534-фильтры PASS/BLOCK/FLOW_CONTROL из proto/filters.h:
 *    здесь фильтруется, что физически принимает периферия, там — что видит
 *    хост;
 *  - определение битрейта шины сканированием (autobaud): последовательно
 *    пробуем табличные скорости и оцениваем, при какой не возникает ошибок
 *    кадра/битстаффинга.
 */
#ifndef VCI_PROTO_CAN_RAW_H
#define VCI_PROTO_CAN_RAW_H

#include "core/j2534_defs.h"
#include "core/vci_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Тактовая частота шины APB1, к которой подключены CAN1/CAN2 (bxCAN) на
 * STM32F105 при SYSCLK=72 МГц, AHB=72 МГц, APB1=36 МГц (макс. для APB1). */
#define CAN_RAW_PCLK_HZ 36000000u

/* Максимальное число программируемых фильтров банков (bxCAN делит 28 банков
 * между CAN1 и CAN2; по умолчанию 14/14, см. bsp_can.c). Здесь — предел на
 * уровне логики канала (мягкий список ID/масок, накладывается на банки). */
#define CAN_RAW_MAX_ID_FILTERS 14u

/* Записи таблицы битрейтов. Соответствуют классическим уставкам bxCAN при
 * 36 МГц APB1 и точке выборки ~87.5%. */
typedef struct {
    uint32_t baud;      /* бит/с */
    uint16_t brp;        /* Baud Rate Prescaler - 1, как пишется в регистр BTR.BRP */
    uint8_t ts1;         /* Time Segment 1 - 1 (BTR.TS1) */
    uint8_t ts2;         /* Time Segment 2 - 1 (BTR.TS2) */
    uint8_t sjw;          /* Sync Jump Width - 1 (BTR.SJW) */
} can_raw_baud_entry_t;

/* Таблица стандартных скоростей J2534/OBD-II при CAN_RAW_PCLK_HZ = 36 МГц.
 * Формула битового времени: bit_time = (1 + (TS1+1) + (TS2+1)) * (BRP+1) / PCLK.
 * Определена в can_raw.c. */
extern const can_raw_baud_entry_t can_raw_baud_table[];
extern const uint32_t can_raw_baud_table_len;

/* Ищет точную запись таблицы по битрейту. Возвращает NULL, если скорость
 * нестандартная — тогда вызывающий код должен вычислить BRP/TS1/TS2 сам
 * (см. can_raw_compute_timing). */
const can_raw_baud_entry_t *can_raw_baud_lookup(uint32_t baud);

/* Вычисляет BTR-уставки для произвольного битрейта (не из таблицы) при
 * заданной точке выборки (в сотых долях процента, напр. 8750 = 87.50%).
 * Возвращает false, если битрейт недостижим в допустимом диапазоне BRP. */
bool can_raw_compute_timing(uint32_t baud, uint16_t sample_point_pct100,
                            can_raw_baud_entry_t *out);

/* Подбирает ближайший табличный битрейт по измеренной длительности одного
 * бита (наносекунды) — используется анализатором и автоопределением. */
uint32_t can_raw_nearest_baud_from_bit_ns(uint32_t bit_ns);

/* --------------------------------------------------------------------------
 * Программные ID-фильтры (независимы от банков bxCAN, используются для
 * программной переконфигурации без реинициализации периферии).
 * ------------------------------------------------------------------------ */
typedef struct {
    bool used;
    uint32_t id;
    uint32_t mask; /* 0 = сравнивать все биты id (list mode), иначе mask mode */
    bool extended;
} can_raw_id_filter_t;

typedef struct {
    can_raw_id_filter_t items[CAN_RAW_MAX_ID_FILTERS];
    uint32_t count;
} can_raw_filter_bank_t;

void can_raw_filter_bank_init(can_raw_filter_bank_t *bank);
bool can_raw_filter_bank_add(can_raw_filter_bank_t *bank, uint32_t id, uint32_t mask,
                             bool extended);
void can_raw_filter_bank_clear(can_raw_filter_bank_t *bank);

/* true, если хотя бы один фильтр банка пропускает данный кадр. Пустой банк
 * (count == 0) пропускает всё — так работает bxCAN, если банки не заведены. */
bool can_raw_filter_bank_match(const can_raw_filter_bank_t *bank, uint32_t id, bool extended);

/* --------------------------------------------------------------------------
 * Состояния контроллера (зеркалируют ESR.BOFF/EWGF/EPVF регистра bxCAN).
 * ------------------------------------------------------------------------ */
typedef enum {
    CAN_RAW_STATE_ERROR_ACTIVE = 0,
    CAN_RAW_STATE_ERROR_WARNING,
    CAN_RAW_STATE_ERROR_PASSIVE,
    CAN_RAW_STATE_BUS_OFF,
    CAN_RAW_STATE_BUS_OFF_RECOVERING,
} can_raw_bus_state_t;

typedef struct {
    /* Аппаратные операции — реализуются bsp_can.c. */
    int (*hw_init)(void *user, const can_raw_baud_entry_t *timing, bool loopback);
    int (*hw_transmit)(void *user, uint32_t id, bool extended, bool rtr, const uint8_t *data,
                       uint8_t dlc);
    /* Перечитать аппаратный флаг bus-off/error-passive (для poll-модели). */
    can_raw_bus_state_t (*hw_get_state)(void *user);
    /* Программирование банков приёма (можно оставить NULL — тогда фильтрация
     * выполняется только программно can_raw_filter_bank_match). */
    void (*hw_set_filters)(void *user, const can_raw_filter_bank_t *bank);
    void *user;
} can_raw_ops_t;

typedef struct {
    uint32_t tx_frames;
    uint32_t rx_frames;
    uint32_t tx_errors;
    uint32_t rx_overruns;
    uint32_t bus_off_events;
    uint32_t error_warning_events;
    uint32_t arbitration_lost;
    uint32_t stuff_bit_errors;
    uint32_t form_errors;
    uint32_t ack_errors;
    uint32_t crc_errors;
    uint32_t detected_baud;    /* по итогам autobaud/измерения бита, 0 = не определён */
    uint32_t last_bit_width_ns;
} can_raw_stats_t;

typedef struct {
    can_raw_baud_entry_t timing;
    uint32_t configured_baud;
    bool loopback;

    can_raw_ops_t ops;
    can_raw_filter_bank_t filters;
    can_raw_bus_state_t state;

    /* Восстановление после bus-off. */
    vci_time_us_t bus_off_at_us;
    vci_time_us_t bus_off_recover_at_us;
    uint32_t bus_off_recovery_us; /* конфигурируемая задержка перед reinit */

    /* Autobaud: перебор таблицы can_raw_baud_table. */
    bool autobaud_active;
    uint32_t autobaud_index;
    vci_time_us_t autobaud_step_deadline_us;
    uint32_t autobaud_step_us;
    uint32_t autobaud_rx_at_step_start;

    can_raw_stats_t stats;
} can_raw_ctx_t;

/* Время (мкс) для сброса контроллера в состояние Error Active после того,
 * как аппаратура сама выходит из bus-off (128 x 11 рецессивных бит + запас). */
#define CAN_RAW_DEFAULT_BUS_OFF_RECOVERY_US 500000u

void can_raw_init(can_raw_ctx_t *ctx, const can_raw_ops_t *ops);

/* Настраивает битрейт (из таблицы или вычисленный) и вызывает ops->hw_init. */
j2534_status_t can_raw_configure(can_raw_ctx_t *ctx, uint32_t baud, bool loopback);

j2534_status_t can_raw_send(can_raw_ctx_t *ctx, uint32_t id, bool extended, bool rtr,
                            const uint8_t *data, uint8_t dlc);

/* Колбэк аппаратного драйвера при приёме кадра (обычно из ISR). */
void can_raw_on_rx_frame(can_raw_ctx_t *ctx, uint32_t id, bool extended, bool rtr,
                         const uint8_t *data, uint8_t dlc);

/* Колбэк драйвера при аппаратной ошибке шины (ISR по ERRI bxCAN). Флаги —
 * побитовая комбинация CAN_RAW_ERRF_*. */
#define CAN_RAW_ERRF_STUFF 0x01u
#define CAN_RAW_ERRF_FORM 0x02u
#define CAN_RAW_ERRF_ACK 0x04u
#define CAN_RAW_ERRF_BIT_RECESSIVE 0x08u
#define CAN_RAW_ERRF_BIT_DOMINANT 0x10u
#define CAN_RAW_ERRF_CRC 0x20u
#define CAN_RAW_ERRF_ARBITRATION_LOST 0x40u
void can_raw_on_hw_error(can_raw_ctx_t *ctx, uint32_t err_flags, vci_time_us_t now_us);

/* Сообщить об уходе в bus-off (вызывается из ISR/poll при обнаружении ESR.BOFF). */
void can_raw_on_bus_off(can_raw_ctx_t *ctx, vci_time_us_t now_us);

/* Периодический опрос: восстановление после bus-off, шаги autobaud. */
void can_raw_poll(can_raw_ctx_t *ctx, vci_time_us_t now_us);

/* Запускает сканирование битрейта: пробует каждую запись таблицы
 * step_us микросекунд и сравнивает число успешно принятых кадров.
 * Победитель — самая высокая скорость без ошибок фрейминга/CRC хотя бы
 * с одним принятым кадром (типичная эвристика autobaud для OBD-II шин). */
j2534_status_t can_raw_autobaud_start(can_raw_ctx_t *ctx, uint32_t step_us,
                                      vci_time_us_t now_us);
bool can_raw_autobaud_busy(const can_raw_ctx_t *ctx);

/* Измеренная извне (таймер захвата на RX-линии, до инициализации CAN-
 * периферии в её обычном режиме) длительность самого короткого бита —
 * используется анализатором/autobaud при физическом сканировании линии. */
void can_raw_report_bit_width_ns(can_raw_ctx_t *ctx, uint32_t bit_ns);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PROTO_CAN_RAW_H */
