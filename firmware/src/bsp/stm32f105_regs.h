/*
 * stm32f105_regs.h — компактные регистровые определения STM32F105RCT6
 * (Cortex-M3, семейство Connectivity Line).
 *
 * Не претендует на полноту CMSIS-заголовка производителя: заведены только
 * периферийные блоки и биты, которые реально используются в драйверах bsp —
 * RCC, GPIO, AFIO, минимальный NVIC/SCB, DMA1/2, USART1/2/3, SPI1/2,
 * CAN1/CAN2 (bxCAN), TIM1..TIM4, ADC1/2, IWDG, USB OTG_FS (device core).
 *
 * Стиль — как в CMSIS: struct с volatile полями + define на базовый адрес,
 * приведённый к указателю на struct. Адреса и раскладка регистров взяты из
 * RM0008 «STM32F101/102/103/105/107 advanced ARM-based 32-bit MCUs»,
 * глава «Memory and bus architecture» + соответствующие главы периферии.
 *
 * ВНИМАНИЕ: перед использованием на реальной плате сверяйте критичные для
 * безопасности байты (особенно USB OTG_FS и bxCAN) с датащитом — здесь
 * заведено то, что нужно драйверам данного проекта, а не 100% регистров.
 */
#ifndef VCI_BSP_STM32F105_REGS_H
#define VCI_BSP_STM32F105_REGS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define __IO volatile

/* --------------------------------------------------------------------------
 * Cortex-M3: NVIC, SCB (минимальный набор для настройки прерываний и
 * системного сброса/фолтов).
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t ISER[8];
    uint32_t RESERVED0[24];
    __IO uint32_t ICER[8];
    uint32_t RESERVED1[24];
    __IO uint32_t ISPR[8];
    uint32_t RESERVED2[24];
    __IO uint32_t ICPR[8];
    uint32_t RESERVED3[24];
    __IO uint32_t IABR[8];
    uint32_t RESERVED4[56];
    __IO uint8_t IP[240];
    uint32_t RESERVED5[644];
    __IO uint32_t STIR;
} NVIC_TypeDef;
#define NVIC ((NVIC_TypeDef *)0xE000E100u)

static inline void NVIC_EnableIRQ(int32_t irqn)
{
    NVIC->ISER[(uint32_t)irqn >> 5] = 1u << ((uint32_t)irqn & 0x1Fu);
}

static inline void NVIC_SetPriority(int32_t irqn, uint32_t priority)
{
    NVIC->IP[irqn] = (uint8_t)((priority << 4) & 0xF0u);
}

/* Номера прерываний (IRQn) STM32F105/107 Connectivity Line — см. RM0008,
 * таблица векторов для connectivity line устройств. Нужны и для
 * NVIC_EnableIRQ(), и для порядка векторов в bsp/startup_stm32f105.c. */
typedef enum {
    IRQn_WWDG = 0,
    IRQn_PVD = 1,
    IRQn_TAMPER = 2,
    IRQn_RTC = 3,
    IRQn_FLASH = 4,
    IRQn_RCC = 5,
    IRQn_EXTI0 = 6,
    IRQn_EXTI1 = 7,
    IRQn_EXTI2 = 8,
    IRQn_EXTI3 = 9,
    IRQn_EXTI4 = 10,
    IRQn_DMA1_Channel1 = 11,
    IRQn_DMA1_Channel2 = 12,
    IRQn_DMA1_Channel3 = 13,
    IRQn_DMA1_Channel4 = 14,
    IRQn_DMA1_Channel5 = 15,
    IRQn_DMA1_Channel6 = 16,
    IRQn_DMA1_Channel7 = 17,
    IRQn_ADC1_2 = 18,
    IRQn_CAN1_TX = 19,
    IRQn_CAN1_RX0 = 20,
    IRQn_CAN1_RX1 = 21,
    IRQn_CAN1_SCE = 22,
    IRQn_EXTI9_5 = 23,
    IRQn_TIM1_BRK = 24,
    IRQn_TIM1_UP = 25,
    IRQn_TIM1_TRG_COM = 26,
    IRQn_TIM1_CC = 27,
    IRQn_TIM2 = 28,
    IRQn_TIM3 = 29,
    IRQn_TIM4 = 30,
    IRQn_I2C1_EV = 31,
    IRQn_I2C1_ER = 32,
    IRQn_I2C2_EV = 33,
    IRQn_I2C2_ER = 34,
    IRQn_SPI1 = 35,
    IRQn_SPI2 = 36,
    IRQn_USART1 = 37,
    IRQn_USART2 = 38,
    IRQn_USART3 = 39,
    IRQn_EXTI15_10 = 40,
    IRQn_RTCAlarm = 41,
    IRQn_OTG_FS_WKUP = 42,
    IRQn_TIM5 = 43,
    IRQn_SPI3 = 44,
    IRQn_UART4 = 45,
    IRQn_UART5 = 46,
    IRQn_TIM6 = 47,
    IRQn_TIM7 = 48,
    IRQn_DMA2_Channel1 = 49,
    IRQn_DMA2_Channel2 = 50,
    IRQn_DMA2_Channel3 = 51,
    IRQn_DMA2_Channel4 = 52,
    IRQn_DMA2_Channel5 = 53,
    IRQn_ETH = 54,
    IRQn_ETH_WKUP = 55,
    IRQn_CAN2_TX = 56,
    IRQn_CAN2_RX0 = 57,
    IRQn_CAN2_RX1 = 58,
    IRQn_CAN2_SCE = 59,
    IRQn_OTG_FS = 60,
    IRQn_COUNT = 61,
} IRQn_Type;

