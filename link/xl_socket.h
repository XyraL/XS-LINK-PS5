/* Ready-made sockets for XyraLink, for the PS5 and every other system with BSD sockets, and for Windows. Nothing here
 * ever waits. MIT license, see LICENSE. */
#ifndef XL_SOCKET_H
#define XL_SOCKET_H

#include <stddef.h>
#include <stdint.h>

#include "xyralink.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xl_socket {
    intptr_t handle;
    uint8_t is_open;
} xl_socket;

/* Port 0 is any that is free. Returns 0 when it is already in use, or when there is no network. */
int xl_socket_open(xl_socket *socket, uint16_t port);
/* The same, but only programs on this computer reach it. */
int xl_socket_open_local(xl_socket *socket, uint16_t port);
void xl_socket_close(xl_socket *socket);

/* Returns the size of the next packet, or 0 when there is none. */
size_t xl_socket_receive(xl_socket *socket, xl_address *from, uint8_t *bytes, size_t room);
void xl_socket_send(xl_socket *socket, const xl_address *to, const uint8_t *bytes, size_t size);

/* Sends to everybody in the same network. */
void xl_socket_send_all(xl_socket *socket, uint16_t port, const uint8_t *bytes, size_t size);

/* The address of this computer in its own network. Returns 0 when there is none. */
int xl_own_address(xl_address *out);

/* Milliseconds of a clock that only goes forward. */
uint64_t xl_clock(void);

/* Random bytes that nobody can guess. Returns 0 when the system has none. */
int xl_random(void *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif
