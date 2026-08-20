/*
 * bsp_spi.h — регистровый драйвер SPI1/SPI2 (master, 8 бит, software CS).
 *
 * Единственный текущий потребитель — storage/mx25l3233f.h (SPI NOR flash на
 * плате StarLine Sigma V2 S204, см. bsp/board_sigma_v2_s204.h). Модуль сам
 * не знает про команды флеш-чипа: он отдаёт наружу только байтовый
 * полудуплексный обмен + управление CS, а протокол флеша реализован в
 * storage/mx25l3233f.c поверх mx25l3233f_ops_t (аппаратно-независимо,
 * проверяется юнит-тестами на хосте с мок-реализацией этих операций).
 *
 * ARM-only: работает с регистрами STM32 напрямую, в хостовую сборку
 * (VCI_HOST_TESTS) не включается (см. firmware/CMakeLists.txt).
 */
#ifndef VCI_BSP_BSP_SPI_H
#define VCI_BSP_BSP_SPI_H

#include "core/vci_types.h"
#include "storage/mx25l3233f.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BSP_SPI1 = 0,
    BSP_SPI2 = 1,
    BSP_SPI_COUNT = 2,
} bsp_spi_id_t;

/* Настраивает пины (AF push-pull SCK/MOSI, floating input MISO) и регистры
 * SPI на 8 бит/master/CPOL=0,CPHA=0 (SPI mode 0 — стандартный режим для
 * серийных SPI NOR), делитель подобран на ~SPI_CLK около 9 МГц (в пределах
 * datasheet MX25L3233F, который допускает до 104/133 МГц, так что запас
 * большой и точный делитель некритичен). */
void bsp_spi_init(bsp_spi_id_t id);

/* Полудуплексный обмен одним байтом: пишет tx, возвращает принятый байт. */
uint8_t bsp_spi_transfer_byte(bsp_spi_id_t id, uint8_t tx);

/* Управление CS-линией флеш-памяти MX25L3233F (см. board_sigma_v2_s204.h,
 * BOARD_FLASH_CS_*). Отдельная функция, а не часть bsp_spi_id_t, так как CS
 * — обычный GPIO (программный chip-select), а не аппаратный NSS SPI. */
void bsp_spi_flash_cs_init(void);
void bsp_spi_flash_cs_select(bool select);

/* Готовая таблица операций mx25l3233f_ops_t, привязанная к SPI, заданному
 * в board_sigma_v2_s204.h (BOARD_FLASH_SPI) и bsp_spi_flash_cs_*(). Вызывать
 * после bsp_spi_init()/bsp_spi_flash_cs_init(). */
const mx25l3233f_ops_t *bsp_spi_flash_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* VCI_BSP_BSP_SPI_H */
