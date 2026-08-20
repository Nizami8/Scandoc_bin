#include "bsp/bsp_uart.h"

#include "bsp/bsp.h"
#include "bsp/stm32f105_regs.h"
#include "core/j2534_defs.h"

typedef struct {
    USART_TypeDef *usart;
    GPIO_TypeDef *tx_port;
    uint32_t tx_pin;
    GPIO_TypeDef *rx_port;
    uint32_t rx_pin;
    GPIO_TypeDef *aux_port; /* L-линия (только для K-line каналов) */
    uint32_t aux_pin;
    uint32_t pclk_hz;

    bsp_uart_rx_cb_t rx_cb;
    void *rx_user;
    bool enabled;
} bsp_uart_line_t;

/* Раскладка по плате — см. комментарий в bsp_uart.h и docs/firmware/pinout.md. */
static bsp_uart_line_t s_lines[BSP_UART_COUNT] = {
    [BSP_UART1] = {.usart = USART1, .tx_port = NULL, .tx_pin = 9u, .rx_port = NULL, .rx_pin = 10u,
                  .aux_port = NULL, .aux_pin = 0u, .pclk_hz = BSP_APB2_HZ},
    [BSP_UART2] = {.usart = USART2, .tx_port = NULL, .tx_pin = 2u, .rx_port = NULL, .rx_pin = 3u,
                  .aux_port = NULL, .aux_pin = 0u, .pclk_hz = BSP_APB1_HZ},
    [BSP_UART3] = {.usart = USART3, .tx_port = NULL, .tx_pin = 10u, .rx_port = NULL, .rx_pin = 11u,
                  .aux_port = NULL, .aux_pin = 1u, .pclk_hz = BSP_APB1_HZ},
};

/* GPIOA для UART1/2 (TX/RX), GPIOB для UART3 и L-линий — заполняется один
 * раз при первой инициализации (нельзя использовать статические
 * инициализаторы указателей на структуры, зависящие от порядка линковки,
 * до вызова main на некоторых тулчейнах, поэтому связываем портами тут). */
static void bind_ports(bsp_uart_id_t id)
{
    switch (id) {
    case BSP_UART1:
        s_lines[id].tx_port = GPIOA;
        s_lines[id].rx_port = GPIOA;
        s_lines[id].aux_port = GPIOB;
        s_lines[id].aux_pin = 0u;
        break;
    case BSP_UART2:
        s_lines[id].tx_port = GPIOA;
        s_lines[id].rx_port = GPIOA;
        break;
    case BSP_UART3:
        s_lines[id].tx_port = GPIOB;
        s_lines[id].rx_port = GPIOB;
        s_lines[id].aux_port = GPIOB;
        s_lines[id].aux_pin = 1u;
        break;
    default:
        break;
    }
}

static void gpio_set(GPIO_TypeDef *port, uint32_t pin, uint32_t mode_cnf)
{
    volatile uint32_t *reg = (pin < 8u) ? &port->CRL : &port->CRH;
    const uint32_t shift = (pin % 8u) * 4u;
    const uint32_t mask = 0xFu << shift;
    *reg = (*reg & ~mask) | ((mode_cnf & 0xFu) << shift);
}

static uint32_t compute_brr(uint32_t pclk_hz, uint32_t baud)
{
    /* Классическая методика ST: USARTDIV в сотых долях, чтобы честно
     * округлить дробную часть без float. */
    const uint32_t usartdiv_x100 = (pclk_hz * 25u) / (baud * 4u);
    const uint32_t mantissa = usartdiv_x100 / 100u;
    uint32_t fraction = ((usartdiv_x100 - mantissa * 100u) * 16u + 50u) / 100u;
    if (fraction > 15u) {
        return ((mantissa + 1u) << 4);
    }
    return (mantissa << 4) | fraction;
}

void bsp_uart_init(bsp_uart_id_t id, uint32_t baud, uint8_t data_bits, uint8_t parity)
{
    if (id >= BSP_UART_COUNT) {
        return;
    }
    bind_ports(id);
    bsp_uart_line_t *l = &s_lines[id];

    if (id == BSP_UART1) {
        RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    } else if (id == BSP_UART2) {
        RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    } else {
        RCC->APB1ENR |= RCC_APB1ENR_USART3EN;
    }

    /* TX: alternate function push-pull 10 МГц, RX: floating input. */
    gpio_set(l->tx_port, l->tx_pin, GPIO_MODE_OUTPUT_10MHZ | GPIO_CNF_OUT_AF_PUSHPULL);
    gpio_set(l->rx_port, l->rx_pin, GPIO_MODE_INPUT | GPIO_CNF_IN_FLOATING);
    if (l->aux_port != NULL) {
        gpio_set(l->aux_port, l->aux_pin, GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);
    }

    l->usart->BRR = compute_brr(l->pclk_hz, baud);

    uint32_t cr1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE;
    if (data_bits == 9u) {
        cr1 |= USART_CR1_M_9BIT;
    }
    if (parity != J2534_PARITY_NONE) {
        cr1 |= USART_CR1_PCE;
        if (parity == J2534_PARITY_ODD) {
            cr1 |= USART_CR1_PS_ODD;
        }
    }
    l->usart->CR1 = cr1;
    l->enabled = true;
}

