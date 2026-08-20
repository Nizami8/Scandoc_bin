/*
 * bsp_usb.c — минимальный CDC ACM поверх USB OTG FS device core.
 *
 * ПРИМЕЧАНИЕ ПО СТАТУСУ: как и J1850-драйвер, этот стек написан по
 * регистровой карте RM0008 и типовым референсным последовательностям
 * инициализации OTG FS (сброс ядра, конфигурация FIFO, включение конечных
 * точек через DAINTMSK/DIEPCTL/DOEPCTL), но НЕ прогнан на реальной плате —
 * в песочнице, где написан этот код, нет USB-хоста для энумерации. Перед
 * использованием в железе обязательно проверить энумерацию с логическим
 * анализатором USB (либо hardware USB, либо хотя бы USB-analyzer) и, если
 * потребуется, поправить тайминги FIFO/turnaround (GUSBCFG.TRDT).
 */
#include "bsp/bsp_usb.h"

#include <string.h>

#include "bsp/stm32f105_regs.h"
#include "core/ring.h"

#define USB_EP0_MPS 64u
#define USB_BULK_MPS 64u
#define USB_INT_MPS 8u

#define USB_EP_BULK 1u
#define USB_EP_INT 2u

#define USB_VENDOR_ID 0x1209u  /* pid.codes — открытый диапазон для DIY-проектов без коммерческого PID */
#define USB_PRODUCT_ID 0x0001u

/* --------------------------------------------------------------------------
 * Дескрипторы
 * ------------------------------------------------------------------------ */

static const uint8_t s_device_desc[18] = {
    18, 0x01,             /* bLength, DEVICE */
    0x00, 0x02,           /* bcdUSB = 2.00 */
    0x02, 0x00, 0x00,     /* class=CDC, subclass=0, protocol=0 */
    USB_EP0_MPS,
    (uint8_t)(USB_VENDOR_ID & 0xFFu), (uint8_t)(USB_VENDOR_ID >> 8),
    (uint8_t)(USB_PRODUCT_ID & 0xFFu), (uint8_t)(USB_PRODUCT_ID >> 8),
    0x00, 0x01,           /* bcdDevice = 1.00 */
    1, 2, 3,              /* iManufacturer, iProduct, iSerialNumber */
    1,                    /* bNumConfigurations */
};

static const uint8_t s_config_desc[67] = {
    /* Configuration */
    9, 0x02, 67, 0, 2, 1, 0, 0xC0, 50,
    /* Interface 0: CDC Communication */
    9, 0x04, 0, 0, 1, 0x02, 0x02, 0x01, 0,
    /* CDC Header */
    5, 0x24, 0x00, 0x10, 0x01,
    /* CDC Call Management */
    5, 0x24, 0x01, 0x00, 1,
    /* CDC ACM */
    4, 0x24, 0x02, 0x02,
    /* CDC Union (master=0, slave=1) */
    5, 0x24, 0x06, 0, 1,
    /* Endpoint: interrupt IN (notifications) */
    7, 0x05, (uint8_t)(0x80u | USB_EP_INT), 0x03, USB_INT_MPS, 0, 16,
    /* Interface 1: CDC Data */
    9, 0x04, 1, 0, 2, 0x0A, 0x00, 0x00, 0,
    /* Endpoint: bulk OUT */
    7, 0x05, USB_EP_BULK, 0x02, USB_BULK_MPS, 0, 0,
    /* Endpoint: bulk IN */
    7, 0x05, (uint8_t)(0x80u | USB_EP_BULK), 0x02, USB_BULK_MPS, 0, 0,
};

static uint16_t build_string_desc(uint8_t *out, const char *ascii)
{
    const uint32_t n = (uint32_t)strlen(ascii);
    out[0] = (uint8_t)(2u + n * 2u);
    out[1] = 0x03; /* STRING */
    for (uint32_t i = 0; i < n; ++i) {
        out[2u + i * 2u] = (uint8_t)ascii[i];
        out[3u + i * 2u] = 0u;
    }
    return out[0];
}

/* --------------------------------------------------------------------------
 * Состояние стека
 * ------------------------------------------------------------------------ */

