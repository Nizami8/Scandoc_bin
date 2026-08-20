#include "bsp/bsp_can.h"

#include <string.h>

#include "bsp/board_scandoc_compact.h"
#include "bsp/stm32f105_regs.h"

typedef struct {
    CAN_TypeDef *can;
    GPIO_TypeDef *port;
    uint32_t rx_pin;
    uint32_t tx_pin;
    uint32_t filter_bank_first; /* начальный номер банка фильтров (CAN2SB) */
    uint32_t filter_bank_count;

    bsp_can_rx_cb_t rx_cb;
    void *rx_user;
    bsp_can_error_cb_t err_cb;
    void *err_user;

    can_raw_ops_t ops;
} bsp_can_dev_t;

static bsp_can_dev_t s_dev[BSP_CAN_COUNT];
static bool s_bound;

static void gpio_set(GPIO_TypeDef *port, uint32_t pin, uint32_t mode_cnf)
{
    volatile uint32_t *reg = (pin < 8u) ? &port->CRL : &port->CRH;
    const uint32_t shift = (pin % 8u) * 4u;
    const uint32_t mask = 0xFu << shift;
    *reg = (*reg & ~mask) | ((mode_cnf & 0xFu) << shift);
}

static int hw_init(void *user, const can_raw_baud_entry_t *timing, bool loopback);
static int hw_transmit(void *user, uint32_t id, bool extended, bool rtr, const uint8_t *data,
                       uint8_t dlc);
static can_raw_bus_state_t hw_get_state(void *user);
static void hw_set_filters(void *user, const can_raw_filter_bank_t *bank);

static void bind(void)
{
    if (s_bound) {
        return;
    }
    memset(s_dev, 0, sizeof(s_dev));

    /* Пины — из board_scandoc_compact.h (единая редактируемая таблица),
     * верифицированы по схеме (лист CPU стр.2/2): CAN1 = PB8/PB9 (RX/TX),
     * CAN2 = PB12/PB13 (RX/TX) — это ШТАТНАЯ позиция AF9 обоих каналов на
     * STM32F446 LQFP64, ремап (в F1-смысле) тут не нужен ни для одного —
     * см. предупреждение про CAN2/K-line двойное назначение в заголовке. */
    s_dev[BSP_CAN1].can = CAN1;
    s_dev[BSP_CAN1].port = BOARD_CAN1_RX_PORT; /* RX/TX на одном порту (PB) */
    s_dev[BSP_CAN1].rx_pin = BOARD_CAN1_RX_PIN;
    s_dev[BSP_CAN1].tx_pin = BOARD_CAN1_TX_PIN;
    s_dev[BSP_CAN1].filter_bank_first = 0u;
    s_dev[BSP_CAN1].filter_bank_count = 14u;

    s_dev[BSP_CAN2].can = CAN2;
    s_dev[BSP_CAN2].port = BOARD_CAN2_RX_PORT;
    s_dev[BSP_CAN2].rx_pin = BOARD_CAN2_RX_PIN;
    s_dev[BSP_CAN2].tx_pin = BOARD_CAN2_TX_PIN;
    s_dev[BSP_CAN2].filter_bank_first = 14u;
    s_dev[BSP_CAN2].filter_bank_count = 14u;

    for (uint32_t i = 0; i < BSP_CAN_COUNT; ++i) {
        s_dev[i].ops.hw_init = hw_init;
        s_dev[i].ops.hw_transmit = hw_transmit;
        s_dev[i].ops.hw_get_state = hw_get_state;
        s_dev[i].ops.hw_set_filters = hw_set_filters;
        s_dev[i].ops.user = &s_dev[i];
    }
    s_bound = true;
}

const can_raw_ops_t *bsp_can_get_ops(bsp_can_id_t id)
{
    bind();
    if (id >= BSP_CAN_COUNT) {
        return NULL;
    }
    return &s_dev[id].ops;
}

void bsp_can_set_rx_callback(bsp_can_id_t id, bsp_can_rx_cb_t cb, void *user)
{
    bind();
    if (id >= BSP_CAN_COUNT) {
        return;
    }
    s_dev[id].rx_cb = cb;
    s_dev[id].rx_user = user;
}