typedef struct {
    __IO uint32_t CPUID;
    __IO uint32_t ICSR;
    __IO uint32_t VTOR;
    __IO uint32_t AIRCR;
    __IO uint32_t SCR;
    __IO uint32_t CCR;
    __IO uint8_t SHP[12];
    __IO uint32_t SHCSR;
    __IO uint32_t CFSR;
    __IO uint32_t HFSR;
    __IO uint32_t DFSR;
    __IO uint32_t MMFAR;
    __IO uint32_t BFAR;
} SCB_TypeDef;
#define SCB ((SCB_TypeDef *)0xE000ED00u)

#define SCB_SHCSR_USGFAULTENA (1u << 18)
#define SCB_SHCSR_BUSFAULTENA (1u << 17)
#define SCB_SHCSR_MEMFAULTENA (1u << 16)
#define SCB_AIRCR_SYSRESETREQ (1u << 2)
#define SCB_AIRCR_VECTKEY (0x05FAu << 16)

/* --------------------------------------------------------------------------
 * RCC — Reset and Clock Control (Connectivity Line: доп. CFGR2 для PLL2/3).
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t CR;
    __IO uint32_t CFGR;
    __IO uint32_t CIR;
    __IO uint32_t APB2RSTR;
    __IO uint32_t APB1RSTR;
    __IO uint32_t AHBENR;
    __IO uint32_t APB2ENR;
    __IO uint32_t APB1ENR;
    __IO uint32_t BDCR;
    __IO uint32_t CSR;
    __IO uint32_t AHBSTR;
    __IO uint32_t CFGR2;
} RCC_TypeDef;
#define RCC ((RCC_TypeDef *)0x40021000u)

#define RCC_CR_HSEON (1u << 16)
#define RCC_CR_HSERDY (1u << 17)
#define RCC_CR_PLLON (1u << 24)
#define RCC_CR_PLLRDY (1u << 25)
#define RCC_CR_PLL2ON (1u << 26)
#define RCC_CR_PLL2RDY (1u << 27)
#define RCC_CR_PLL3ON (1u << 28)
#define RCC_CR_PLL3RDY (1u << 29)

#define RCC_CFGR_SW_HSI 0x0u
#define RCC_CFGR_SW_HSE 0x1u
#define RCC_CFGR_SW_PLL 0x2u
#define RCC_CFGR_SWS_MASK 0xCu
#define RCC_CFGR_SWS_PLL 0x8u
#define RCC_CFGR_HPRE_DIV1 (0x0u << 4)
#define RCC_CFGR_PPRE1_DIV2 (0x4u << 8)
#define RCC_CFGR_PPRE2_DIV1 (0x0u << 11)
#define RCC_CFGR_PLLSRC_PREDIV1 (1u << 16)
#define RCC_CFGR_PLLXTPRE (1u << 17)
#define RCC_CFGR_PLLMUL_9 (0x7u << 18)
#define RCC_CFGR_USBPRE (1u << 22) /* 0 = PLL/1.5 (48МГц из 72МГц), 1 = PLL/1 */

#define RCC_APB1ENR_TIM2EN (1u << 0)
#define RCC_APB1ENR_TIM3EN (1u << 1)
#define RCC_APB1ENR_TIM4EN (1u << 2)
#define RCC_APB1ENR_USART2EN (1u << 17)
#define RCC_APB1ENR_USART3EN (1u << 18)
#define RCC_APB1ENR_UART4EN (1u << 19)
#define RCC_APB1ENR_UART5EN (1u << 20)
#define RCC_APB1ENR_SPI2EN (1u << 14)
#define RCC_APB1ENR_SPI3EN (1u << 15)
#define RCC_APB1ENR_CAN1EN (1u << 25)
#define RCC_APB1ENR_CAN2EN (1u << 26)
#define RCC_APB1ENR_PWREN (1u << 28)

#define RCC_APB2ENR_AFIOEN (1u << 0)
#define RCC_APB2ENR_IOPAEN (1u << 2)
#define RCC_APB2ENR_IOPBEN (1u << 3)
#define RCC_APB2ENR_IOPCEN (1u << 4)
#define RCC_APB2ENR_IOPDEN (1u << 5)
#define RCC_APB2ENR_IOPEEN (1u << 6)
#define RCC_APB2ENR_ADC1EN (1u << 9)
#define RCC_APB2ENR_ADC2EN (1u << 10)
#define RCC_APB2ENR_TIM1EN (1u << 11)
#define RCC_APB2ENR_SPI1EN (1u << 12)
#define RCC_APB2ENR_USART1EN (1u << 14)

#define RCC_AHBENR_DMA1EN (1u << 0)
#define RCC_AHBENR_DMA2EN (1u << 1)
#define RCC_AHBENR_OTGFSEN (1u << 12)

/* --------------------------------------------------------------------------
 * GPIO + AFIO
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t CRL;
    __IO uint32_t CRH;
    __IO uint32_t IDR;
    __IO uint32_t ODR;
    __IO uint32_t BSRR;
    __IO uint32_t BRR;
    __IO uint32_t LCKR;
} GPIO_TypeDef;

#define GPIOA ((GPIO_TypeDef *)0x40010800u)
#define GPIOB ((GPIO_TypeDef *)0x40010C00u)
#define GPIOC ((GPIO_TypeDef *)0x40011000u)
#define GPIOD ((GPIO_TypeDef *)0x40011400u)
#define GPIOE ((GPIO_TypeDef *)0x40011800u)

/* Режимы CRL/CRH (4 бита на пин: MODE[1:0] + CNF[1:0]). */
#define GPIO_MODE_INPUT 0x0u
#define GPIO_MODE_OUTPUT_10MHZ 0x1u
#define GPIO_MODE_OUTPUT_2MHZ 0x2u
#define GPIO_MODE_OUTPUT_50MHZ 0x3u
#define GPIO_CNF_IN_ANALOG 0x0u
#define GPIO_CNF_IN_FLOATING 0x4u
#define GPIO_CNF_IN_PULL 0x8u
#define GPIO_CNF_OUT_PUSHPULL 0x0u
#define GPIO_CNF_OUT_OPENDRAIN 0x4u
#define GPIO_CNF_OUT_AF_PUSHPULL 0x8u
#define GPIO_CNF_OUT_AF_OPENDRAIN 0xCu

typedef struct {
    __IO uint32_t EVCR;
    __IO uint32_t MAPR;
    __IO uint32_t EXTICR[4];
    __IO uint32_t MAPR2;
} AFIO_TypeDef;
#define AFIO ((AFIO_TypeDef *)0x40010000u)

/* CAN1_REMAP[1:0] — биты 14:13 AFIO_MAPR (RM0008, §9.3.3/9.4.2, таблица 34):
 * 00 = RX/TX на PA11/PA12 (по умолчанию, но конфликтует с USB OTG_FS на этой
 * плате), 10 = RX/TX на PB8/PB9, 11 = PD0/PD1 (недоступно в 36-выводных
 * корпусах). Sigma V2 S204 использует USB на PA11/PA12, поэтому CAN1
 * переносим на PB8/PB9 — см. board_sigma_v2_s204.h. */
#define AFIO_MAPR_CAN1_REMAP_MASK (0x3u << 13)
#define AFIO_MAPR_CAN1_REMAP_PA11_PA12 (0x0u << 13)
#define AFIO_MAPR_CAN1_REMAP_PB8_PB9 (0x2u << 13)
#define AFIO_MAPR_CAN1_REMAP_PD0_PD1 (0x3u << 13)
#define AFIO_MAPR_CAN2_REMAP (1u << 22)
#define AFIO_MAPR_USART2_REMAP (1u << 3)
#define AFIO_MAPR_USART3_REMAP_PARTIAL (0x1u << 4)
#define AFIO_MAPR_SWJ_CFG_MASK (0x7u << 24)

/* --------------------------------------------------------------------------
 * DMA1/DMA2 (общий формат канала, DMA1 — 7 каналов, DMA2 — 5 каналов).
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t CCR;
    __IO uint32_t CNDTR;
    __IO uint32_t CPAR;
    __IO uint32_t CMAR;
    uint32_t RESERVED;
} DMA_Channel_TypeDef;

typedef struct {
    __IO uint32_t ISR;
    __IO uint32_t IFCR;
    DMA_Channel_TypeDef CH[7];
} DMA_TypeDef;

#define DMA1 ((DMA_TypeDef *)0x40020000u)
#define DMA2 ((DMA_TypeDef *)0x40020400u)

/* --------------------------------------------------------------------------
 * USART1/2/3
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t SR;
    __IO uint32_t DR;
    __IO uint32_t BRR;
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t CR3;
    __IO uint32_t GTPR;
} USART_TypeDef;

#define USART1 ((USART_TypeDef *)0x40013800u)
#define USART2 ((USART_TypeDef *)0x40004400u)
#define USART3 ((USART_TypeDef *)0x40004800u)
/* UART4/UART5 — Connectivity Line (STM32F105) добавляет их сверх USART1-3;
 * тот же регистровый формат (UART = USART без синхронного режима). Введены
 * для платы Scandoc Compact: L-линия там разведена на пару, соответствующую
 * аппаратному UART5 (см. bsp/board_scandoc_compact.h, docs/boards/scandoc_compact.md). */
#define UART4 ((USART_TypeDef *)0x40004C00u)
#define UART5 ((USART_TypeDef *)0x40005000u)

#define USART_SR_TXE (1u << 7)
#define USART_SR_TC (1u << 6)
#define USART_SR_RXNE (1u << 5)
#define USART_SR_ORE (1u << 3)
#define USART_SR_FE (1u << 1)
#define USART_SR_PE (1u << 0)

#define USART_CR1_UE (1u << 13)
#define USART_CR1_M_9BIT (1u << 12)
#define USART_CR1_PCE (1u << 10)
#define USART_CR1_PS_ODD (1u << 9)
#define USART_CR1_TXEIE (1u << 7)
#define USART_CR1_RXNEIE (1u << 5)
#define USART_CR1_TE (1u << 3)
#define USART_CR1_RE (1u << 2)

/* --------------------------------------------------------------------------
 * SPI1/SPI2 — используется для MX25L3233F (внешняя SPI NOR flash, лог/
 * хранилище прошивки). Заведены только регистры, нужные для полудуплексного
 * байтового обмена в режиме master + software CS (bsp/bsp_spi.c) — DMA и
 * I2S-режим этой периферии в проекте не используются.
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SR;
    __IO uint32_t DR;
    __IO uint32_t CRCPR;
    __IO uint32_t RXCRCR;
    __IO uint32_t TXCRCR;
    __IO uint32_t I2SCFGR;
    __IO uint32_t I2SPR;
} SPI_TypeDef;

#define SPI1 ((SPI_TypeDef *)0x40013000u)
#define SPI2 ((SPI_TypeDef *)0x40003800u)

#define SPI_CR1_BIDIMODE (1u << 15)
#define SPI_CR1_CRCEN (1u << 13)
#define SPI_CR1_DFF (1u << 11) /* 0 = 8 бит, 1 = 16 бит кадр данных */
#define SPI_CR1_SSM (1u << 9)  /* программный контроль NSS (мы держим CS на GPIO) */
#define SPI_CR1_SSI (1u << 8)
#define SPI_CR1_LSBFIRST (1u << 7)
#define SPI_CR1_SPE (1u << 6)
#define SPI_CR1_BR_SHIFT 3u /* BR[2:0]: делитель fPCLK — 000=/2 ... 111=/256 */
#define SPI_CR1_MSTR (1u << 2)
#define SPI_CR1_CPOL (1u << 1)
#define SPI_CR1_CPHA (1u << 0)