typedef enum {
    CTRL_IDLE = 0,
    CTRL_DATA_IN,
    CTRL_STATUS_IN,
    CTRL_STATUS_OUT,
} ctrl_state_t;

static struct {
    bool configured;
    uint8_t device_addr;
    ctrl_state_t ctrl_state;

    uint8_t setup[8];
    const uint8_t *ctrl_tx_ptr;
    uint32_t ctrl_tx_remaining;

    bool bulk_tx_busy;
    uint8_t bulk_tx_buf[USB_BULK_MPS];
    uint32_t bulk_tx_len;

    uint8_t bulk_rx_ring_storage[512];
    vci_ring_t bulk_rx_ring;

    uint8_t pending_addr; /* SET_ADDRESS применяется на стадии STATUS IN */
} s_usb;

/* --------------------------------------------------------------------------
 * Низкоуровневые операции с FIFO
 * ------------------------------------------------------------------------ */

static void fifo_write(uint8_t ep_num, const uint8_t *data, uint32_t len)
{
    volatile uint32_t *fifo = OTG_FS_FIFO(ep_num);
    uint32_t i = 0u;
    while (i < len) {
        uint32_t word = 0u;
        for (uint32_t b = 0; b < 4u && i < len; ++b, ++i) {
            word |= (uint32_t)data[i] << (8u * b);
        }
        *fifo = word;
    }
}

static void fifo_read(uint8_t ep_num, uint8_t *data, uint32_t len)
{
    volatile uint32_t *fifo = OTG_FS_FIFO(ep_num);
    uint32_t i = 0u;
    while (i < len) {
        const uint32_t word = *fifo;
        for (uint32_t b = 0; b < 4u && i < len; ++b, ++i) {
            data[i] = (uint8_t)((word >> (8u * b)) & 0xFFu);
        }
    }
}

/* Пропускает count слов из FIFO (используется для «слить и забыть» пакетов,
 * которые нас не интересуют, но их нужно вычитать, чтобы не застрял OTG). */
static void fifo_discard_words(uint8_t ep_num, uint32_t count)
{
    volatile uint32_t *fifo = OTG_FS_FIFO(ep_num);
    for (uint32_t i = 0; i < count; ++i) {
        (void)*fifo;
    }
}

/* --------------------------------------------------------------------------
 * Управление конечными точками
 * ------------------------------------------------------------------------ */

#define DIEPCTL_USBAEP (1u << 15)
#define DIEPCTL_EPENA (1u << 31)
#define DIEPCTL_CNAK (1u << 26)
#define DIEPCTL_SNAK (1u << 27)
#define DIEPCTL_EPTYP_SHIFT 18u
#define DIEPCTL_TXFNUM_SHIFT 22u
#define DIEPCTL_SD0PID (1u << 28)

#define DOEPCTL_USBAEP (1u << 15)
#define DOEPCTL_EPENA (1u << 31)
#define DOEPCTL_CNAK (1u << 26)
#define DOEPCTL_EPTYP_SHIFT 18u

static void ep0_out_prepare_setup(void)
{
    /* STUPCNT=3 (до трёх повторов SETUP), PKTCNT=1, XFRSIZ=8*3. */
    OTG_FS_OUTEP(0)->DOEPTSIZ = (3u << 29) | (1u << 19) | (24u);
    OTG_FS_OUTEP(0)->DOEPCTL |= DOEPCTL_EPENA | DOEPCTL_CNAK;
}

static void ep_in_activate(uint8_t ep_num, uint8_t eptype, uint16_t mps, uint8_t fifo_num)
{
    OTG_FS_DEVICE->DAINTMSK |= (1u << ep_num);
    OTG_FS_INEP(ep_num)->DIEPCTL = mps | ((uint32_t)eptype << DIEPCTL_EPTYP_SHIFT) |
                                   ((uint32_t)fifo_num << DIEPCTL_TXFNUM_SHIFT) |
                                   DIEPCTL_USBAEP | DIEPCTL_SD0PID;
}

static void ep_out_activate(uint8_t ep_num, uint8_t eptype, uint16_t mps)
{
    OTG_FS_DEVICE->DAINTMSK |= (1u << (16u + ep_num));
    OTG_FS_OUTEP(ep_num)->DOEPCTL =
        mps | ((uint32_t)eptype << DOEPCTL_EPTYP_SHIFT) | DOEPCTL_USBAEP;
}

static void ep_in_transmit(uint8_t ep_num, const uint8_t *data, uint32_t len)
{
    OTG_FS_INEP(ep_num)->DIEPTSIZ = (1u << 19) /* PKTCNT=1 */ | len;
    OTG_FS_INEP(ep_num)->DIEPCTL |= DIEPCTL_EPENA | DIEPCTL_CNAK;
    if (len != 0u) {
        fifo_write(ep_num, data, len);
    }
}

static void ep_out_prepare(uint8_t ep_num, uint16_t mps)
{
    OTG_FS_OUTEP(ep_num)->DOEPTSIZ = (1u << 19) /* PKTCNT=1 */ | mps;
    OTG_FS_OUTEP(ep_num)->DOEPCTL |= DOEPCTL_EPENA | DOEPCTL_CNAK;
}

/* --------------------------------------------------------------------------
 * Управляющие передачи (EP0)
 * ------------------------------------------------------------------------ */

#define USB_REQ_GET_STATUS 0x00u
#define USB_REQ_SET_ADDRESS 0x05u
#define USB_REQ_GET_DESCRIPTOR 0x06u
#define USB_REQ_SET_CONFIGURATION 0x09u
#define USB_REQ_CDC_SET_LINE_CODING 0x20u
#define USB_REQ_CDC_GET_LINE_CODING 0x21u
#define USB_REQ_CDC_SET_CONTROL_LINE_STATE 0x22u

static void ctrl_send(const uint8_t *data, uint32_t len, uint16_t requested_len)
{
    s_usb.ctrl_tx_ptr = data;
    s_usb.ctrl_tx_remaining = (len < requested_len) ? len : requested_len;
    s_usb.ctrl_state = CTRL_DATA_IN;

    const uint32_t chunk = (s_usb.ctrl_tx_remaining < USB_EP0_MPS) ? s_usb.ctrl_tx_remaining
                                                                   : USB_EP0_MPS;
    ep_in_transmit(0, s_usb.ctrl_tx_ptr, chunk);
    s_usb.ctrl_tx_ptr += chunk;
    s_usb.ctrl_tx_remaining -= chunk;
}

static void ctrl_send_status(void)
{
    s_usb.ctrl_state = CTRL_STATUS_IN;
    ep_in_transmit(0, NULL, 0u);
}

static uint8_t s_line_coding[7] = {0x80, 0x25, 0x00, 0x00, 0x00, 0x00, 0x08}; /* 9600 8N1, заглушка */

