#include "xl_socket.h"

#include <string.h>

#ifdef _WIN32

#ifdef XL_NO_WINDOWS_HEADERS
#include "xl_windows.h"
#else
#include <bcrypt.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

typedef int address_size;
#define close_socket closesocket
#define NO_SIGNAL 0

static int start_network(void) {
    static int is_started = 0;
    WSADATA data;
    if (!is_started) {
        is_started = WSAStartup(0x0202, &data) == 0;
    }
    return is_started;
}

static int never_wait(intptr_t handle) {
    u_long yes = 1;
    /* Otherwise a player who went away makes the next receive fail. */
    DWORD no = 0;
    DWORD size = 0;
    WSAIoctl((SOCKET)handle, 0x9800000cU, &no, sizeof no, 0, 0, &size, 0, 0);
    return ioctlsocket((SOCKET)handle, (long)0x8004667eU, &yes) == 0;
}

/* One that is too large is not for us, and there may be others behind it. */
static int was_too_large(void) {
    return WSAGetLastError() == 10040;
}

/* Nothing is wrong, it only has to be tried again. */
static int is_too_early(void) {
    const int error = WSAGetLastError();
    return error == 10035 || error == 10036 || error == 10057;
}

uint64_t xl_clock(void) {
    return GetTickCount64();
}

int xl_random(void *out, size_t size) {
    return BCryptGenRandom(0, (unsigned char *)out, (unsigned long)size, 2) == 0;
}

#else

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

typedef int SOCKET;
typedef socklen_t address_size;
#define INVALID_SOCKET (-1)
#define close_socket close
#define NO_SIGNAL MSG_NOSIGNAL /* a connection that is over would end the program */

static int start_network(void) {
    return 1;
}

static int never_wait(intptr_t handle) {
    return fcntl((int)handle, F_SETFL, O_NONBLOCK) == 0;
}

static int was_too_large(void) {
    return 0; /* the rest of it is cut off */
}

static int is_too_early(void) {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == ENOTCONN || errno == EINTR;
}

uint64_t xl_clock(void) {
    struct timespec now = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return ((uint64_t)now.tv_sec * 1000) + ((uint64_t)now.tv_nsec / 1000000);
}

int xl_random(void *out, size_t size) {
    uint8_t *to = (uint8_t *)out;
    const int file = open("/dev/urandom", O_RDONLY);
    if (file < 0) {
        return 0;
    }
    while (size > 0) {
        const ssize_t part = read(file, to, size);
        if (part <= 0) {
            break;
        }
        to += part;
        size -= (size_t)part;
    }
    close(file);
    return size == 0;
}

#endif

static struct sockaddr_in to_system(const xl_address *address) {
    struct sockaddr_in out;
    memset(&out, 0, sizeof out);
    out.sin_family = AF_INET;
    out.sin_port = htons(address->port);
    memcpy(&out.sin_addr, address->ip, 4);
    return out;
}

static xl_address from_system(const struct sockaddr_in *address) {
    xl_address out;
    memcpy(out.ip, &address->sin_addr, 4);
    out.port = ntohs(address->sin_port);
    return out;
}

static int open_at(xl_socket *socket_out, const xl_address *here) {
    const struct sockaddr_in place = to_system(here);
    const int yes = 1;
    const int room = 512 * 1024;
    memset(socket_out, 0, sizeof *socket_out);
    if (!start_network()) {
        return 0;
    }
    const SOCKET handle = socket(AF_INET, SOCK_DGRAM, 0);
    if (handle == INVALID_SOCKET) {
        return 0;
    }
    setsockopt(handle, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof yes);
    setsockopt(handle, SOL_SOCKET, SO_RCVBUF, (const char *)&room, sizeof room);
    if (bind(handle, (const struct sockaddr *)&place, sizeof place) != 0 || !never_wait((intptr_t)handle)) {
        close_socket(handle);
        return 0;
    }
    socket_out->handle = (intptr_t)handle;
    socket_out->is_open = 1;
    return 1;
}

int xl_socket_open(xl_socket *socket, uint16_t port) {
    const xl_address here = {{0, 0, 0, 0}, port};
    return open_at(socket, &here);
}

int xl_socket_open_local(xl_socket *socket, uint16_t port) {
    const xl_address here = {{127, 0, 0, 1}, port};
    return open_at(socket, &here);
}

