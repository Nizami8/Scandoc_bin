/*
 * startup_stm32f105.c — таблица векторов и Reset_Handler для STM32F105RCT6.
 *
 * Почему .c, а не .s: таблицу векторов удобно и достаточно описать как
 * массив указателей на функции — компилятор сам разместит его в нужную
 * секцию (.isr_vector, см. stm32f105rct6.ld), а Reset_Handler написан на
 * Си (копирование .data/.bss — обычный цикл, без специфики ассемблера).
 * Начальный SP не нужно выставлять вручную: Cortex-M грузит его из первого
 * слова таблицы векторов аппаратно, до первой инструкции Reset_Handler.
 *
 * TODO(f446-port): реальная плата ScanDoc Compact (плата по умолчанию, см.
 * bsp/board_scandoc_compact.h) несёт STM32F446RG — Cortex-M4 с иным набором
 * системных исключений (в частности, порядок/состав НЕ отличается для
 * IRQn 0..60 относительно F1 Connectivity Line, они совпадают по RM0008 и
 * RM0390 для этого диапазона, но это не проверялось построково) и другим
 * стеком тактирования/FPU. Этот файл остаётся F1-специфичным
 * (STM32F105RCT6) до отдельного порта — см. docs/boards/scandoc_compact.md.
 */
#include <stdint.h>

#include "bsp/bsp_can.h"
#include "bsp/bsp_timer.h"
#include "bsp/bsp_uart.h"
#include "bsp/bsp_usb.h"

extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

extern int main(void);

void Reset_Handler(void);
static void Default_Handler(void);

/* Обработчики отказов реализованы в diag/fault.c (сохранение краш-дампа) —
 * здесь только объявления для таблицы векторов. */
void NMI_Handler(void) __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void SVC_Handler(void) __attribute__((weak, alias("Default_Handler")));
void DebugMon_Handler(void) __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void) __attribute__((weak, alias("Default_Handler")));

/* Периферийные обработчики без прикладной логики по умолчанию — слабые
 * псевдонимы Default_Handler; реально используемые переопределены ниже
 * (сильные символы автоматически «перекрывают» слабые псевдонимы линкером). */
#define WEAK_IRQ(name) void name(void) __attribute__((weak, alias("Default_Handler")))

WEAK_IRQ(WWDG_IRQHandler);
WEAK_IRQ(PVD_IRQHandler);
WEAK_IRQ(TAMPER_IRQHandler);
WEAK_IRQ(RTC_IRQHandler);
WEAK_IRQ(FLASH_IRQHandler);
WEAK_IRQ(RCC_IRQHandler);
WEAK_IRQ(EXTI0_IRQHandler);
WEAK_IRQ(EXTI1_IRQHandler);
WEAK_IRQ(EXTI2_IRQHandler);
WEAK_IRQ(EXTI3_IRQHandler);
WEAK_IRQ(EXTI4_IRQHandler);
WEAK_IRQ(DMA1_Channel1_IRQHandler);
WEAK_IRQ(DMA1_Channel2_IRQHandler);
WEAK_IRQ(DMA1_Channel3_IRQHandler);
WEAK_IRQ(DMA1_Channel4_IRQHandler);
WEAK_IRQ(DMA1_Channel5_IRQHandler);
WEAK_IRQ(DMA1_Channel6_IRQHandler);
WEAK_IRQ(DMA1_Channel7_IRQHandler);
WEAK_IRQ(ADC1_2_IRQHandler);
WEAK_IRQ(CAN1_TX_IRQHandler);
void CAN1_RX0_IRQHandler(void);
void CAN1_RX1_IRQHandler(void);
void CAN1_SCE_IRQHandler(void);
WEAK_IRQ(EXTI9_5_IRQHandler);
WEAK_IRQ(TIM1_BRK_IRQHandler);
WEAK_IRQ(TIM1_UP_IRQHandler);
WEAK_IRQ(TIM1_TRG_COM_IRQHandler);
WEAK_IRQ(TIM1_CC_IRQHandler);
void TIM2_IRQHandler(void);
WEAK_IRQ(TIM3_IRQHandler);
void TIM4_IRQHandler(void);
WEAK_IRQ(I2C1_EV_IRQHandler);
WEAK_IRQ(I2C1_ER_IRQHandler);
WEAK_IRQ(I2C2_EV_IRQHandler);
WEAK_IRQ(I2C2_ER_IRQHandler);
WEAK_IRQ(SPI1_IRQHandler);
WEAK_IRQ(SPI2_IRQHandler);
void USART1_IRQHandler(void);
/* USART2 на плате ScanDoc Compact НЕ используется как UART (PA2/PA3 —
 * цифровые сигналы WLED/RST_ESP, см. board_scandoc_compact.h) — оставлен
 * слабым обработчиком по умолчанию, в отличие от прежней распиновки
 * Sigma V2 S204. */