static void handle_setup(void)
{
    const uint8_t bmRequestType = s_usb.setup[0];
    const uint8_t bRequest = s_usb.setup[1];
    const uint16_t wValue = (uint16_t)(s_usb.setup[2] | (s_usb.setup[3] << 8));
    const uint16_t wLength = (uint16_t)(s_usb.setup[6] | (s_usb.setup[7] << 8));
    const bool is_class = ((bmRequestType >> 5) & 0x3u) == 1u;

    static uint8_t str_buf[64];

    if (is_class) {
        switch (bRequest) {
        case USB_REQ_CDC_SET_LINE_CODING:
            s_usb.ctrl_state = CTRL_STATUS_OUT;
            ep_out_prepare(0, USB_EP0_MPS); /* данные придут, но нам нужен только STATUS */
            return;
        case USB_REQ_CDC_GET_LINE_CODING:
            ctrl_send(s_line_coding, sizeof(s_line_coding), wLength);
            return;
        case USB_REQ_CDC_SET_CONTROL_LINE_STATE:
            ctrl_send_status();
            return;
        default:
            ctrl_send_status();
            return;
        }
    }

    switch (bRequest) {
    case USB_REQ_GET_DESCRIPTOR: {
        const uint8_t desc_type = (uint8_t)(wValue >> 8);
        const uint8_t desc_index = (uint8_t)(wValue & 0xFFu);
        if (desc_type == 0x01u) {
            ctrl_send(s_device_desc, sizeof(s_device_desc), wLength);
        } else if (desc_type == 0x02u) {
            ctrl_send(s_config_desc, sizeof(s_config_desc), wLength);
        } else if (desc_type == 0x03u) {
            if (desc_index == 0u) {
                str_buf[0] = 4u;
                str_buf[1] = 0x03u;
                str_buf[2] = 0x09u;
                str_buf[3] = 0x04u; /* en-US */
                ctrl_send(str_buf, str_buf[0], wLength);
            } else {
                const char *s = "VCI";
                if (desc_index == 2u) {
                    s = "STM32F105 J2534 VCI";
                } else if (desc_index == 3u) {
                    s = "VCI-DEV-0001";
                }
                const uint16_t n = build_string_desc(str_buf, s);
                ctrl_send(str_buf, n, wLength);
            }
        } else {
            ctrl_send_status();
        }
        return;
    }
    case USB_REQ_SET_ADDRESS:
        s_usb.pending_addr = (uint8_t)(wValue & 0x7Fu);
        ctrl_send_status();
        return;
    case USB_REQ_SET_CONFIGURATION:
        s_usb.configured = (wValue != 0u);
        if (s_usb.configured) {
            ep_in_activate(USB_EP_BULK, 0x2u, USB_BULK_MPS, 1u);
            ep_out_activate(USB_EP_BULK, 0x2u, USB_BULK_MPS);
            ep_in_activate(USB_EP_INT, 0x3u, USB_INT_MPS, 2u);
            ep_out_prepare(USB_EP_BULK, USB_BULK_MPS);
        }
        ctrl_send_status();
        return;
    case USB_REQ_GET_STATUS: {
        static const uint8_t status[2] = {0, 0};
        ctrl_send(status, sizeof(status), wLength);
        return;
    }
    default:
        ctrl_send_status();
        return;
    }
}

/* --------------------------------------------------------------------------
 * Инициализация ядра
 * ------------------------------------------------------------------------ */

void bsp_usb_init(void)
{
    memset(&s_usb, 0, sizeof(s_usb));
    vci_ring_init(&s_usb.bulk_rx_ring, s_usb.bulk_rx_ring_storage,
                 sizeof(s_usb.bulk_rx_ring_storage));

    RCC->AHBENR |= RCC_AHBENR_OTGFSEN;

    /* Сброс ядра. */
    OTG_FS_GLOBAL->GRSTCTL |= OTG_GRSTCTL_CSRST;
    for (uint32_t i = 0; i < 1000000u && (OTG_FS_GLOBAL->GRSTCTL & OTG_GRSTCTL_CSRST) != 0u; ++i) {
    }
    for (uint32_t i = 0; i < 1000000u && (OTG_FS_GLOBAL->GRSTCTL & OTG_GRSTCTL_AHBIDL) == 0u; ++i) {
    }

    /* Принудительный device-режим, дать время на переключение (нужно по
     * datasheet — минимум 25 мс, здесь — грубая программная задержка). */
    OTG_FS_GLOBAL->GUSBCFG |= OTG_GUSBCFG_FDMOD | (0x6u << OTG_GUSBCFG_TRDT_SHIFT);
    for (volatile uint32_t i = 0; i < 2000000u; ++i) {
    }

    /* Включить встроенный FS-трансивер, отключить контроль VBUS (плата не
     * разводит отдельный вывод определения VBUS на этот пин по умолчанию —
     * при появлении такой разводки заменить на VBUSBSEN). */
    OTG_FS_GLOBAL->GCCFG = OTG_GCCFG_PWRDWN | OTG_GCCFG_NOVBUSSENS;

    OTG_FS_DEVICE->DCFG = (OTG_FS_DEVICE->DCFG & ~0x3u) | OTG_DCFG_DSPD_FS;

    /* Общая FIFO-память OTG FS — 320 32-битных слов (1.25 КиБ). */
    OTG_FS_GLOBAL->GRXFSIZ = 128u;
    OTG_FS_GLOBAL->DIEPTXF0_HNPTXFSIZ = (32u << 16) | 128u;
    OTG_FS_GLOBAL->DIEPTXF[0] = (64u << 16) | 160u; /* EP1 IN (bulk) */
    OTG_FS_GLOBAL->DIEPTXF[1] = (32u << 16) | 224u; /* EP2 IN (interrupt) */

    OTG_FS_GLOBAL->GRSTCTL |= (1u << 4) | (0x10u << 6); /* TXFFLSH, TXFNUM=все */
    for (uint32_t i = 0; i < 100000u && (OTG_FS_GLOBAL->GRSTCTL & (1u << 4)) != 0u; ++i) {
    }
    OTG_FS_GLOBAL->GRSTCTL |= (1u << 5); /* RXFFLSH */
    for (uint32_t i = 0; i < 100000u && (OTG_FS_GLOBAL->GRSTCTL & (1u << 5)) != 0u; ++i) {
    }

    ep_in_activate(0, 0x0u, USB_EP0_MPS, 0u);
    OTG_FS_DEVICE->DAINTMSK |= (1u << 16); /* EP0 OUT */
    OTG_FS_OUTEP(0)->DOEPCTL = USB_EP0_MPS | DOEPCTL_USBAEP;
    ep0_out_prepare_setup();

    OTG_FS_DEVICE->DOEPMSK = (1u << 3) /* STUP */ | (1u << 0) /* XFRC */;
    OTG_FS_DEVICE->DIEPMSK = (1u << 0); /* XFRC */

    OTG_FS_GLOBAL->GINTMSK = (1u << 12) /* USBRST */ | (1u << 13) /* ENUMDNE */ |
                             (1u << 4) /* RXFLVL */ | (1u << 18) /* IEPINT */ |
                             (1u << 19) /* OEPINT */;
    OTG_FS_GLOBAL->GAHBCFG |= OTG_GAHBCFG_GINTMSK;

    NVIC_EnableIRQ(IRQn_OTG_FS);
}