#define SPI_SR_BSY (1u << 7)
#define SPI_SR_OVR (1u << 6)
#define SPI_SR_MODF (1u << 5)
#define SPI_SR_TXE (1u << 1)
#define SPI_SR_RXNE (1u << 0)

/* --------------------------------------------------------------------------
 * bxCAN (CAN1/CAN2) — базовые регистры + мейлбоксы + фильтры.
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t TIR;
    __IO uint32_t TDTR;
    __IO uint32_t TDLR;
    __IO uint32_t TDHR;
} CAN_TxMailBox_TypeDef;

typedef struct {
    __IO uint32_t RIR;
    __IO uint32_t RDTR;
    __IO uint32_t RDLR;
    __IO uint32_t RDHR;
} CAN_RxFIFO_TypeDef;

typedef struct {
    __IO uint32_t FR1;
    __IO uint32_t FR2;
} CAN_FilterRegister_TypeDef;

typedef struct {
    __IO uint32_t MCR;
    __IO uint32_t MSR;
    __IO uint32_t TSR;
    __IO uint32_t RF0R;
    __IO uint32_t RF1R;
    __IO uint32_t IER;
    __IO uint32_t ESR;
    __IO uint32_t BTR;
    uint32_t RESERVED0[88];
    CAN_TxMailBox_TypeDef sTxMailBox[3];
    CAN_RxFIFO_TypeDef sFIFOMailBox[2];
    uint32_t RESERVED1[12];
    __IO uint32_t FMR;
    __IO uint32_t FM1R;
    uint32_t RESERVED2;
    __IO uint32_t FS1R;
    uint32_t RESERVED3;
    __IO uint32_t FFA1R;
    uint32_t RESERVED4;
    __IO uint32_t FA1R;
    uint32_t RESERVED5[8];
    CAN_FilterRegister_TypeDef sFilterRegister[28];
} CAN_TypeDef;

#define CAN1 ((CAN_TypeDef *)0x40006400u)
#define CAN2 ((CAN_TypeDef *)0x40006800u)

#define CAN_MCR_INRQ (1u << 0)
#define CAN_MCR_SLEEP (1u << 1)
#define CAN_MCR_ABOM (1u << 6)  /* автоматический выход из bus-off */
#define CAN_MCR_TTCM (1u << 7)  /* time-triggered CAN */

#define CAN_MSR_INAK (1u << 0)
#define CAN_MSR_SLAK (1u << 1)

#define CAN_ESR_BOFF (1u << 2)
#define CAN_ESR_EPVF (1u << 1)
#define CAN_ESR_EWGF (1u << 0)
#define CAN_ESR_LEC_MASK (0x7u << 4)

#define CAN_TIR_TXRQ (1u << 0)
#define CAN_TIR_IDE (1u << 2)
#define CAN_TIR_RTR (1u << 1)

#define CAN_RDTR_FMI_SHIFT 8u
#define CAN_RDTR_DLC_MASK 0xFu

#define CAN_FMR_FINIT (1u << 0)

/* --------------------------------------------------------------------------
 * TIM1 (advanced-control) / TIM2..4 (general purpose) — общий базовый набор
 * регистров, достаточный для генерации импульсов, input capture/output
 * compare и базового таймера отсчёта времени.
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SMCR;
    __IO uint32_t DIER;
    __IO uint32_t SR;
    __IO uint32_t EGR;
    __IO uint32_t CCMR1;
    __IO uint32_t CCMR2;
    __IO uint32_t CCER;
    __IO uint32_t CNT;
    __IO uint32_t PSC;
    __IO uint32_t ARR;
    __IO uint32_t RCR; /* только TIM1 */
    __IO uint32_t CCR1;
    __IO uint32_t CCR2;
    __IO uint32_t CCR3;
    __IO uint32_t CCR4;
    __IO uint32_t BDTR; /* только TIM1 */
    __IO uint32_t DCR;
    __IO uint32_t DMAR;
} TIM_TypeDef;