void bsp_can_set_error_callback(bsp_can_id_t id, bsp_can_error_cb_t cb, void *user)
{
    bind();
    if (id >= BSP_CAN_COUNT) {
        return;
    }
    s_dev[id].err_cb = cb;
    s_dev[id].err_user = user;
}

static int hw_init(void *user, const can_raw_baud_entry_t *timing, bool loopback)
{
    bsp_can_dev_t *d = (bsp_can_dev_t *)user;

    RCC->APB1ENR |= RCC_APB1ENR_CAN1EN; /* CAN2 всегда требует тактирование CAN1 (общая SRAM фильтров) */
    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;
    /* TODO(f446-port): на реальном STM32F446 нет регистра AFIO_MAPR/понятия
     * "remap" — альтернативная функция (AF9 для CAN1/CAN2 на этих пинах)
     * выбирается независимо на каждый пин через GPIOx->AFR[]. Код ниже
     * (AFIO->MAPR) — это F1-модель из stm32f105_regs.h; PB8/PB9 (CAN1) и
     * PB12/PB13 (CAN2) на F1 Connectivity Line ТОЖЕ достижимы этим путём
     * (CAN1 remap=10, CAN2 без ремапа), поэтому сборка/эмуляция логики не
     * ломается, но на реальной плате ScanDoc Compact эта запись в AFIO не
     * будет иметь эффекта — нужен gpio_set() через AFR[] после f446-порта. */
    if (d->can == CAN1) {
        AFIO->MAPR = (AFIO->MAPR & ~AFIO_MAPR_CAN1_REMAP_MASK) | AFIO_MAPR_CAN1_REMAP_PB8_PB9;
    } else {
        RCC->APB1ENR |= RCC_APB1ENR_CAN2EN;
        AFIO->MAPR &= ~AFIO_MAPR_CAN2_REMAP;
    }

    gpio_set(d->port, d->rx_pin, GPIO_MODE_INPUT | GPIO_CNF_IN_FLOATING);
    gpio_set(d->port, d->tx_pin, GPIO_MODE_OUTPUT_50MHZ | GPIO_CNF_OUT_AF_PUSHPULL);

    /* CAN1EN/CAN2EN (PA15/PC9, лист CPU стр.2/2) — управление выводом RS
     * (slope control) трансиверов SN65HVD234, в проекте подписаны "EN".
     * TODO(hardware-validation): полярность "включено" не подтверждена
     * явно схемой — принято типовое для SN65HVD234 "низкий уровень =
     * высокая скорость/включено". */
    GPIO_TypeDef *en_port = (d->can == CAN1) ? BOARD_CAN1_EN_PORT : BOARD_CAN2_EN_PORT;
    const uint32_t en_pin = (d->can == CAN1) ? BOARD_CAN1_EN_PIN : BOARD_CAN2_EN_PIN;
    gpio_set(en_port, en_pin, GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);
    en_port->BSRR = (1u << en_pin) << 16; /* низкий уровень = включено (предположение) */

    /* Инициализация: запрос INRQ, ждём подтверждения INAK. */
    d->can->MCR |= CAN_MCR_INRQ;
    for (uint32_t i = 0; i < 100000u && (d->can->MSR & CAN_MSR_INAK) == 0u; ++i) {
    }

    uint32_t btr = ((uint32_t)timing->sjw << 24) | ((uint32_t)timing->ts2 << 20) |
                   ((uint32_t)timing->ts1 << 16) | (uint32_t)timing->brp;
    if (loopback) {
        btr |= (1u << 30); /* LBKM */
    }
    d->can->BTR = btr;
    d->can->MCR &= ~(CAN_MCR_SLEEP);

    /* Выходим из режима инициализации. */
    d->can->MCR &= ~CAN_MCR_INRQ;
    for (uint32_t i = 0; i < 100000u && (d->can->MSR & CAN_MSR_INAK) != 0u; ++i) {
    }
    return 0;
}

static int find_free_mailbox(CAN_TypeDef *can)
{
    if (can->TSR & (1u << 26)) { /* TME0 */
        return 0;
    }
    if (can->TSR & (1u << 27)) { /* TME1 */
        return 1;
    }
    if (can->TSR & (1u << 28)) { /* TME2 */
        return 2;
    }
    return -1;
}