void bsp_uart_set_baud(bsp_uart_id_t id, uint32_t baud)
{
    if (id >= BSP_UART_COUNT) {
        return;
    }
    s_lines[id].usart->BRR = compute_brr(s_lines[id].pclk_hz, baud);
}

void bsp_uart_set_rx_callback(bsp_uart_id_t id, bsp_uart_rx_cb_t cb, void *user)
{
    if (id >= BSP_UART_COUNT) {
        return;
    }
    s_lines[id].rx_cb = cb;
    s_lines[id].rx_user = user;
}

int bsp_uart_write_byte(bsp_uart_id_t id, uint8_t b)
{
    if (id >= BSP_UART_COUNT) {
        return -1;
    }
    USART_TypeDef *u = s_lines[id].usart;
    while ((u->SR & USART_SR_TXE) == 0u) {
        /* ждём освобождения буфера передатчика */
    }
    u->DR = b;
    return 0;
}

void bsp_uart_write(bsp_uart_id_t id, const uint8_t *data, uint32_t len)
{
    for (uint32_t i = 0; i < len; ++i) {
        (void)bsp_uart_write_byte(id, data[i]);
    }
}

bool bsp_uart_read_byte_poll(bsp_uart_id_t id, uint8_t *out)
{
    if (id >= BSP_UART_COUNT || out == NULL) {
        return false;
    }
    USART_TypeDef *u = s_lines[id].usart;
    if ((u->SR & USART_SR_RXNE) == 0u) {
        return false;
    }
    *out = (uint8_t)u->DR;
    return true;
}

void bsp_uart_enable(bsp_uart_id_t id, bool enable)
{
    if (id >= BSP_UART_COUNT) {
        return;
    }
    bsp_uart_line_t *l = &s_lines[id];
    l->enabled = enable;
    if (enable) {
        gpio_set(l->tx_port, l->tx_pin, GPIO_MODE_OUTPUT_10MHZ | GPIO_CNF_OUT_AF_PUSHPULL);
        l->usart->CR1 |= USART_CR1_UE;
    } else {
        l->usart->CR1 &= ~USART_CR1_UE;
        gpio_set(l->tx_port, l->tx_pin, GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);
    }
}

void bsp_uart_set_line_k(bsp_uart_id_t id, bool high)
{
    if (id >= BSP_UART_COUNT) {
        return;
    }
    bsp_uart_line_t *l = &s_lines[id];
    const uint32_t mask = 1u << l->tx_pin;
    l->tx_port->BSRR = high ? mask : (mask << 16);
}

void bsp_uart_set_line_l(bsp_uart_id_t id, bool high)
{
    if (id >= BSP_UART_COUNT || s_lines[id].aux_port == NULL) {
        return;
    }
    bsp_uart_line_t *l = &s_lines[id];
    const uint32_t mask = 1u << l->aux_pin;
    l->aux_port->BSRR = high ? mask : (mask << 16);
}

void bsp_uart_flush_rx(bsp_uart_id_t id)
{
    if (id >= BSP_UART_COUNT) {
        return;
    }
    uint8_t dummy;
    while (bsp_uart_read_byte_poll(id, &dummy)) {
        /* вычитываем и отбрасываем всё, что накопилось в SR/DR */
    }
}

void bsp_uart_irq_handler(bsp_uart_id_t id)
{
    if (id >= BSP_UART_COUNT) {
        return;
    }
    USART_TypeDef *u = s_lines[id].usart;
    if ((u->SR & USART_SR_RXNE) != 0u) {
        const uint8_t b = (uint8_t)u->DR;
        if (s_lines[id].rx_cb != NULL) {
            s_lines[id].rx_cb(s_lines[id].rx_user, b);
        }
    }
    if ((u->SR & (USART_SR_ORE | USART_SR_FE | USART_SR_PE)) != 0u) {
        (void)u->DR; /* чтение DR сбрасывает флаги ошибок кадра/чётности/переполнения */
    }
}
