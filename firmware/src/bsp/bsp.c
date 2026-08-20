/*
 * bsp.c — тактирование, распиновка, светодиоды.
 *
 * Полная карта пинов — docs/firmware/pinout.md. Здесь заведены группы,
 * общие для нескольких периферийных драйверов (порты, к которым привязаны
 * несколько разных функций), а специфичные для конкретной периферии биты
 * (например, режим AF для USART) настраивают сами bsp_uart.c/bsp_can.c при
 * инициализации — bsp_pins_init() отвечает только за базовую конфигурацию
 * направлений линий.
 */
#include "bsp/bsp.h"

#include "bsp/board_sigma_v2_s204.h"
#include "bsp/stm32f105_regs.h"

/* Тайм-аут ожидания готовности HSE/PLL в «попытках чтения флага» — конечное
 * число, а не бесконечный цикл, чтобы отказ кварца не подвешивал прошивку
 * насмерть (после тайм-аута остаёмся на HSI, чтобы IWDG/USB хотя бы могли
 * сообщить о проблеме через доступные средства). */
#define BSP_CLOCK_WAIT_ATTEMPTS 100000u

static bool wait_flag_set(volatile uint32_t *reg, uint32_t mask)
{
    for (uint32_t i = 0; i < BSP_CLOCK_WAIT_ATTEMPTS; ++i) {
        if ((*reg & mask) != 0u) {
            return true;
        }
    }
    return false;
}

void bsp_clock_init(void)
{
    /* 1) Запускаем внешний кварц 8 МГц. */
    RCC->CR |= RCC_CR_HSEON;
    if (!wait_flag_set(&RCC->CR, RCC_CR_HSERDY)) {
        return; /* останемся на встроенном HSI ~8 МГц — лучше так, чем зависнуть */
    }

    /* 2) Задержка флеша: обязательна ПЕРЕД переключением на 72 МГц. */
    FLASH->ACR = FLASH_ACR_PRFTBE | FLASH_ACR_LATENCY_2;

    /* 3) Делители шин: AHB=SYSCLK, APB1=SYSCLK/2 (макс. 36 МГц), APB2=SYSCLK. */
    RCC->CFGR = (RCC->CFGR & ~(0xFu << 4 | 0x7u << 8 | 0x7u << 11)) | RCC_CFGR_HPRE_DIV1 |
                RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1;

    /* 4) PLL: источник HSE без предделителя, умножение x9 -> 8*9=72 МГц.
     *    USBPRE оставляем 0 (PLL/1.5), тогда USB OTG FS получит ровно 48 МГц —
     *    это самый простой путь получить точные 48 МГц без PLL2/PLL3 (которые
     *    нужны, только если бы HSE был другой частоты). */
    RCC->CFGR = (RCC->CFGR & ~(0x1u << 16 | 0x1u << 17 | 0xFu << 18)) |
                RCC_CFGR_PLLSRC_PREDIV1 | RCC_CFGR_PLLMUL_9;
    RCC->CFGR &= ~RCC_CFGR_USBPRE; /* 0 = /1.5 */

    RCC->CR |= RCC_CR_PLLON;
    if (!wait_flag_set(&RCC->CR, RCC_CR_PLLRDY)) {
        return;
    }

    /* 5) Переключаемся на PLL и ждём подтверждения по SWS. */
    RCC->CFGR = (RCC->CFGR & ~0x3u) | RCC_CFGR_SW_PLL;
    for (uint32_t i = 0; i < BSP_CLOCK_WAIT_ATTEMPTS; ++i) {
        if ((RCC->CFGR & RCC_CFGR_SWS_MASK) == RCC_CFGR_SWS_PLL) {
            break;
        }
    }
}

/* Настраивает один пин порта на заданный режим/конфигурацию (см. константы
 * GPIO_MODE_... и GPIO_CNF_... в stm32f105_regs.h). pin — номер 0..15. */
static void gpio_configure_pin(GPIO_TypeDef *port, uint32_t pin, uint32_t mode_cnf)
{
    volatile uint32_t *reg = (pin < 8u) ? &port->CRL : &port->CRH;
    const uint32_t shift = (pin % 8u) * 4u;
    const uint32_t mask = 0xFu << shift;
    *reg = (*reg & ~mask) | ((mode_cnf & 0xFu) << shift);
}

void bsp_pins_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN | RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN |
                    RCC_APB2ENR_IOPCEN | RCC_APB2ENR_IOPDEN | RCC_APB2ENR_IOPEEN;

    /* Светодиоды — выходы push-pull 2 МГц (пины из board_sigma_v2_s204.h,
     * TODO(hardware-validation) — не подтверждены для Sigma V2 S204). Здесь
     * только режим линии; сами номера пинов закреплены в одном месте с
     * остальной распиновкой платы. */
    gpio_configure_pin(BOARD_LED_FAULT_PORT, BOARD_LED_FAULT_PIN,
                       GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);
    gpio_configure_pin(BOARD_LED_STATUS_PORT, BOARD_LED_STATUS_PIN,
                       GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);
    gpio_configure_pin(BOARD_LED_ACTIVITY_PORT, BOARD_LED_ACTIVITY_PIN,
                       GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);
    gpio_configure_pin(BOARD_LED_USB_PORT, BOARD_LED_USB_PIN,
                       GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);

    /* Остальные линии (UART/CAN/ADC/USB/SPI-flash/трансиверы) настраиваются
     * в соответствующих bsp_*_init(), чтобы драйвер периферии владел своей
     * конфигурацией целиком и мог её менять при SET_CONFIG/CONNECT. */
}

/* Все светодиоды на этой плате — порт GPIOC (см. board_sigma_v2_s204.h);
 * если реальная плата Sigma V2 S204 разведёт их иначе, потребуется убрать
 * допущение единого порта здесь и хранить порт вместе с пином на LED. */
static GPIO_TypeDef *const s_led_port = GPIOC;
static const uint32_t s_led_pin[BSP_LED_COUNT] = {
    BOARD_LED_STATUS_PIN,
    BOARD_LED_ACTIVITY_PIN,
    BOARD_LED_USB_PIN,
    BOARD_LED_FAULT_PIN,
};

void bsp_led_init(void)
{
    for (uint32_t i = 0; i < BSP_LED_COUNT; ++i) {
        s_led_port->BSRR = (1u << s_led_pin[i]) << 16; /* сброс = погашен (активный низкий не используем) */
    }
}

void bsp_led_set(bsp_led_t led, bool on)
{
    if (led >= BSP_LED_COUNT) {
        return;
    }
    const uint32_t mask = 1u << s_led_pin[led];
    s_led_port->BSRR = on ? mask : (mask << 16);
}

void bsp_led_toggle(bsp_led_t led)
{
    if (led >= BSP_LED_COUNT) {
        return;
    }
    s_led_port->ODR ^= (1u << s_led_pin[led]);
}

void bsp_system_reset(void)
{
    SCB->AIRCR = SCB_AIRCR_VECTKEY | SCB_AIRCR_SYSRESETREQ;
    for (;;) {
        /* NVIC_SystemReset() не возвращается; ждём физического сброса. */
    }
}

void bsp_get_unique_id(uint8_t out[12])
{
    const uint8_t *uid = (const uint8_t *)0x1FFFF7E8u;
    for (uint32_t i = 0; i < 12u; ++i) {
        out[i] = uid[i];
    }
}
