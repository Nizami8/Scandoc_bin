#include "bsp/bsp_spi.h"

#include "bsp/board_scandoc_compact.h"
#include "bsp/stm32f105_regs.h"

/* ScanDoc Compact (плата по умолчанию) не содержит SPI NOR flash — ни на
 * схеме CPU-платы, ни на схеме материнской платы MX25L3233F/аналог не
 * найдены (см. board_scandoc_compact.h, BOARD_HAS_SPI_FLASH). Поэтому все
 * BOARD_FLASH_* пины (существовавшие только для board_sigma_v2_s204.h)
 * здесь не определены, а флеш-специфичный код ниже собирается только для
 * платы, где BOARD_HAS_SPI_FLASH=1. bsp_spi_init()/bsp_spi_transfer_byte()
 * (общий байтовый обмен SPI) остаются доступны всегда — это просто регистры
 * периферии SPI1/SPI2, не привязанные к конкретному потребителю. */

#if BOARD_HAS_SPI_FLASH
static void gpio_set(GPIO_TypeDef *port, uint32_t pin, uint32_t mode_cnf)
{
    volatile uint32_t *reg = (pin < 8u) ? &port->CRL : &port->CRH;
    const uint32_t shift = (pin % 8u) * 4u;
    const uint32_t mask = 0xFu << shift;
    *reg = (*reg & ~mask) | ((mode_cnf & 0xFu) << shift);
}
#endif /* BOARD_HAS_SPI_FLASH — на ScanDoc Compact пины SPI не настраиваются вовсе */

static SPI_TypeDef *spi_reg(bsp_spi_id_t id)
{
    return (id == BSP_SPI1) ? SPI1 : SPI2;
}

void bsp_spi_init(bsp_spi_id_t id)
{
    if (id == BSP_SPI1) {
        RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
    } else {
        RCC->APB1ENR |= RCC_APB1ENR_SPI2EN;
    }

#if BOARD_HAS_SPI_FLASH
    /* На плате Sigma V2 S204 сейчас единственный потребитель SPI — MX25L3233F
     * на BOARD_FLASH_SPI (см. board_sigma_v2_s204.h), поэтому пины берём
     * оттуда напрямую, а не через параметр id (когда появится второе SPI-
     * устройство, стоит завести таблицу пинов по аналогии с bsp_uart.c).
     * На ScanDoc Compact (BOARD_HAS_SPI_FLASH=0) этих макросов нет в принципе
     * — SPI-периферия физически не разведена ни на один известный узел на
     * этой плате, поэтому настройка пинов здесь пропускается целиком. */
    gpio_set(BOARD_FLASH_SCK_PORT, BOARD_FLASH_SCK_PIN,
             GPIO_MODE_OUTPUT_50MHZ | GPIO_CNF_OUT_AF_PUSHPULL);
    gpio_set(BOARD_FLASH_MOSI_PORT, BOARD_FLASH_MOSI_PIN,
             GPIO_MODE_OUTPUT_50MHZ | GPIO_CNF_OUT_AF_PUSHPULL);
    gpio_set(BOARD_FLASH_MISO_PORT, BOARD_FLASH_MISO_PIN, GPIO_MODE_INPUT | GPIO_CNF_IN_FLOATING);
#endif /* BOARD_HAS_SPI_FLASH */

    SPI_TypeDef *s = spi_reg(id);
    s->CR1 = 0u; /* выключить перед перенастройкой */

    /* Master, software NSS (CS у нас — отдельный GPIO, см. bsp_spi_flash_cs_*),
     * SPI mode 0 (CPOL=0, CPHA=0 — оба бита уже 0), 8-битный кадр (DFF=0),
     * BR=010 -> fPCLK/8. Для SPI1/APB2=72 МГц это ~9 МГц — в пределах
     * datasheet MX25L3233F (до 104/133 МГц), точный делитель некритичен. */
    const uint32_t cr1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | (0x2u << SPI_CR1_BR_SHIFT);
    s->CR1 = cr1;
    s->CR1 |= SPI_CR1_SPE;
}

uint8_t bsp_spi_transfer_byte(bsp_spi_id_t id, uint8_t tx)
{
    SPI_TypeDef *s = spi_reg(id);
    while ((s->SR & SPI_SR_TXE) == 0u) {
        /* ждём освобождения буфера передатчика */
    }
    s->DR = tx;
    while ((s->SR & SPI_SR_RXNE) == 0u) {
        /* ждём принятый байт (полудуплекс — по одному такту передачи на приём) */
    }
    return (uint8_t)s->DR;
}

#if BOARD_HAS_SPI_FLASH

void bsp_spi_flash_cs_init(void)
{
    gpio_set(BOARD_FLASH_CS_PORT, BOARD_FLASH_CS_PIN, GPIO_MODE_OUTPUT_50MHZ | GPIO_CNF_OUT_PUSHPULL);
    bsp_spi_flash_cs_select(false); /* по умолчанию не выбран (CS активен по низкому уровню) */
}

void bsp_spi_flash_cs_select(bool select)
{
    const uint32_t mask = 1u << BOARD_FLASH_CS_PIN;
    /* CS активен по низкому уровню: select=true -> тянем в 0 (старшая половина BSRR). */
    BOARD_FLASH_CS_PORT->BSRR = select ? (mask << 16) : mask;
}

static void flash_ops_cs_select(void *user, bool select)
{
    (void)user;
    bsp_spi_flash_cs_select(select);
}

static uint8_t flash_ops_transfer_byte(void *user, uint8_t tx)
{
    (void)user;
    return bsp_spi_transfer_byte(BSP_SPI1, tx); /* BOARD_FLASH_SPI == SPI1 на этой плате */
}

static const mx25l3233f_ops_t s_flash_ops = {
    .cs_select = flash_ops_cs_select,
    .transfer_byte = flash_ops_transfer_byte,
    .user = NULL,
};

const mx25l3233f_ops_t *bsp_spi_flash_ops(void)
{
    return &s_flash_ops;
}

#else /* !BOARD_HAS_SPI_FLASH — ScanDoc Compact: SPI NOR не найдена на схеме */

void bsp_spi_flash_cs_init(void)
{
    /* нет флеш-чипа на этой плате — ничего конфигурировать не требуется */
}

void bsp_spi_flash_cs_select(bool select)
{
    (void)select;
}

const mx25l3233f_ops_t *bsp_spi_flash_ops(void)
{
    return NULL; /* main.c обязан проверять BOARD_HAS_SPI_FLASH перед использованием */
}

#endif /* BOARD_HAS_SPI_FLASH */
