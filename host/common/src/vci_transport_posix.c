/*
 * vci_transport_posix.c -- транспорт для POSIX (Linux/macOS).
 * serial: termios в "сыром" режиме; tcp: обычный blocking socket + poll().
 * Оба варианта используют poll() для реализации таймаутов.
 */
#if !defined(_WIN32)

#include "vci_transport.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>

struct vci_transport {
    vci_transport_kind kind;
    int  fd;
    char desc[320];
};

static speed_t baud_to_speed(uint32_t baud)
{
    switch (baud) {
    case 9600:   return B9600;
    case 19200:  return B19200;
    case 38400:  return B38400;
    case 57600:  return B57600;
    case 115200: return B115200;
    case 230400: return B230400;
#ifdef B460800
    case 460800: return B460800;
#endif
#ifdef B921600
    case 921600: return B921600;
#endif
#ifdef B1000000
    case 1000000: return B1000000;
#endif
#ifdef B2000000
    case 2000000: return B2000000;
#endif
    default: return 0;
    }
}

static int open_serial(const vci_transport_cfg *cfg, int *out_fd,
                       char *err, size_t err_size)
{
    int fd;
    struct termios tio;
    speed_t sp;

    fd = open(cfg->port, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        if (err) snprintf(err, err_size, "open('%s'): %s", cfg->port, strerror(errno));
        return VCI_T_ERROR;
    }
    if (tcgetattr(fd, &tio) != 0) {
        /* Может быть не-tty (например, обычный файл или сокетпара в тестах):
         * это допустимо, просто не настраиваем termios. */
        *out_fd = fd;
        return VCI_T_OK;
    }
    cfmakeraw(&tio);
    tio.c_cflag |= (CLOCAL | CREAD);
    tio.c_cflag &= (unsigned)~CRTSCTS;
    tio.c_cflag &= (unsigned)~CSTOPB;
    tio.c_cflag &= (unsigned)~PARENB;
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    sp = baud_to_speed(cfg->baud);
    if (sp != 0) {
        cfsetispeed(&tio, sp);
        cfsetospeed(&tio, sp);
    }
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        if (err) snprintf(err, err_size, "tcsetattr('%s'): %s", cfg->port, strerror(errno));
        close(fd);
        return VCI_T_ERROR;
    }
    tcflush(fd, TCIOFLUSH);
    *out_fd = fd;
    return VCI_T_OK;
}

static int open_tcp(const vci_transport_cfg *cfg, int *out_fd,
                    char *err, size_t err_size)
{
    struct addrinfo hints, *res = NULL, *it;
    char portstr[16];
    int rc, fd = -1;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portstr, sizeof(portstr), "%u", (unsigned)cfg->tcp_port);
    rc = getaddrinfo(cfg->host, portstr, &hints, &res);
    if (rc != 0) {
        if (err) snprintf(err, err_size, "getaddrinfo('%s:%s'): %s",
                          cfg->host, portstr, gai_strerror(rc));
        return VCI_T_ERROR;
    }
    for (it = res; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) {
        if (err) snprintf(err, err_size, "connect('%s:%s'): %s",
                          cfg->host, portstr, strerror(errno));
        return VCI_T_ERROR;
    }
    {
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    *out_fd = fd;
    return VCI_T_OK;
}

int vci_transport_open(const vci_transport_cfg *cfg, vci_transport **out,
                       char *err, size_t err_size)
{
    vci_transport *t;
    int fd = -1, rc;

    if (!cfg || !out) return VCI_T_ERROR;
    *out = NULL;

    if (cfg->kind == VCI_TRANSPORT_SERIAL) {
        rc = open_serial(cfg, &fd, err, err_size);
    } else if (cfg->kind == VCI_TRANSPORT_TCP) {
        rc = open_tcp(cfg, &fd, err, err_size);
    } else {
        if (err) snprintf(err, err_size, "тип транспорта не задан");
        return VCI_T_ERROR;
    }
    if (rc != VCI_T_OK) return rc;

    t = (vci_transport *)calloc(1, sizeof(*t));
    if (!t) { close(fd); return VCI_T_ERROR; }
    t->kind = cfg->kind;
    t->fd = fd;
    if (cfg->kind == VCI_TRANSPORT_SERIAL) {
        snprintf(t->desc, sizeof(t->desc), "serial:%s@%u", cfg->port, (unsigned)cfg->baud);
    } else {
        snprintf(t->desc, sizeof(t->desc), "tcp:%s:%u", cfg->host, (unsigned)cfg->tcp_port);
    }
    *out = t;
    return VCI_T_OK;
}

void vci_transport_close(vci_transport *t)
{
    if (!t) return;
    if (t->fd >= 0) close(t->fd);
    free(t);
}

int vci_transport_read(vci_transport *t, uint8_t *buf, size_t max,
                       uint32_t timeout_ms, size_t *got)
{
    struct pollfd pfd;
    int rc;
    ssize_t n;

    if (got) *got = 0;
    if (!t || t->fd < 0 || !buf || max == 0) return VCI_T_ERROR;

    pfd.fd = t->fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    rc = poll(&pfd, 1, (int)timeout_ms);
    if (rc < 0) {
        if (errno == EINTR) return VCI_T_OK;   /* вызывающий повторит */
        return VCI_T_ERROR;
    }
    if (rc == 0) return VCI_T_OK;              /* таймаут, данных нет */

    if (pfd.revents & (POLLERR | POLLNVAL)) return VCI_T_CLOSED;

    n = read(t->fd, buf, max);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return VCI_T_OK;
        if (errno == EIO && t->kind == VCI_TRANSPORT_SERIAL) return VCI_T_CLOSED;
        return VCI_T_ERROR;
    }
    if (n == 0) {
        /* EOF на сокете или закрытый pty-мастер. */
        return (pfd.revents & POLLHUP) ? VCI_T_CLOSED : VCI_T_OK;
    }
    if (got) *got = (size_t)n;
    return VCI_T_OK;
}

int vci_transport_write(vci_transport *t, const uint8_t *buf, size_t len,
                        uint32_t timeout_ms)
{
    size_t sent = 0;
    if (!t || t->fd < 0 || !buf) return VCI_T_ERROR;

    while (sent < len) {
        struct pollfd pfd;
        ssize_t n;
        pfd.fd = t->fd;
        pfd.events = POLLOUT;
        pfd.revents = 0;
        {
            int rc = poll(&pfd, 1, (int)timeout_ms);
            if (rc < 0) {
                if (errno == EINTR) continue;
                return VCI_T_ERROR;
            }
            if (rc == 0) return VCI_T_ERROR;   /* не смогли отдать вовремя */
        }
        n = write(t->fd, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
            if (errno == EPIPE) return VCI_T_CLOSED;
            return VCI_T_ERROR;
        }
        sent += (size_t)n;
    }
    return VCI_T_OK;
}

void vci_transport_flush_input(vci_transport *t)
{
    uint8_t sink[512];
    if (!t || t->fd < 0) return;
    if (t->kind == VCI_TRANSPORT_SERIAL) {
        tcflush(t->fd, TCIFLUSH);
    }
    /* Дочитываем всё, что уже успело попасть в буфер процесса. */
    for (;;) {
        ssize_t n = read(t->fd, sink, sizeof(sink));
        if (n <= 0) break;
    }
}

const char *vci_transport_describe(const vci_transport *t)
{
    return t ? t->desc : "(none)";
}

#endif /* !_WIN32 */
