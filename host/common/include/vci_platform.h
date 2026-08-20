/*
 * vci_platform.h -- тонкий слой платформенных примитивов:
 *   * монотонные высокоточные метки времени (QueryPerformanceCounter /
 *     clock_gettime(CLOCK_MONOTONIC));
 *   * "стеночные" часы для привязки лога к календарному времени;
 *   * мьютексы;
 *   * идентификатор потока;
 *   * динамическая загрузка библиотек (для j2534shim).
 */
#ifndef VCI_PLATFORM_H
#define VCI_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Монотонное время в наносекундах от произвольной точки отсчёта. */
uint64_t vci_mono_ns(void);

/* Монотонное время в микросекундах (то же самое, округлённое). */
uint64_t vci_mono_us(void);

/* Календарное время UTC в наносекундах от эпохи Unix. */
uint64_t vci_wall_ns(void);

/* Форматирует календарное время в "YYYY-MM-DD HH:MM:SS.mmm" (UTC). */
void vci_format_wall(uint64_t wall_ns, char *buf, size_t buf_size);

/* Идентификатор текущего потока (для лога). */
uint32_t vci_thread_id(void);

/* Идентификатор текущего процесса (для имени файла лога). */
uint32_t vci_process_id(void);

void vci_sleep_ms(uint32_t ms);

/* ---------------- Мьютекс ---------------- */
typedef struct vci_mutex vci_mutex;

vci_mutex *vci_mutex_create(void);
void       vci_mutex_destroy(vci_mutex *m);
void       vci_mutex_lock(vci_mutex *m);
void       vci_mutex_unlock(vci_mutex *m);

/* ---------------- Поток ---------------- */
typedef struct vci_thread vci_thread;
typedef void *(*vci_thread_func)(void *arg);

/* Запускает поток. Возвращает NULL при ошибке. */
vci_thread *vci_thread_start(vci_thread_func fn, void *arg);
/* Ждёт завершения и освобождает ресурсы потока. */
void        vci_thread_join(vci_thread *th);

/* ---------------- Динамическая загрузка ---------------- */
typedef struct vci_dynlib vci_dynlib;

/* Возвращает NULL при ошибке; err (если не NULL) получает текст. */
vci_dynlib *vci_dynlib_open(const char *path, char *err, size_t err_size);
void       *vci_dynlib_sym(vci_dynlib *lib, const char *name);
void        vci_dynlib_close(vci_dynlib *lib);

/* ---------------- Пути ---------------- */
/* Каталог, в котором расположен исполняемый модуль (DLL/SO) текущего
 * кода. Пишет в buf, возвращает 0 при успехе. */
int vci_module_dir(char *buf, size_t buf_size);

/* Создаёт каталог (в т.ч. промежуточные). 0 при успехе. */
int vci_mkpath(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* VCI_PLATFORM_H */