#define TIM1 ((TIM_TypeDef *)0x40012C00u)
#define TIM2 ((TIM_TypeDef *)0x40000000u)
#define TIM3 ((TIM_TypeDef *)0x40000400u)
#define TIM4 ((TIM_TypeDef *)0x40000800u)

#define TIM_CR1_CEN (1u << 0)
#define TIM_CR1_URS (1u << 2)
#define TIM_CR1_ARPE (1u << 7)
#define TIM_DIER_UIE (1u << 0)
#define TIM_DIER_CC1IE (1u << 1)
#define TIM_SR_UIF (1u << 0)
#define TIM_SR_CC1IF (1u << 1)
#define TIM_EGR_UG (1u << 0)
#define TIM_CCER_CC1E (1u << 0)
#define TIM_CCMR1_CC1S_INPUT_TI1 (0x1u << 0)
#define TIM_CCMR1_OC1M_PWM1 (0x6u << 4)
#define TIM_CCMR1_OC1PE (1u << 3)

/* --------------------------------------------------------------------------
 * ADC1/2
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t SR;
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SMPR1;
    __IO uint32_t SMPR2;
    __IO uint32_t JOFR1;
    __IO uint32_t JOFR2;
    __IO uint32_t JOFR3;
    __IO uint32_t JOFR4;
    __IO uint32_t HTR;
    __IO uint32_t LTR;
    __IO uint32_t SQR1;
    __IO uint32_t SQR2;
    __IO uint32_t SQR3;
    __IO uint32_t JSQR;
    __IO uint32_t JDR1;
    __IO uint32_t JDR2;
    __IO uint32_t JDR3;
    __IO uint32_t JDR4;
    __IO uint32_t DR;
} ADC_TypeDef;

#define ADC1 ((ADC_TypeDef *)0x40012400u)
#define ADC2 ((ADC_TypeDef *)0x40012800u)

#define ADC_CR2_ADON (1u << 0)
#define ADC_CR2_CONT (1u << 1)
#define ADC_CR2_CAL (1u << 2)
#define ADC_CR2_SWSTART (1u << 22)
#define ADC_CR2_EXTTRIG (1u << 20)
#define ADC_CR2_EXTSEL_SWSTART (0x7u << 17)
#define ADC_SR_EOC (1u << 1)

/* --------------------------------------------------------------------------
 * FLASH (только ACR — задержка чтения флеша при повышении SYSCLK).
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t ACR;
    __IO uint32_t KEYR;
    __IO uint32_t OPTKEYR;
    __IO uint32_t SR;
    __IO uint32_t CR;
    __IO uint32_t AR;
    uint32_t RESERVED;
    __IO uint32_t OBR;
    __IO uint32_t WRPR;
} FLASH_TypeDef;
#define FLASH ((FLASH_TypeDef *)0x40022000u)

#define FLASH_ACR_LATENCY_2 0x2u /* 2 wait states, нужно при SYSCLK 48..72 МГц */
#define FLASH_ACR_PRFTBE (1u << 4)

/* --------------------------------------------------------------------------
 * IWDG
 * ------------------------------------------------------------------------ */
typedef struct {
    __IO uint32_t KR;
    __IO uint32_t PR;
    __IO uint32_t RLR;
    __IO uint32_t SR;
} IWDG_TypeDef;
#define IWDG ((IWDG_TypeDef *)0x40003000u)

#define IWDG_KR_RELOAD 0xAAAAu
#define IWDG_KR_UNLOCK 0x5555u
#define IWDG_KR_START 0xCCCCu
#define IWDG_SR_PVU (1u << 0)
#define IWDG_SR_RVU (1u << 1)

/* --------------------------------------------------------------------------
 * USB OTG FS (device core). Полный OTG-контроллер, как на F105/107 (в
 * отличие от простого USB device FS у F103). Заведены только глобальные и
 * device-регистры плюс по 4 конечные точки IN/OUT — этого достаточно для
 * минимального CDC ACM стека (bsp_usb.c).
 * ------------------------------------------------------------------------ */
