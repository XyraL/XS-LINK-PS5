/*
 * Lets friends from anywhere reach a game at home: asks the router for a way in, with UPnP or with NAT-PMP, and for the
 * address that it has on the internet. Only the router in the own network is asked, nobody else. Nothing here ever
 * waits. MIT license, see LICENSE.
 *
 *     static xl_router router;
 *     xl_router_open(&router, XL_PORT, xl_clock());
 *     xl_router_update(&router, xl_clock());        about a hundred times a second
 *     if (router.state == XL_ROUTER_OPEN) { ... }   friends reach it at router.outside
 *     xl_router_close(&router, xl_clock());         and go on updating it until it is off
 */
#ifndef XL_ROUTER_H
#define XL_ROUTER_H

#include <stdint.h>

#include "xl_socket.h"
#include "xyralink.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum xl_router_state {
    XL_ROUTER_OFF,
    XL_ROUTER_ASKING,
    XL_ROUTER_OPEN,
    XL_ROUTER_CLOSING,
    XL_ROUTER_FAILED,
} xl_router_state;

typedef enum xl_router_problem {
    XL_ROUTER_FINE,
    XL_ROUTER_NO_NETWORK,
    XL_ROUTER_NO_ANSWER, /* no router that can do this, or it is switched off there */
    XL_ROUTER_REFUSED,
    XL_ROUTER_SHARED, /* the router has no address of its own on the internet, so nobody can reach it */
} xl_router_problem;

/* Where to ask. For tests, and for a network that is not like the others. */
typedef struct xl_router_places {
    xl_address own;
    xl_address search;      /* for UPnP, all devices */
    xl_address gateways[2]; /* for NAT-PMP */
} xl_router_places;

#define XL_ROUTER_FOUND 4    /* devices that answered */
#define XL_ROUTER_SERVICES 3 /* that one device has */
#define XL_ROUTER_TEXT 32768 /* the longest answer */

typedef struct xl_router {
    xl_router_state state;
    xl_router_problem problem; /* why it failed */
    xl_address outside;        /* where friends reach it, while it is open */

    /* Only for the library itself. */
    xl_router_places places;
    uint16_t port;
    uint8_t step;
    uint8_t is_lasting; /* this router only opens it for good */
    uint8_t is_opened;  /* the router may have opened it, so it has to be closed */
    uint8_t is_pmp;     /* it was opened that way */
    uint8_t gateway;
    uint8_t tries;
    uint8_t misses;
    uint64_t started_at;
    uint64_t asked_at;
    uint64_t again_at;
    xl_address seen; /* the address of the router on the internet, and the port that is asked for */
    xl_socket socket;
    xl_line line;
    struct {
        xl_address address;
        char path[256];
    } found[XL_ROUTER_FOUND];
    int found_count;
    int found_next;
    struct {
        xl_address address;
        char type[80];
        char path[256];
    } services[XL_ROUTER_SERVICES + 1]; /* and the one that opened it */
    int service_count;
    int service;
    char request[2048];
    int request_size;
    int request_sent;
    char answer[XL_ROUTER_TEXT + 1];
    int answer_size;
} xl_router;

/* Starts with all zeros, or after it was off or failed. */
void xl_router_open(xl_router *router, uint16_t port, uint64_t now);
void xl_router_open_at(xl_router *router, uint16_t port, const xl_router_places *places, uint64_t now);
void xl_router_update(xl_router *router, uint64_t now);
/* Takes the way in back. */
void xl_router_close(xl_router *router, uint64_t now);
/* Ends at once, without telling the router. */
void xl_router_stop(xl_router *router);

/* Whether others on the internet can reach an address at all. */
int xl_is_public(const xl_address *address);

#ifdef __cplusplus
}
#endif

#endif
