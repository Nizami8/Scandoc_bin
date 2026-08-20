/*
 * bsp.c — тактирование, распиновка, светодиоды.
 *
 * Полная карта пинов — docs/firmware/pinout.md. Здесь заведены группы,
 * общие для нескольких периферийных драйверов (порты, к которым привязаны
 * несколько разных функций), а специфичные для конкретной периферии биты
 * (например, режим AF для USART) настраивают сами bsp_uart.c/bsp_can.c при
 * инициализации — bsp_pins_init() отвечает только за базовую конфигурацию
 * направлений линий.
 *
 * Плата по умолчанию — ScanDoc Compact (см. bsp/board_scandoc_compact.h).
 * На ScanDoc Compact у STM32 всего один управляемый светодиод (WLED, PA2,
 * см. BOARD_GPIO_WLED_*) — в отличие от Sigma V2 S204, где ожидалось 4
 * отдельных LED (STATUS/ACTIVITY/USB/FAULT) на PC12-15. Чтобы не трогать
 * bsp_led_t/вызывающий код (task_supervisor.c, main.c рассчитывают на 4
 * логических индикатора), все 4 логических LED здесь программно сведены на
 * один физический WLED — см. s_led_pin ниже. Это осознанное упрощение,
 * TODO(hardware-validation)/TODO(product-decision): решить, нужна ли на
 * этой платой более тонкая индикация (например, разными паттернами мигания
 * одного LED) — сейчас bsp_led_set() разных «каналов» будет просто включать/
 * выключать один и тот же светодиод.
 */
#include "bsp/bsp.h"

#include "bsp/board_scandoc_compact.h"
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
    /* TODO(f446-port): реальная плата ScanDoc Compact использует HSE 16 МГц
     * (см. BOARD_HSE_HZ в board_scandoc_compact.h) и RCC/PLL с совершенно
     * другой раскладкой регистров (STM32F446, PLLM/PLLN/PLLP/PLLQ + PWR
     * voltage scaling), а не HSE 8 МГц + простой PLLMUL, как ниже для F1.
     * Код ниже оставлен как есть (соответствует stm32f105_regs.h/F1) —
     * полный порт тактирования на F446 не входит в объём текущей правки. */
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

    /* Единственный светодиод, подтверждённый схемой ScanDoc Compact —
     * WLED (PA2, лист CPU стр.2/2), см. board_scandoc_compact.h. Выход
     * push-pull 2 МГц, как и раньше для LED на Sigma V2 S204. */
    gpio_configure_pin(BOARD_GPIO_WLED_PORT, BOARD_GPIO_WLED_PIN,
                       GPIO_MODE_OUTPUT_2MHZ | GPIO_CNF_OUT_PUSHPULL);

    /* Остальные линии (UART/CAN/ADC/USB/SPI-flash/трансиверы) настраиваются
     * в соответствующих bsp_*_init(), чтобы драйвер периферии владел своей
     * конфигурацией целиком и мог её менять при SET_CONFIG/CONNECT. */
}

/* На ScanDoc Compact у STM32 только один физический светодиод (WLED, PA2).
 * Все 4 логических канала bsp_led_t сведены на этот один пин, чтобы не
 * переписывать вызывающий код (task_supervisor.c, main.c) — см. комментарий
 * в заголовке файла. */
static GPIO_TypeDef *const s_led_port = BOARD_GPIO_WLED_PORT;
static const uint32_t s_led_pin[BSP_LED_COUNT] = {
    BOARD_GPIO_WLED_PIN, /* BSP_LED_STATUS */
    BOARD_GPIO_WLED_PIN, /* BSP_LED_ACTIVITY */
    BOARD_GPIO_WLED_PIN, /* BSP_LED_USB */
    BOARD_GPIO_WLED_PIN, /* BSP_LED_FAULT */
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