#define OTG_FS_BASE 0x50000000u

typedef struct {
    __IO uint32_t GOTGCTL;
    __IO uint32_t GOTGINT;
    __IO uint32_t GAHBCFG;
    __IO uint32_t GUSBCFG;
    __IO uint32_t GRSTCTL;
    __IO uint32_t GINTSTS;
    __IO uint32_t GINTMSK;
    __IO uint32_t GRXSTSR;
    __IO uint32_t GRXSTSP;
    __IO uint32_t GRXFSIZ;
    __IO uint32_t DIEPTXF0_HNPTXFSIZ;
    __IO uint32_t HNPTXSTS;
    uint32_t RESERVED0[2];
    __IO uint32_t GCCFG;
    __IO uint32_t CID;
    uint32_t RESERVED1[48];
    __IO uint32_t DIEPTXF[5];
} OTG_FS_GLOBAL_TypeDef;
#define OTG_FS_GLOBAL ((OTG_FS_GLOBAL_TypeDef *)(OTG_FS_BASE + 0x000u))

typedef struct {
    __IO uint32_t DCFG;
    __IO uint32_t DCTL;
    __IO uint32_t DSTS;
    uint32_t RESERVED0;
    __IO uint32_t DIEPMSK;
    __IO uint32_t DOEPMSK;
    __IO uint32_t DAINT;
    __IO uint32_t DAINTMSK;
    uint32_t RESERVED1[2];
    __IO uint32_t DVBUSDIS;
    __IO uint32_t DVBUSPULSE;
    uint32_t RESERVED2;
    __IO uint32_t DIEPEMPMSK;
} OTG_FS_DEVICE_TypeDef;
#define OTG_FS_DEVICE ((OTG_FS_DEVICE_TypeDef *)(OTG_FS_BASE + 0x800u))

typedef struct {
    __IO uint32_t DIEPCTL;
    uint32_t RESERVED0;
    __IO uint32_t DIEPINT;
    uint32_t RESERVED1;
    __IO uint32_t DIEPTSIZ;
    uint32_t RESERVED2;
    __IO uint32_t DTXFSTS;
    uint32_t RESERVED3;
} OTG_FS_INEP_TypeDef;
#define OTG_FS_INEP(n) ((OTG_FS_INEP_TypeDef *)(OTG_FS_BASE + 0x900u + (uint32_t)(n) * 0x20u))

typedef struct {
    __IO uint32_t DOEPCTL;
    uint32_t RESERVED0;
    __IO uint32_t DOEPINT;
    uint32_t RESERVED1;
    __IO uint32_t DOEPTSIZ;
    uint32_t RESERVED2[2];
} OTG_FS_OUTEP_TypeDef;
#define OTG_FS_OUTEP(n) ((OTG_FS_OUTEP_TypeDef *)(OTG_FS_BASE + 0xB00u + (uint32_t)(n) * 0x20u))

#define OTG_FS_PCGCCTL (*(__IO uint32_t *)(OTG_FS_BASE + 0xE00u))
/* FIFO конечной точки n — область, куда пишутся/читаются данные пакета. */
#define OTG_FS_FIFO(n) ((__IO uint32_t *)(OTG_FS_BASE + 0x1000u + (uint32_t)(n) * 0x1000u))

#define OTG_GAHBCFG_GINTMSK (1u << 0)
#define OTG_GUSBCFG_FDMOD (1u << 30) /* force device mode */
#define OTG_GUSBCFG_TRDT_SHIFT 10u
#define OTG_GRSTCTL_CSRST (1u << 0)
#define OTG_GRSTCTL_AHBIDL (1u << 31)
#define OTG_GCCFG_PWRDWN (1u << 16) /* включить трансиверы (без внешнего ULPI) */
#define OTG_GCCFG_VBUSBSEN (1u << 19)
#define OTG_GCCFG_NOVBUSSENS (1u << 21)

#define OTG_DCFG_DSPD_FS (0x3u) /* full-speed на встроенном трансивере */
#define OTG_DCTL_SDIS (1u << 1) /* soft disconnect */

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_STM32F105_REGS_H */