int xl_socket_open_from(xl_socket *socket, const xl_address *own) {
    xl_address here = *own;
    here.port = 0;
    if (!open_at(socket, &here)) {
        return 0;
    }
    const struct sockaddr_in place = to_system(&here);
    setsockopt((SOCKET)socket->handle, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&place.sin_addr,
               sizeof place.sin_addr);
    return 1;
}

void xl_socket_close(xl_socket *socket) {
    if (socket->is_open) {
        close_socket((SOCKET)socket->handle);
        socket->is_open = 0;
    }
}

size_t xl_socket_receive(xl_socket *socket, xl_address *from, uint8_t *bytes, size_t room) {
    enum { most_empty = 5000 };
    for (int i = 0; i < most_empty && socket->is_open; i++) {
        struct sockaddr_in place;
        address_size size = sizeof place;
        memset(&place, 0, sizeof place);
        const long long got =
            recvfrom((SOCKET)socket->handle, (char *)bytes, (int)room, 0, (struct sockaddr *)&place, &size);
        if (got < 0 && !was_too_large()) {
            return 0;
        }
        if (got > 0 && place.sin_family == AF_INET) {
            *from = from_system(&place);
            return (size_t)got;
        }
    }
    return 0;
}

void xl_socket_send(xl_socket *socket, const xl_address *to, const uint8_t *bytes, size_t size) {
    const struct sockaddr_in place = to_system(to);
    if (socket->is_open) {
        /* One that does not go out is sent again, or is no longer of use. */
        const long long sent = sendto((SOCKET)socket->handle, (const char *)bytes, (int)size, 0,
                                      (const struct sockaddr *)&place, sizeof place);
        (void)sent;
    }
}

int xl_own_address(xl_address *out) {
    /* Nothing is sent: the system only tells which way it would go. */
    static const xl_address far_away = {{203, 0, 113, 1}, 9};
    const struct sockaddr_in place = to_system(&far_away);
    struct sockaddr_in own;
    address_size size = sizeof own;
    if (!start_network()) {
        return 0;
    }
    const SOCKET handle = socket(AF_INET, SOCK_DGRAM, 0);
    if (handle == INVALID_SOCKET) {
        return 0;
    }
    memset(&own, 0, sizeof own);
    const int is_known = connect(handle, (const struct sockaddr *)&place, sizeof place) == 0 &&
                         getsockname(handle, (struct sockaddr *)&own, &size) == 0;
    close_socket(handle);
    *out = from_system(&own);
    out->port = XL_PORT;
    return is_known && out->ip[0] != 0;
}

void xl_socket_send_all(xl_socket *socket, uint16_t port, const uint8_t *bytes, size_t size) {
    xl_address all = {{255, 255, 255, 255}, port};
    xl_address own;
    xl_socket_send(socket, &all, bytes, size);
    /* Some systems do not send that one out, so also to the usual kind of home network. */
    if (xl_own_address(&own)) {
        memcpy(all.ip, own.ip, 3);
        xl_socket_send(socket, &all, bytes, size);
    }
}

int xl_line_open(xl_line *line, const xl_address *to) {
    const struct sockaddr_in place = to_system(to);
    memset(line, 0, sizeof *line);
    if (!start_network()) {
        return 0;
    }
    const SOCKET handle = socket(AF_INET, SOCK_STREAM, 0);
    if (handle == INVALID_SOCKET) {
        return 0;
    }
    if (!never_wait((intptr_t)handle) ||
        (connect(handle, (const struct sockaddr *)&place, sizeof place) != 0 && !is_too_early())) {
        close_socket(handle);
        return 0;
    }
    line->handle = (intptr_t)handle;
    line->is_open = 1;
    return 1;
}

void xl_line_close(xl_line *line) {
    if (line->is_open) {
        close_socket((SOCKET)line->handle);
        line->is_open = 0;
    }
}

long xl_line_send(xl_line *line, const char *bytes, size_t size) {
    if (!line->is_open) {
        return -1;
    }
    const long long sent = send((SOCKET)line->handle, bytes, (int)size, NO_SIGNAL);
    return sent > 0 ? (long)sent : sent < 0 && is_too_early() ? 0 : -1;
}

long xl_line_receive(xl_line *line, char *bytes, size_t room) {
    if (!line->is_open) {
        return -1;
    }
    const long long got = recv((SOCKET)line->handle, bytes, (int)room, 0);
    return got > 0 ? (long)got : got < 0 && is_too_early() ? 0 : -1;
}
