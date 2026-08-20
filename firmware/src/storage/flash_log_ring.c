#include "storage/flash_log_ring.h"

#include <string.h>

bool flash_log_ring_init(flash_log_ring_t *ring, mx25l3233f_ctx_t *flash, uint32_t base_addr,
                         uint32_t region_size)
{
    if (ring == NULL || flash == NULL || region_size == 0u) {
        return false;
    }
    if ((base_addr % MX25L3233F_SECTOR_SIZE) != 0u || (region_size % MX25L3233F_SECTOR_SIZE) != 0u) {
        return false;
    }

    memset(ring, 0, sizeof(*ring));
    ring->flash = flash;
    ring->base_addr = base_addr;
    ring->region_size = region_size;
    return true;
}

/* Программирует накопленную страницу ring->page_buf по текущему
 * write_offset, стирая сектор, если страница — первая в этом секторе на
 * данном обороте кольца. После записи сдвигает write_offset на размер
 * страницы (с заворотом на начало региона). */
static void program_current_page(flash_log_ring_t *ring)
{
    if (ring->page_buf_len == 0u) {
        return;
    }

    const uint32_t addr = ring->base_addr + ring->write_offset;
    if ((ring->write_offset % MX25L3233F_SECTOR_SIZE) == 0u) {
        if (mx25l3233f_sector_erase(ring->flash, addr)) {
            ring->sectors_erased++;
        }
    }

    if (mx25l3233f_page_program(ring->flash, addr, ring->page_buf, ring->page_buf_len)) {
        ring->pages_programmed++;
    }

    ring->write_offset += MX25L3233F_PAGE_SIZE;
    if (ring->write_offset >= ring->region_size) {
        ring->write_offset = 0u;
        ring->wraps++;
    }
    ring->page_buf_len = 0u;
}

void flash_log_ring_write(void *user, const uint8_t *data, size_t len)
{
    flash_log_ring_t *ring = (flash_log_ring_t *)user;
    if (ring == NULL || data == NULL) {
        return;
    }

    size_t pos = 0u;
    while (pos < len) {
        const uint32_t space = MX25L3233F_PAGE_SIZE - ring->page_buf_len;
        const size_t remaining = len - pos;
        const uint32_t take = (uint32_t)((remaining < (size_t)space) ? remaining : (size_t)space);

        memcpy(&ring->page_buf[ring->page_buf_len], &data[pos], take);
        ring->page_buf_len += take;
        pos += take;
        ring->bytes_written += take;

        if (ring->page_buf_len == MX25L3233F_PAGE_SIZE) {
            program_current_page(ring);
        }
    }
}

void flash_log_ring_flush(flash_log_ring_t *ring)
{
    if (ring == NULL) {
        return;
    }
    program_current_page(ring);
}
