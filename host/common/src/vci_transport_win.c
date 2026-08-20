/*
 * vci_transport_win.c -- транспорт для Windows.
 *
 * serial: CreateFile("\\\\.\\COMn", FILE_FLAG_OVERLAPPED) + ReadFile/WriteFile
 *         с OVERLAPPED и ожиданием на событии; при таймауте -- CancelIo,
 *         чтобы не оставить "висящую" операцию на буфере вызывающего.
 * tcp:    Winsock2, неблокирующий сокет + select().
 *
 * COMMTIMEOUTS выставлены так, чтобы ReadFile возвращался немедленно
 * с тем, что есть: реальный таймаут обеспечивает WaitForSingleObject.
 */
#if defined(_WIN32)

#include "vci_transport.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct vci_transport {
    vci_transport_kind kind;
    HANDLE  h;              /* serial */
    SOCKET  sock;           /* tcp    */
    HANDLE  ev_read;
    HANDLE  ev_write;
    char    desc[320];
};

static int g_wsa_ready = 0;

static void ensure_wsa(void)
{
    if (!g_wsa_ready) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) g_wsa_ready = 1;
    }
}

/* "COM12" -> "\\\\.\\COM12"; путь, уже начинающийся с \\.\, не трогаем. */
static void normalize_com_path(const char *in, char *out, size_t out_size)
{
    if (in[0] == '\\' && in[1] == '\\') {
        snprintf(out, out_size, "%s", in);
    } else {
        snprintf(out, out_size, "\\\\.\\%s", in);
    }
}

static int open_serial(const vci_transport_cfg *cfg, vci_transport *t,
                       char *err, size_t err_size)
{
    char path[300];
    DCB dcb;
    COMMTIMEOUTS to;

    normalize_com_path(cfg->port, path, sizeof(path));
    t->h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                       OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (t->h == INVALID_HANDLE_VALUE) {
        if (err) snprintf(err, err_size, "CreateFile('%s') failed, GetLastError=%lu",
                          path, (unsigned long)GetLastError());
        return VCI_T_ERROR;
    }

    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(t->h, &dcb)) {
        if (err) snprintf(err, err_size, "GetCommState failed, GetLastError=%lu",
                          (unsigned long)GetLastError());
        CloseHandle(t->h);
        t->h = INVALID_HANDLE_VALUE;
        return VCI_T_ERROR;
    }
    dcb.BaudRate = cfg->baud ? cfg->baud : 921600;
    dcb.ByteSize = 8;
    dcb.Parity   = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary  = TRUE;
    dcb.fParity  = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl  = DTR_CONTROL_ENABLE;
    dcb.fRtsControl  = RTS_CONTROL_ENABLE;
    dcb.fOutX = FALSE;
    dcb.fInX  = FALSE;
    dcb.fAbortOnError = FALSE;
    if (!SetCommState(t->h, &dcb)) {
        if (err) snprintf(err, err_size, "SetCommState failed, GetLastError=%lu",
                          (unsigned long)GetLastError());
        CloseHandle(t->h);
        t->h = INVALID_HANDLE_VALUE;
        return VCI_T_ERROR;
    }

    /* Возвращаться сразу с тем, что уже пришло. */
    to.ReadIntervalTimeout         = MAXDWORD;
    to.ReadTotalTimeoutMultiplier  = 0;
    to.ReadTotalTimeoutConstant    = 0;
    to.WriteTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant   = 0;
    SetCommTimeouts(t->h, &to);

    SetupComm(t->h, 65536, 65536);
    PurgeComm(t->h, PURGE_RXCLEAR | PURGE_TXCLEAR | PURGE_RXABORT | PURGE_TXABORT);

    t->ev_read  = CreateEventA(NULL, TRUE, FALSE, NULL);
    t->ev_write = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!t->ev_read || !t->ev_write) {
        if (err) snprintf(err, err_size, "CreateEvent failed");
        return VCI_T_ERROR;
    }
    return VCI_T_OK;
}

