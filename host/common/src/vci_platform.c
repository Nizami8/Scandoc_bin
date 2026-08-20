/*
 * vci_platform.c -- реализация платформенного слоя.
 * Один файл на обе платформы: ветвление по _WIN32.
 */
#include "vci_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <dlfcn.h>
#  include <pthread.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

/* ------------------------------------------------------------------ */
/* Время                                                               */
/* ------------------------------------------------------------------ */

#if defined(_WIN32)

static LARGE_INTEGER g_qpc_freq;
static int           g_qpc_ready = 0;

uint64_t vci_mono_ns(void)
{
    LARGE_INTEGER now;
    if (!g_qpc_ready) {
        QueryPerformanceFrequency(&g_qpc_freq);
        if (g_qpc_freq.QuadPart == 0) {
            g_qpc_freq.QuadPart = 1;
        }
        g_qpc_ready = 1;
    }
    QueryPerformanceCounter(&now);
    /* Раскладываем на целую и дробную части, чтобы не потерять точность
     * и не переполнить 64 бита при умножении на 1e9. */
    {
        uint64_t freq = (uint64_t)g_qpc_freq.QuadPart;
        uint64_t ticks = (uint64_t)now.QuadPart;
        uint64_t secs = ticks / freq;
        uint64_t rem  = ticks % freq;
        return secs * 1000000000ull + (rem * 1000000000ull) / freq;
    }
}

uint64_t vci_wall_ns(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    /* FILETIME: 100-нс интервалы с 1601-01-01. Смещение до эпохи Unix. */
    return (u.QuadPart - 116444736000000000ull) * 100ull;
}

uint32_t vci_thread_id(void) { return (uint32_t)GetCurrentThreadId(); }

uint32_t vci_process_id(void) { return (uint32_t)GetCurrentProcessId(); }

void vci_sleep_ms(uint32_t ms) { Sleep(ms); }

struct vci_mutex { CRITICAL_SECTION cs; };

vci_mutex *vci_mutex_create(void)
{
    vci_mutex *m = (vci_mutex *)calloc(1, sizeof(*m));
    if (m) InitializeCriticalSection(&m->cs);
    return m;
}
void vci_mutex_destroy(vci_mutex *m)
{
    if (!m) return;
    DeleteCriticalSection(&m->cs);
    free(m);
}
void vci_mutex_lock(vci_mutex *m)   { if (m) EnterCriticalSection(&m->cs); }
void vci_mutex_unlock(vci_mutex *m) { if (m) LeaveCriticalSection(&m->cs); }

struct vci_thread { HANDLE h; vci_thread_func fn; void *arg; };

static DWORD WINAPI win_thread_trampoline(LPVOID p)
{
    vci_thread *th = (vci_thread *)p;
    th->fn(th->arg);
    return 0;
}

vci_thread *vci_thread_start(vci_thread_func fn, void *arg)
{
    vci_thread *th = (vci_thread *)calloc(1, sizeof(*th));
    if (!th) return NULL;
    th->fn = fn;
    th->arg = arg;
    th->h = CreateThread(NULL, 0, win_thread_trampoline, th, 0, NULL);
    if (!th->h) { free(th); return NULL; }
    return th;
}

void vci_thread_join(vci_thread *th)
{
    if (!th) return;
    if (th->h) {
        WaitForSingleObject(th->h, INFINITE);
        CloseHandle(th->h);
    }
    free(th);
}

struct vci_dynlib { HMODULE h; };

vci_dynlib *vci_dynlib_open(const char *path, char *err, size_t err_size)
{
    HMODULE h;
    vci_dynlib *lib;
    if (!path || !*path) {
        if (err && err_size) snprintf(err, err_size, "путь к библиотеке не задан");
        return NULL;
    }
    h = LoadLibraryA(path);
    if (!h) {
        if (err && err_size)
            snprintf(err, err_size, "LoadLibrary('%s') failed, GetLastError=%lu",
                     path, (unsigned long)GetLastError());
        return NULL;
    }
    lib = (vci_dynlib *)calloc(1, sizeof(*lib));
    if (!lib) { FreeLibrary(h); return NULL; }
    lib->h = h;
    return lib;
}
void *vci_dynlib_sym(vci_dynlib *lib, const char *name)
{
    if (!lib || !name) return NULL;
    return (void *)GetProcAddress(lib->h, name);
}
void vci_dynlib_close(vci_dynlib *lib)
{
    if (!lib) return;
    FreeLibrary(lib->h);
    free(lib);
}

/* Заполняется в DllMain, см. j2534dll/src/dll_main.c */
extern void *vci_self_module_handle;

int vci_module_dir(char *buf, size_t buf_size)
{
    char path[1024];
    DWORD n;
    char *slash;
    n = GetModuleFileNameA((HMODULE)vci_self_module_handle, path, (DWORD)sizeof(path));
    if (n == 0 || n >= sizeof(path)) return -1;
    slash = strrchr(path, '\\');
    if (!slash) slash = strrchr(path, '/');
    if (slash) *slash = '\0';
    if (strlen(path) + 1 > buf_size) return -1;
    memcpy(buf, path, strlen(path) + 1);
    return 0;
}