static int hw_transmit(void *user, uint32_t id, bool extended, bool rtr, const uint8_t *data,
                       uint8_t dlc)
{
    bsp_can_dev_t *d = (bsp_can_dev_t *)user;
    const int mb = find_free_mailbox(d->can);
    if (mb < 0) {
        return -1;
    }

    CAN_TxMailBox_TypeDef *box = &d->can->sTxMailBox[mb];
    uint32_t tir;
    if (extended) {
        tir = (id << 3) | CAN_TIR_IDE;
    } else {
        tir = (id & 0x7FFu) << 21;
    }
    if (rtr) {
        tir |= CAN_TIR_RTR;
    }

    box->TDTR = (box->TDTR & ~0xFu) | (dlc & 0xFu);
    uint32_t low = 0u, high = 0u;
    if (data != NULL) {
        for (uint8_t i = 0; i < dlc && i < 4u; ++i) {
            low |= (uint32_t)data[i] << (8u * i);
        }
        for (uint8_t i = 4; i < dlc && i < 8u; ++i) {
            high |= (uint32_t)data[i] << (8u * (i - 4u));
        }
    }
    box->TDLR = low;
    box->TDHR = high;
    box->TIR = tir | CAN_TIR_TXRQ;
    return 0;
}

static can_raw_bus_state_t hw_get_state(void *user)
{
    bsp_can_dev_t *d = (bsp_can_dev_t *)user;
    const uint32_t esr = d->can->ESR;
    if (esr & CAN_ESR_BOFF) {
        return CAN_RAW_STATE_BUS_OFF;
    }
    if (esr & CAN_ESR_EPVF) {
        return CAN_RAW_STATE_ERROR_PASSIVE;
    }
    if (esr & CAN_ESR_EWGF) {
        return CAN_RAW_STATE_ERROR_WARNING;
    }
    return CAN_RAW_STATE_ERROR_ACTIVE;
}

/* Программирует банки фильтров bxCAN в 32-битном режиме (список/маска).
 * Фильтры CAN2 физически находятся в тех же регистрах, что и CAN1 (общая
 * SRAM), поэтому обращаемся всегда через CAN1 с учётом смещения банка. */
static void hw_set_filters(void *user, const can_raw_filter_bank_t *bank)
{
    bsp_can_dev_t *d = (bsp_can_dev_t *)user;

    CAN1->FMR |= CAN_FMR_FINIT;
    /* CAN2SB (биты 8..13 FMR) — номер первого банка, принадлежащего CAN2. */
    CAN1->FMR = (CAN1->FMR & ~(0x3Fu << 8)) | (14u << 8);

    const uint32_t first = d->filter_bank_first;
    const uint32_t count = d->filter_bank_count;

    for (uint32_t i = 0; i < count && i < bank->count; ++i) {
        const uint32_t fb = first + i;
        const uint32_t bit = 1u << fb;
        CAN1->FA1R &= ~bit; /* деактивируем банк на время записи */
        CAN1->FM1R &= ~bit; /* режим маски (не список) */
        CAN1->FS1R |= bit;  /* 32-битная шкала */
        CAN1->FFA1R &= ~bit; /* назначаем FIFO0 */

        const can_raw_id_filter_t *f = &bank->items[i];
        const uint32_t mask = (f->mask != 0u) ? f->mask : 0xFFFFFFFFu;
        uint32_t id_reg, mask_reg;
        if (f->extended) {
            id_reg = (f->id << 3) | (1u << 2); /* IDE=1 */
            mask_reg = (mask << 3) | (1u << 2);
        } else {
            id_reg = (f->id & 0x7FFu) << 21;
            mask_reg = (mask & 0x7FFu) << 21;
        }
        CAN1->sFilterRegister[fb].FR1 = id_reg;
        CAN1->sFilterRegister[fb].FR2 = mask_reg;
        CAN1->FA1R |= bit;
    }
    /* Пустой программный банк = принимать всё (как и can_raw_filter_bank_match) —
     * оставляем банк 0 канала в маскирующем режиме «пропускать всё» (mask=0). */
    if (bank->count == 0u) {
        const uint32_t fb = first;
        const uint32_t bit = 1u << fb;
        CAN1->FA1R &= ~bit;
        CAN1->FM1R &= ~bit;
        CAN1->FS1R |= bit;
        CAN1->FFA1R &= ~bit;
        CAN1->sFilterRegister[fb].FR1 = 0u;
        CAN1->sFilterRegister[fb].FR2 = 0u; /* mask=0 -> совпадает с любым ID */
        CAN1->FA1R |= bit;
    }

    CAN1->FMR &= ~CAN_FMR_FINIT;
}

