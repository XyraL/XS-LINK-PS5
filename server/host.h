/* One game on this computer, for the server and for the program with a window. Everything comes from one thread, or
 * with a lock around it. MIT license, see LICENSE. */
#ifndef LINK_HOST_H
#define LINK_HOST_H

#include <stdint.h>

#include "../link/xl_code.h"
#include "../link/xyralink.h"

#ifdef LINK_DLL
#define LINK_API __declspec(dllexport)
#else
#define LINK_API
#endif

#define LINK_MOST_BANS 64

typedef struct link_options {
    char name[XL_NAME];
    char password[XL_PASSWORD]; /* or nothing */
    int32_t port;
    int32_t players;  /* 1 to 32 */
    int32_t practice; /* 0 to 16 */
    int32_t is_pvp;
    int32_t is_local; /* only for programs on this computer */
} link_options;

typedef enum link_problem {
    LINK_GOOD,
    LINK_PORT_IN_USE,
    LINK_NO_RANDOM,
    LINK_RUNS_ALREADY,
    LINK_WRONG_OPTIONS,
} link_problem;

typedef struct link_player {
    int32_t is_here;
    int32_t is_practice;
    int32_t is_leader; /* whose time and weather count */
    int32_t ping;
    char name[XL_NAME];
    char menu[XL_NAME];
    char address[24];
} link_player;

typedef struct link_event {
    int32_t kind;   /* XL_EVENT_JOINED, XL_EVENT_LEFT or XL_EVENT_CHAT */
    int32_t player; /* or -1 for the host itself */
    int32_t reason; /* xl_reason, for somebody who left */
    char name[XL_NAME];
    char text[XL_TEXT]; /* what they wrote */
} link_event;

LINK_API int32_t link_start(const link_options *options);
LINK_API void link_stop(void);
/* About a hundred times a second. */
LINK_API void link_step(void);

/* What happened, one after the other. Returns 0 when there is no more. */
LINK_API int32_t link_next(link_event *out);
/* `number` from 0 to 31. Returns 0 when nobody is there. */
LINK_API int32_t link_get(int32_t number, link_player *out);
LINK_API int32_t link_count(void);
/* The address of this computer in its network. Returns 0 when it has none. `out` needs 24 letters. */
LINK_API int32_t link_address(char *out);

LINK_API void link_say(const char *text);
LINK_API void link_kick(int32_t number);
/* Keeps them out until the program ends or link_forgive is called. Goes by the address, so it does not work on somebody
 * who gets another one. */
LINK_API void link_ban(int32_t number);
LINK_API void link_forgive(void);
LINK_API int32_t link_bans(void);
LINK_API void link_set_pvp(int32_t is_on);
LINK_API void link_set_practice(int32_t count);

/* --- Friends from anywhere --- */

typedef enum link_way {
    LINK_WAY_NONE,
    LINK_WAY_ASKING,
    LINK_WAY_OPEN,
    LINK_WAY_CLOSING, /* go on with link_step for a moment */
    LINK_WAY_NO_NETWORK,
    LINK_WAY_NO_ANSWER, /* from the router */
    LINK_WAY_REFUSED,
    LINK_WAY_SHARED, /* this home has no address of its own on the internet */
} link_way;

/* Asks the router to let friends in. `router` is 0, or the address of a pretend one on this computer for a test. */
LINK_API void link_open(const char *router);
/* `code` needs XL_CODE letters, and is empty while the way is not open. Returns a link_way. */
LINK_API int32_t link_get_way(char *code);

/* The code for an address like "203.0.113.5" and a password. Returns 0 when there is none. */
LINK_API int32_t link_write_code(const char *address, const char *password, char *code);
/* `address` needs 24 letters and `password` needs XL_PASSWORD. Returns 0 when something in it is mistyped. */
LINK_API int32_t link_read_code(const char *code, char *address, char *password);
/* One that fits into a code. `password` needs XL_PASSWORD letters. */
LINK_API int32_t link_make_password(char *password);

#endif