static int open_tcp(const vci_transport_cfg *cfg, vci_transport *t,
                    char *err, size_t err_size)
{
    struct addrinfo hints, *res = NULL, *it;
    char portstr[16];
    int rc;
    u_long nb = 1;

    ensure_wsa();
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portstr, sizeof(portstr), "%u", (unsigned)cfg->tcp_port);
    rc = getaddrinfo(cfg->host, portstr, &hints, &res);
    if (rc != 0) {
        if (err) snprintf(err, err_size, "getaddrinfo('%s:%s') failed, rc=%d",
                          cfg->host, portstr, rc);
        return VCI_T_ERROR;
    }
    t->sock = INVALID_SOCKET;
    for (it = res; it; it = it->ai_next) {
        SOCKET s = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        if (connect(s, it->ai_addr, (int)it->ai_addrlen) == 0) { t->sock = s; break; }
        closesocket(s);
    }
    freeaddrinfo(res);
    if (t->sock == INVALID_SOCKET) {
        if (err) snprintf(err, err_size, "connect('%s:%s') failed, WSAGetLastError=%d",
                          cfg->host, portstr, WSAGetLastError());
        return VCI_T_ERROR;
    }
    {
        BOOL one = TRUE;
        setsockopt(t->sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
    }
    ioctlsocket(t->sock, FIONBIO, &nb);
    return VCI_T_OK;
}

int vci_transport_open(const vci_transport_cfg *cfg, vci_transport **out,
                       char *err, size_t err_size)
{
    vci_transport *t;
    int rc;

    if (!cfg || !out) return VCI_T_ERROR;
    *out = NULL;

    t = (vci_transport *)calloc(1, sizeof(*t));
    if (!t) return VCI_T_ERROR;
    t->kind = cfg->kind;
    t->h = INVALID_HANDLE_VALUE;
    t->sock = INVALID_SOCKET;

    if (cfg->kind == VCI_TRANSPORT_SERIAL) {
        rc = open_serial(cfg, t, err, err_size);
        snprintf(t->desc, sizeof(t->desc), "serial:%s@%u", cfg->port, (unsigned)cfg->baud);
    } else if (cfg->kind == VCI_TRANSPORT_TCP) {
        rc = open_tcp(cfg, t, err, err_size);
        snprintf(t->desc, sizeof(t->desc), "tcp:%s:%u", cfg->host, (unsigned)cfg->tcp_port);
    } else {
        if (err) snprintf(err, err_size, "тип транспорта не задан");
        rc = VCI_T_ERROR;
    }
    if (rc != VCI_T_OK) {
        vci_transport_close(t);
        return rc;
    }
    *out = t;
    return VCI_T_OK;
}

void vci_transport_close(vci_transport *t)
{
    if (!t) return;
    if (t->h != INVALID_HANDLE_VALUE) {
        CancelIo(t->h);
        CloseHandle(t->h);
    }
    if (t->sock != INVALID_SOCKET) closesocket(t->sock);
    if (t->ev_read)  CloseHandle(t->ev_read);
    if (t->ev_write) CloseHandle(t->ev_write);
    free(t);
}

static int serial_read(vci_transport *t, uint8_t *buf, size_t max,
                       uint32_t timeout_ms, size_t *got)
{
    OVERLAPPED ov;
    DWORD n = 0;
    BOOL ok;

    memset(&ov, 0, sizeof(ov));
    ResetEvent(t->ev_read);
    ov.hEvent = t->ev_read;

    ok = ReadFile(t->h, buf, (DWORD)max, &n, &ov);
    if (!ok) {
        DWORD e = GetLastError();
        if (e != ERROR_IO_PENDING) {
            return (e == ERROR_OPERATION_ABORTED) ? VCI_T_OK : VCI_T_CLOSED;
        }
        {
            DWORD w = WaitForSingleObject(t->ev_read, timeout_ms);
            if (w == WAIT_TIMEOUT) {
                CancelIo(t->h);
                /* Дожидаемся фактического завершения отменённой операции,
                 * иначе ядро может дописать в buf уже после выхода. */
                GetOverlappedResult(t->h, &ov, &n, TRUE);
                if (got) *got = (size_t)n;
                return VCI_T_OK;
            }
            if (w != WAIT_OBJECT_0) return VCI_T_ERROR;
            if (!GetOverlappedResult(t->h, &ov, &n, FALSE)) return VCI_T_CLOSED;
        }
    }
    if (got) *got = (size_t)n;
    return VCI_T_OK;
}