/* --------------------------------------------------------------------------
 * Обработчики прерываний
 * ------------------------------------------------------------------------ */

static void read_fifo(CAN_TypeDef *can, uint8_t fifo, uint32_t *out_id, bool *out_ext,
                      bool *out_rtr, uint8_t *out_data, uint8_t *out_dlc)
{
    CAN_RxFIFO_TypeDef *box = &can->sFIFOMailBox[fifo];
    const uint32_t rir = box->RIR;
    *out_ext = (rir & (1u << 2)) != 0u;
    *out_rtr = (rir & (1u << 1)) != 0u;
    *out_id = (*out_ext) ? (rir >> 3) : (rir >> 21);
    *out_dlc = (uint8_t)(box->RDTR & CAN_RDTR_DLC_MASK);

    const uint32_t low = box->RDLR;
    const uint32_t high = box->RDHR;
    out_data[0] = (uint8_t)(low & 0xFFu);
    out_data[1] = (uint8_t)((low >> 8) & 0xFFu);
    out_data[2] = (uint8_t)((low >> 16) & 0xFFu);
    out_data[3] = (uint8_t)((low >> 24) & 0xFFu);
    out_data[4] = (uint8_t)(high & 0xFFu);
    out_data[5] = (uint8_t)((high >> 8) & 0xFFu);
    out_data[6] = (uint8_t)((high >> 16) & 0xFFu);
    out_data[7] = (uint8_t)((high >> 24) & 0xFFu);
}

void bsp_can_irq_rx(bsp_can_id_t id, uint8_t fifo)
{
    if (id >= BSP_CAN_COUNT || fifo > 1u) {
        return;
    }
    bsp_can_dev_t *d = &s_dev[id];
    volatile uint32_t *fifo_reg = (fifo == 0u) ? &d->can->RF0R : &d->can->RF1R;

    while ((*fifo_reg & 0x3u) != 0u) { /* FMP: сколько сообщений ожидает в FIFO */
        uint32_t can_id;
        bool ext, rtr;
        uint8_t data[8];
        uint8_t dlc;
        read_fifo(d->can, fifo, &can_id, &ext, &rtr, data, &dlc);

        if (d->rx_cb != NULL) {
            d->rx_cb(d->rx_user, can_id, ext, rtr, data, dlc);
        }

        *fifo_reg |= (1u << 5); /* RFOM0/RFOM1 — освобождаем выходной мейлбокс FIFO */
    }
}

void bsp_can_irq_sce(bsp_can_id_t id)
{
    if (id >= BSP_CAN_COUNT) {
        return;
    }
    bsp_can_dev_t *d = &s_dev[id];
    const uint32_t esr = d->can->ESR;
    const bool bus_off = (esr & CAN_ESR_BOFF) != 0u;

    uint32_t flags = 0u;
    const uint32_t lec = (esr & CAN_ESR_LEC_MASK) >> 4;
    switch (lec) {
    case 1u: flags |= CAN_RAW_ERRF_STUFF; break;
    case 2u: flags |= CAN_RAW_ERRF_FORM; break;
    case 3u: flags |= CAN_RAW_ERRF_ACK; break;
    case 4u: flags |= CAN_RAW_ERRF_BIT_RECESSIVE; break;
    case 5u: flags |= CAN_RAW_ERRF_BIT_DOMINANT; break;
    case 6u: flags |= CAN_RAW_ERRF_CRC; break;
    default: break;
    }
    if (esr & (1u << 8)) { /* ALST (arbitration lost) в составе последних кодов LEC=7, здесь на всякий случай */
        flags |= CAN_RAW_ERRF_ARBITRATION_LOST;
    }

    if (d->err_cb != NULL) {
        d->err_cb(d->err_user, flags, bus_off);
    }
}
