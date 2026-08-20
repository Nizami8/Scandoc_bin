/*
 * flash_log_ring.h — кольцевой сток бинарного журнала (log/logger.h) в SPI
 * NOR flash MX25L3233F на плате StarLine Sigma V2 S204.
 *
 * Идея: журнал (см. docs/firmware/log_format.md) пишется в область flash
 * фиксированного размера постранично (256 байт, ограничение MX25L3233F на
 * Page Program). Перед первой записью в очередной сектор (4 КиБ) сектор
 * стирается — это единственный способ повторно записать flash. При
 * достижении конца области указатель заворачивается на начало (циклический
 * лог, старые записи перезатираются новыми, как и во внутрикольцевом
 * SPSC-буфере в ОЗУ из log/logger.h, только на другом уровне — «диск», а не
 * ОЗУ). Модуль ничего не знает о формате TLV-записей логгера: он просто
 * буферизует и дописывает поток байт, которые в него передают —
 * flash_log_ring_write() имеет сигнатуру, совместимую с полем
 * logger_sinks_t.flash_write (log/logger.h), поэтому подключается туда как
 * есть (обёртка над контекстом — см. tasks/task_logger.c).
 *
 * Что этот модуль НЕ делает (сознательно, вне рамок текущей задачи):
 *  - не читает лог обратно в структурированном виде (для разбора накопленных
 *    записей после обесточивания устройства потребуется отдельный инструмент
 *    на хосте, работающий по тем же смещениям/формату TLV — TODO будущей
 *    задачи);
 *  - не отслеживает произвольные "дырки" от многократных перезаписей — это
 *    простой append-only кольцевой лог, а не файловая система.
 */
#ifndef VCI_STORAGE_FLASH_LOG_RING_H
#define VCI_STORAGE_FLASH_LOG_RING_H

#include "core/vci_types.h"
#include "storage/mx25l3233f.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    mx25l3233f_ctx_t *flash;
    uint32_t base_addr;   /* начало области лога во flash, кратно MX25L3233F_SECTOR_SIZE */
    uint32_t region_size; /* размер области, кратно MX25L3233F_SECTOR_SIZE */

    uint32_t write_offset; /* смещение от base_addr начала текущей (не полной) страницы */
    uint8_t page_buf[MX25L3233F_PAGE_SIZE];
    uint32_t page_buf_len;

    uint32_t bytes_written;
    uint32_t pages_programmed;
    uint32_t sectors_erased;
    uint32_t wraps; /* сколько раз указатель дошёл до конца региона и вернулся на начало */
} flash_log_ring_t;

/* base_addr/region_size должны быть кратны MX25L3233F_SECTOR_SIZE и не
 * выходить за пределы чипа (см. BOARD_FLASH_LOG_BASE_ADDR/REGION_SIZE в
 * board_sigma_v2_s204.h). flash должен быть уже инициализирован
 * (mx25l3233f_init). Возвращает false при некорректных параметрах. */
bool flash_log_ring_init(flash_log_ring_t *ring, mx25l3233f_ctx_t *flash, uint32_t base_addr,
                         uint32_t region_size);

/* Сигнатура совместима с logger_sinks_t.flash_write. user должен быть
 * указателем на flash_log_ring_t (см. tasks/task_logger.c). Буферизует
 * данные постранично; сектор стирается автоматически перед первой записью
 * в него в рамках текущего оборота кольца. */
void flash_log_ring_write(void *user, const uint8_t *data, size_t len);

/* Форсирует программирование накопленной неполной страницы (например, перед
 * плановым сбросом/выключением) — иначе последние <256 байт останутся
 * только в ОЗУ-буфере ring->page_buf до следующего заполнения страницы. */
void flash_log_ring_flush(flash_log_ring_t *ring);

#ifdef __cplusplus
}
#endif

#endif /* VCI_STORAGE_FLASH_LOG_RING_H */