bool bsp_usb_is_configured(void)
{
    return s_usb.configured;
}

bool bsp_usb_cdc_tx_idle(void)
{
    return !s_usb.bulk_tx_busy;
}

bool bsp_usb_cdc_write(const uint8_t *data, uint32_t len)
{
    if (!s_usb.configured || s_usb.bulk_tx_busy) {
        return false;
    }
    if (len > sizeof(s_usb.bulk_tx_buf)) {
        len = sizeof(s_usb.bulk_tx_buf);
    }
    memcpy(s_usb.bulk_tx_buf, data, len);
    s_usb.bulk_tx_len = len;
    s_usb.bulk_tx_busy = true;
    ep_in_transmit(USB_EP_BULK, s_usb.bulk_tx_buf, len);
    return true;
}

uint32_t bsp_usb_cdc_read(uint8_t *out, uint32_t cap)
{
    return vci_ring_read(&s_usb.bulk_rx_ring, out, cap);
}

/* --------------------------------------------------------------------------
 * Обработчик прерывания
 * ------------------------------------------------------------------------ */

static void handle_rxflvl(void)
{
    const uint32_t status = OTG_FS_GLOBAL->GRXSTSP;
    const uint32_t ep_num = status & 0xFu;
    const uint32_t bcnt = (status >> 4) & 0x7FFu;
    const uint32_t pktsts = (status >> 17) & 0xFu;

    if (pktsts == 0x2u) { /* OUT data packet received */
        if (ep_num == USB_EP_BULK) {
            uint8_t tmp[USB_BULK_MPS];
            const uint32_t words = (bcnt + 3u) / 4u;
            (void)words;
            fifo_read((uint8_t)ep_num, tmp, bcnt);
            (void)vci_ring_write(&s_usb.bulk_rx_ring, tmp, bcnt);
        } else if (ep_num == 0u) {
            uint8_t tmp[USB_EP0_MPS];
            fifo_read(0u, tmp, bcnt);
            /* Данные управляющей OUT-стадии (например, тело SetLineCoding) —
             * для VCI-Link не нужны содержательно, поэтому не сохраняем. */
        } else {
            fifo_discard_words((uint8_t)ep_num, (bcnt + 3u) / 4u);
        }
    } else if (pktsts == 0x6u) { /* SETUP data packet */
        fifo_read(0u, s_usb.setup, (bcnt < 8u) ? bcnt : 8u);
    }
    /* pktsts 0x1 (Global OUT NAK), 0x3 (OUT complete), 0x4 (SETUP complete) —
     * без данных, обрабатываются в OEPINT. */
}