int vci_mkpath(const char *path)
{
    char tmp[1024];
    size_t len, i;
    if (!path) return -1;
    len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);
    for (i = 1; i < len; i++) {
        if (tmp[i] == '\\' || tmp[i] == '/') {
            char c = tmp[i];
            tmp[i] = '\0';
            CreateDirectoryA(tmp, NULL);
            tmp[i] = c;
        }
    }
    CreateDirectoryA(tmp, NULL);
    return 0;
}

#else /* POSIX */

uint64_t vci_mono_ns(void)
{
    struct timespec ts;
#if defined(CLOCK_MONOTONIC_RAW)
    if (clock_gettime(CLOCK_MONOTONIC_RAW, &ts) != 0)
#endif
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t vci_wall_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint32_t vci_thread_id(void)
{
    /* pthread_t не обязан быть числом; берём его младшие биты --
     * для лога достаточно (нужна лишь различимость потоков). */
    pthread_t self = pthread_self();
    uintptr_t v = 0;
    memcpy(&v, &self, sizeof(v) < sizeof(self) ? sizeof(v) : sizeof(self));
    return (uint32_t)(v ^ (v >> 32));
}

uint32_t vci_process_id(void) { return (uint32_t)getpid(); }

void vci_sleep_ms(uint32_t ms)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&ts, NULL);
}

struct vci_mutex { pthread_mutex_t m; };

vci_mutex *vci_mutex_create(void)
{
    vci_mutex *m = (vci_mutex *)calloc(1, sizeof(*m));
    if (!m) return NULL;
    if (pthread_mutex_init(&m->m, NULL) != 0) { free(m); return NULL; }
    return m;
}
void vci_mutex_destroy(vci_mutex *m)
{
    if (!m) return;
    pthread_mutex_destroy(&m->m);
    free(m);
}
void vci_mutex_lock(vci_mutex *m)   { if (m) pthread_mutex_lock(&m->m); }
void vci_mutex_unlock(vci_mutex *m) { if (m) pthread_mutex_unlock(&m->m); }

struct vci_thread { pthread_t th; vci_thread_func fn; void *arg; };

static void *posix_thread_trampoline(void *p)
{
    vci_thread *th = (vci_thread *)p;
    th->fn(th->arg);
    return NULL;
}

vci_thread *vci_thread_start(vci_thread_func fn, void *arg)
{
    vci_thread *th = (vci_thread *)calloc(1, sizeof(*th));
    if (!th) return NULL;
    th->fn = fn;
    th->arg = arg;
    if (pthread_create(&th->th, NULL, posix_thread_trampoline, th) != 0) {
        free(th);
        return NULL;
    }
    return th;
}

void vci_thread_join(vci_thread *th)
{
    if (!th) return;
    pthread_join(th->th, NULL);
    free(th);
}

struct vci_dynlib { void *h; };

vci_dynlib *vci_dynlib_open(const char *path, char *err, size_t err_size)
{
    void *h;
    vci_dynlib *lib;
    if (!path || !*path) {
        if (err && err_size) snprintf(err, err_size, "путь к библиотеке не задан");
        return NULL;
    }
    h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        if (err && err_size) snprintf(err, err_size, "dlopen('%s'): %s", path, dlerror());
        return NULL;
    }
    lib = (vci_dynlib *)calloc(1, sizeof(*lib));
    if (!lib) { dlclose(h); return NULL; }
    lib->h = h;
    return lib;
}
void *vci_dynlib_sym(vci_dynlib *lib, const char *name)
{
    if (!lib || !name) return NULL;
    return dlsym(lib->h, name);
}
void vci_dynlib_close(vci_dynlib *lib)
{
    if (!lib) return;
    dlclose(lib->h);
    free(lib);
}

int vci_module_dir(char *buf, size_t buf_size)
{
#if defined(__linux__) || defined(__APPLE__)
    Dl_info info;
    char *slash;
    char path[1024];
    if (dladdr((void *)(uintptr_t)&vci_module_dir, &info) == 0 || !info.dli_fname) return -1;
    if (strlen(info.dli_fname) >= sizeof(path)) return -1;
    strcpy(path, info.dli_fname);
    slash = strrchr(path, '/');
    if (slash) *slash = '\0'; else strcpy(path, ".");
    if (strlen(path) + 1 > buf_size) return -1;
    strcpy(buf, path);
    return 0;
#else
    (void)buf; (void)buf_size;
    return -1;
#endif
}

int vci_mkpath(const char *path)
{
    char tmp[1024];
    size_t len, i;
    if (!path) return -1;
    len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);
    for (i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            mkdir(tmp, 0775);
            tmp[i] = '/';
        }
    }
    mkdir(tmp, 0775);
    return 0;
}

#endif /* _WIN32 */

uint64_t vci_mono_us(void) { return vci_mono_ns() / 1000ull; }

void vci_format_wall(uint64_t wall_ns, char *buf, size_t buf_size)
{
    time_t secs = (time_t)(wall_ns / 1000000000ull);
    unsigned msec = (unsigned)((wall_ns / 1000000ull) % 1000ull);
    struct tm tmv;
    if (!buf || buf_size == 0) return;
#if defined(_WIN32)
    gmtime_s(&tmv, &secs);
#else
    gmtime_r(&secs, &tmv);
#endif
    snprintf(buf, buf_size, "%04d-%02d-%02d %02d:%02d:%02d.%03u",
             tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, msec);
}