WEAK_IRQ(USART2_IRQHandler);
void USART3_IRQHandler(void);
WEAK_IRQ(EXTI15_10_IRQHandler);
WEAK_IRQ(RTCAlarm_IRQHandler);
WEAK_IRQ(OTG_FS_WKUP_IRQHandler);
WEAK_IRQ(TIM5_IRQHandler);
WEAK_IRQ(SPI3_IRQHandler);
WEAK_IRQ(UART4_IRQHandler); /* не используется на ScanDoc Compact */
void UART5_IRQHandler(void); /* L-line (BSP_UART3), см. board_scandoc_compact.h */
WEAK_IRQ(TIM6_IRQHandler);
WEAK_IRQ(TIM7_IRQHandler);
WEAK_IRQ(DMA2_Channel1_IRQHandler);
WEAK_IRQ(DMA2_Channel2_IRQHandler);
WEAK_IRQ(DMA2_Channel3_IRQHandler);
WEAK_IRQ(DMA2_Channel4_IRQHandler);
WEAK_IRQ(DMA2_Channel5_IRQHandler);
WEAK_IRQ(ETH_IRQHandler);
WEAK_IRQ(ETH_WKUP_IRQHandler);
WEAK_IRQ(CAN2_TX_IRQHandler);
void CAN2_RX0_IRQHandler(void);
void CAN2_RX1_IRQHandler(void);
void CAN2_SCE_IRQHandler(void);
void OTG_FS_IRQHandler(void);

/* Таблица векторов. Первый элемент — начальный SP, второй — Reset_Handler,
 * далее системные исключения Cortex-M3, затем 60 периферийных векторов в
 * порядке IRQn_Type (см. stm32f105_regs.h). Порядок и количество должны
 * точно совпадать с RM0008 таблицей 61 для STM32F105/107. */
__attribute__((section(".isr_vector"), used))
const void *g_isr_vector[] = {
    (void *)&_estack,
    (void *)&Reset_Handler,
    (void *)&NMI_Handler,
    (void *)&HardFault_Handler,
    (void *)&MemManage_Handler,
    (void *)&BusFault_Handler,
    (void *)&UsageFault_Handler,
    0, 0, 0, 0, /* зарезервировано */
    (void *)&SVC_Handler,
    (void *)&DebugMon_Handler,
    0, /* зарезервировано */
    (void *)&PendSV_Handler,
    (void *)&SysTick_Handler,
    /* --- Периферийные IRQ (IRQn 0..60) --- */
    (void *)&WWDG_IRQHandler,
    (void *)&PVD_IRQHandler,
    (void *)&TAMPER_IRQHandler,
    (void *)&RTC_IRQHandler,
    (void *)&FLASH_IRQHandler,
    (void *)&RCC_IRQHandler,
    (void *)&EXTI0_IRQHandler,
    (void *)&EXTI1_IRQHandler,
    (void *)&EXTI2_IRQHandler,
    (void *)&EXTI3_IRQHandler,
    (void *)&EXTI4_IRQHandler,
    (void *)&DMA1_Channel1_IRQHandler,
    (void *)&DMA1_Channel2_IRQHandler,
    (void *)&DMA1_Channel3_IRQHandler,
    (void *)&DMA1_Channel4_IRQHandler,
    (void *)&DMA1_Channel5_IRQHandler,
    (void *)&DMA1_Channel6_IRQHandler,
    (void *)&DMA1_Channel7_IRQHandler,
    (void *)&ADC1_2_IRQHandler,
    (void *)&CAN1_TX_IRQHandler,
    (void *)&CAN1_RX0_IRQHandler,
    (void *)&CAN1_RX1_IRQHandler,
    (void *)&CAN1_SCE_IRQHandler,
    (void *)&EXTI9_5_IRQHandler,
    (void *)&TIM1_BRK_IRQHandler,
    (void *)&TIM1_UP_IRQHandler,
    (void *)&TIM1_TRG_COM_IRQHandler,
    (void *)&TIM1_CC_IRQHandler,
    (void *)&TIM2_IRQHandler,
    (void *)&TIM3_IRQHandler,
    (void *)&TIM4_IRQHandler,
    (void *)&I2C1_EV_IRQHandler,
    (void *)&I2C1_ER_IRQHandler,
    (void *)&I2C2_EV_IRQHandler,
    (void *)&I2C2_ER_IRQHandler,
    (void *)&SPI1_IRQHandler,
    (void *)&SPI2_IRQHandler,
    (void *)&USART1_IRQHandler,
    (void *)&USART2_IRQHandler,
    (void *)&USART3_IRQHandler,
    (void *)&EXTI15_10_IRQHandler,
    (void *)&RTCAlarm_IRQHandler,
    (void *)&OTG_FS_WKUP_IRQHandler,
    (void *)&TIM5_IRQHandler,
    (void *)&SPI3_IRQHandler,
    (void *)&UART4_IRQHandler,
    (void *)&UART5_IRQHandler,
    (void *)&TIM6_IRQHandler,
    (void *)&TIM7_IRQHandler,
    (void *)&DMA2_Channel1_IRQHandler,
    (void *)&DMA2_Channel2_IRQHandler,
    (void *)&DMA2_Channel3_IRQHandler,
    (void *)&DMA2_Channel4_IRQHandler,
    (void *)&DMA2_Channel5_IRQHandler,
    (void *)&ETH_IRQHandler,
    (void *)&ETH_WKUP_IRQHandler,
    (void *)&CAN2_TX_IRQHandler,
    (void *)&CAN2_RX0_IRQHandler,
    (void *)&CAN2_RX1_IRQHandler,
    (void *)&CAN2_SCE_IRQHandler,
    (void *)&OTG_FS_IRQHandler,
};