static void handle_oepint(void)
{
    const uint32_t daint = OTG_FS_DEVICE->DAINT;

    if (daint & (1u << 16)) { /* EP0 OUT */
        const uint32_t int0 = OTG_FS_OUTEP(0)->DOEPINT;
        if (int0 & (1u << 3)) { /* STUP: пакет SETUP полностью принят */
            OTG_FS_OUTEP(0)->DOEPINT = (1u << 3);
            handle_setup();
        }
        if (int0 & (1u << 0)) { /* XFRC на EP0 OUT: например, тело SetLineCoding */
            OTG_FS_OUTEP(0)->DOEPINT = (1u << 0);
            if (s_usb.ctrl_state == CTRL_STATUS_OUT) {
                s_usb.ctrl_state = CTRL_IDLE;
                ctrl_send_status();
            }
            ep0_out_prepare_setup();
        }
    }
    if (daint & (1u << (16u + USB_EP_BULK))) {
        const uint32_t intn = OTG_FS_OUTEP(USB_EP_BULK)->DOEPINT;
        if (intn & (1u << 0)) {
            OTG_FS_OUTEP(USB_EP_BULK)->DOEPINT = (1u << 0);
            ep_out_prepare(USB_EP_BULK, USB_BULK_MPS); /* готовимся принять следующий пакет */
        }
    }
}

static void handle_iepint(void)
{
    const uint32_t daint = OTG_FS_DEVICE->DAINT;

    if (daint & (1u << 0)) { /* EP0 IN */
        const uint32_t int0 = OTG_FS_INEP(0)->DIEPINT;
        if (int0 & (1u << 0)) {
            OTG_FS_INEP(0)->DIEPINT = (1u << 0);
            if (s_usb.ctrl_state == CTRL_DATA_IN) {
                if (s_usb.ctrl_tx_remaining > 0u) {
                    const uint32_t chunk =
                        (s_usb.ctrl_tx_remaining < USB_EP0_MPS) ? s_usb.ctrl_tx_remaining
                                                                : USB_EP0_MPS;
                    ep_in_transmit(0, s_usb.ctrl_tx_ptr, chunk);
                    s_usb.ctrl_tx_ptr += chunk;
                    s_usb.ctrl_tx_remaining -= chunk;
                } else {
                    ctrl_send_status();
                }
            } else if (s_usb.ctrl_state == CTRL_STATUS_IN) {
                s_usb.ctrl_state = CTRL_IDLE;
                if (s_usb.pending_addr != 0u) {
                    OTG_FS_DEVICE->DCFG =
                        (OTG_FS_DEVICE->DCFG & ~(0x7Fu << 4)) | ((uint32_t)s_usb.pending_addr << 4);
                    s_usb.pending_addr = 0u;
                }
            }
        }
    }
    if (daint & (1u << USB_EP_BULK)) {
        const uint32_t intn = OTG_FS_INEP(USB_EP_BULK)->DIEPINT;
        if (intn & (1u << 0)) {
            OTG_FS_INEP(USB_EP_BULK)->DIEPINT = (1u << 0);
            s_usb.bulk_tx_busy = false;
        }
    }
}

void bsp_usb_irq_handler(void)
{
    const uint32_t gintsts = OTG_FS_GLOBAL->GINTSTS;

    if (gintsts & (1u << 12)) { /* USBRST */
        OTG_FS_GLOBAL->GINTSTS = (1u << 12);
        s_usb.configured = false;
        OTG_FS_DEVICE->DCFG &= ~(0x7Fu << 4); /* адрес сбрасывается контроллером на USB reset */
        ep0_out_prepare_setup();
    }
    if (gintsts & (1u << 13)) { /* ENUMDNE */
        OTG_FS_GLOBAL->GINTSTS = (1u << 13);
    }
    if (gintsts & (1u << 4)) { /* RXFLVL — читаем, пока не обработаем корневую причину */
        handle_rxflvl();
        OTG_FS_GLOBAL->GINTSTS = (1u << 4);
    }
    if (gintsts & (1u << 19)) { /* OEPINT */
        handle_oepint();
    }
    if (gintsts & (1u << 18)) { /* IEPINT */
        handle_iepint();
    }
}