static int tcp_read(vci_transport *t, uint8_t *buf, size_t max,
                    uint32_t timeout_ms, size_t *got)
{
    fd_set rfds;
    struct timeval tv;
    int rc, n;

    FD_ZERO(&rfds);
    FD_SET(t->sock, &rfds);
    tv.tv_sec  = (long)(timeout_ms / 1000u);
    tv.tv_usec = (long)((timeout_ms % 1000u) * 1000u);
    rc = select(0, &rfds, NULL, NULL, &tv);
    if (rc == SOCKET_ERROR) return VCI_T_ERROR;
    if (rc == 0) return VCI_T_OK;

    n = recv(t->sock, (char *)buf, (int)max, 0);
    if (n == 0) return VCI_T_CLOSED;
    if (n == SOCKET_ERROR) {
        int e = WSAGetLastError();
        if (e == WSAEWOULDBLOCK) return VCI_T_OK;
        return VCI_T_ERROR;
    }
    if (got) *got = (size_t)n;
    return VCI_T_OK;
}

int vci_transport_read(vci_transport *t, uint8_t *buf, size_t max,
                       uint32_t timeout_ms, size_t *got)
{
    if (got) *got = 0;
    if (!t || !buf || max == 0) return VCI_T_ERROR;
    if (t->kind == VCI_TRANSPORT_SERIAL) return serial_read(t, buf, max, timeout_ms, got);
    if (t->kind == VCI_TRANSPORT_TCP)    return tcp_read(t, buf, max, timeout_ms, got);
    return VCI_T_ERROR;
}

static int serial_write(vci_transport *t, const uint8_t *buf, size_t len,
                        uint32_t timeout_ms)
{
    size_t sent = 0;
    while (sent < len) {
        OVERLAPPED ov;
        DWORD n = 0;
        BOOL ok;
        memset(&ov, 0, sizeof(ov));
        ResetEvent(t->ev_write);
        ov.hEvent = t->ev_write;
        ok = WriteFile(t->h, buf + sent, (DWORD)(len - sent), &n, &ov);
        if (!ok) {
            DWORD e = GetLastError();
            if (e != ERROR_IO_PENDING) return VCI_T_CLOSED;
            if (WaitForSingleObject(t->ev_write, timeout_ms) != WAIT_OBJECT_0) {
                CancelIo(t->h);
                GetOverlappedResult(t->h, &ov, &n, TRUE);
                return VCI_T_ERROR;
            }
            if (!GetOverlappedResult(t->h, &ov, &n, FALSE)) return VCI_T_CLOSED;
        }
        if (n == 0) return VCI_T_ERROR;
        sent += (size_t)n;
    }
    return VCI_T_OK;
}

static int tcp_write(vci_transport *t, const uint8_t *buf, size_t len,
                     uint32_t timeout_ms)
{
    size_t sent = 0;
    while (sent < len) {
        fd_set wfds;
        struct timeval tv;
        int rc, n;
        FD_ZERO(&wfds);
        FD_SET(t->sock, &wfds);
        tv.tv_sec  = (long)(timeout_ms / 1000u);
        tv.tv_usec = (long)((timeout_ms % 1000u) * 1000u);
        rc = select(0, NULL, &wfds, NULL, &tv);
        if (rc == SOCKET_ERROR) return VCI_T_ERROR;
        if (rc == 0) return VCI_T_ERROR;
        n = send(t->sock, (const char *)(buf + sent), (int)(len - sent), 0);
        if (n == SOCKET_ERROR) {
            int e = WSAGetLastError();
            if (e == WSAEWOULDBLOCK) continue;
            return VCI_T_CLOSED;
        }
        sent += (size_t)n;
    }
    return VCI_T_OK;
}

int vci_transport_write(vci_transport *t, const uint8_t *buf, size_t len,
                        uint32_t timeout_ms)
{
    if (!t || !buf) return VCI_T_ERROR;
    if (t->kind == VCI_TRANSPORT_SERIAL) return serial_write(t, buf, len, timeout_ms);
    if (t->kind == VCI_TRANSPORT_TCP)    return tcp_write(t, buf, len, timeout_ms);
    return VCI_T_ERROR;
}

void vci_transport_flush_input(vci_transport *t)
{
    if (!t) return;
    if (t->kind == VCI_TRANSPORT_SERIAL && t->h != INVALID_HANDLE_VALUE) {
        PurgeComm(t->h, PURGE_RXCLEAR | PURGE_RXABORT);
    } else if (t->kind == VCI_TRANSPORT_TCP && t->sock != INVALID_SOCKET) {
        uint8_t sink[512];
        for (;;) {
            int n = recv(t->sock, (char *)sink, (int)sizeof(sink), 0);
            if (n <= 0) break;
        }
    }
}

const char *vci_transport_describe(const vci_transport *t)
{
    return t ? t->desc : "(none)";
}

#endif /* _WIN32 */