static void Default_Handler(void)
{
    for (;;) {
        /* Необработанное прерывание/исключение — зависаем осознанно, чтобы
         * не продолжать работу в неопределённом состоянии; watchdog (см.
         * diag/watchdog.h), если запущен, перезапустит устройство. */
    }
}

/* --------------------------------------------------------------------------
 * «Клеевые» обработчики, вызывающие соответствующие bsp_*_irq_* функции.
 * ------------------------------------------------------------------------ */

void CAN1_RX0_IRQHandler(void) { bsp_can_irq_rx(BSP_CAN1, 0u); }
void CAN1_RX1_IRQHandler(void) { bsp_can_irq_rx(BSP_CAN1, 1u); }
void CAN1_SCE_IRQHandler(void) { bsp_can_irq_sce(BSP_CAN1); }

void CAN2_RX0_IRQHandler(void) { bsp_can_irq_rx(BSP_CAN2, 0u); }
void CAN2_RX1_IRQHandler(void) { bsp_can_irq_rx(BSP_CAN2, 1u); }
void CAN2_SCE_IRQHandler(void) { bsp_can_irq_sce(BSP_CAN2); }

void TIM2_IRQHandler(void) { bsp_timer_irq_update(); }
void TIM4_IRQHandler(void) { bsp_timer_irq_j1850(); }

/* Раскладка BSP_UART* -> физический USARTx/UARTx — см.
 * board_scandoc_compact.h: USART1 = хост-UART (BSP_UART2), USART3 = K-line
 * (BSP_UART1), UART5 = L-line (BSP_UART3). */
void USART1_IRQHandler(void) { bsp_uart_irq_handler(BSP_UART2); }
void USART3_IRQHandler(void) { bsp_uart_irq_handler(BSP_UART1); }
void UART5_IRQHandler(void) { bsp_uart_irq_handler(BSP_UART3); }

void OTG_FS_IRQHandler(void) { bsp_usb_irq_handler(); }

/* --------------------------------------------------------------------------
 * Точка входа после сброса.
 * ------------------------------------------------------------------------ */

void Reset_Handler(void)
{
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;
    while (dst < &_edata) {
        *dst++ = *src++;
    }

    dst = &_sbss;
    while (dst < &_ebss) {
        *dst++ = 0u;
    }

    /* Секция .noinit сознательно не трогается — см. diag/fault.h. */

    (void)main();

    for (;;) {
        /* main() не должен возвращаться (создаёт задачи и запускает
         * планировщик/суперцикл), но если это всё же произошло — не
         * пытаемся исполнять мусор за концом функции. */
    }
}
