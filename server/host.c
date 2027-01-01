#include "host.h"

#include <string.h>

#include "../link/xl_bots.h"
#include "../link/xl_router.h"
#include "../link/xl_socket.h"

#ifndef LINK_EVENTS
#define LINK_EVENTS 256
#endif

enum { most_events = LINK_EVENTS, most_at_once = 5000 };

static xl_server server;
static xl_bots bots;
static xl_socket net;
static xl_router router;
static char used_password[XL_PASSWORD];
static int is_running;
static int port;

static link_event events[most_events]; /* a ring; when nobody reads them, the oldest ones go */
static uint32_t first_event;
static uint32_t end_event;

static uint8_t bans[LINK_MOST_BANS][4];
static int ban_count;

static void copy(char *out, size_t room, const char *text) {
    size_t i = 0;
    for (; i + 1 < room && text[i] != '\0'; i++) {
        out[i] = text[i];
    }
    out[i] = '\0';
}

static int is_practice(int number) {
    return xl_bots_has(&server.members[number].address);
}

static void send_packet(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    (void)context;
    if (!xl_bots_take(&bots, to, bytes, size)) {
        xl_socket_send(&net, to, bytes, size);
    }
}

static void on_event(void *context, const xl_event *event) {
    link_event *const out = &events[end_event % most_events];
    (void)context;
    if (event->kind != XL_EVENT_JOINED && event->kind != XL_EVENT_LEFT && event->kind != XL_EVENT_CHAT) {
        return;
    }
    memset(out, 0, sizeof *out);
    out->kind = (int32_t)event->kind;
    out->player = event->player < XL_MOST_PLAYERS ? event->player : -1;
    if (event->kind == XL_EVENT_CHAT) {
        copy(out->name, sizeof out->name, out->player >= 0 ? server.members[out->player].name : server.name);
        copy(out->text, sizeof out->text, event->text);
    } else {
        copy(out->name, sizeof out->name, event->text);
        out->reason = event->kind == XL_EVENT_LEFT ? (int32_t)event->number : 0;
    }
    end_event++;
    if (end_event - first_event > most_events) {
        first_event = end_event - most_events;
    }
}

int32_t link_start(const link_options *options) {
    uint8_t random[64];
    char name[XL_NAME];
    char password[XL_PASSWORD];
    if (is_running) {
        return LINK_RUNS_ALREADY;
    }
    if (options->port < 1 || options->port > 65535 || options->players < 1 || options->players > XL_MOST_PLAYERS ||
        options->practice < 0 || options->practice > XL_MOST_BOTS) {
        return LINK_WRONG_OPTIONS;
    }
    copy(name, sizeof name, options->name);
    copy(password, sizeof password, options->password);
    if (!xl_random(random, sizeof random)) {
        return LINK_NO_RANDOM;
    }
    port = options->port;
    if (!(options->is_local ? xl_socket_open_local : xl_socket_open)(&net, (uint16_t)port)) {
        return LINK_PORT_IN_USE;
    }
    first_event = end_event = 0;
    xl_server_start(&server, name, password, options->players, options->is_pvp != 0, random, send_packet, 0);
    server.on_event = on_event;
    copy(used_password, sizeof used_password, password);
    xl_bots_start(&bots, &server, password);
    xl_bots_set_count(&bots, options->practice);
    is_running = 1;
    return LINK_GOOD;
}

void link_stop(void) {
    if (is_running) {
        xl_server_stop(&server);
        xl_socket_close(&net);
        xl_router_close(&router, xl_clock());
        is_running = 0;
    }
}

static int is_banned(const xl_address *from) {
    for (int i = 0; i < ban_count; i++) {
        if (memcmp(bans[i], from->ip, sizeof from->ip) == 0) {
            return 1;
        }
    }
    return 0;
}

void link_step(void) {
    uint8_t packet[XL_PACKET + 1];
    xl_address from;
    const uint64_t now = xl_clock();
    xl_router_update(&router, now);
    if (!is_running) {
        return;
    }
    for (int i = 0; i < most_at_once; i++) {
        const size_t size = xl_socket_receive(&net, &from, packet, sizeof packet);
        if (size == 0) {
            break;
        }
        if (!is_banned(&from)) {
            xl_server_receive(&server, &from, packet, size, now);
        }
    }
    xl_server_update(&server, now);
    xl_bots_update(&bots, now);
}

int32_t link_next(link_event *out) {
    if (first_event == end_event) {
        return 0;
    }
    *out = events[first_event++ % most_events];
    return 1;
}

int32_t link_get(int32_t number, link_player *out) {
    memset(out, 0, sizeof *out);
    if (!is_running || number < 0 || number >= XL_MOST_PLAYERS || !server.members[number].is_here) {
        return 0;
    }
    const xl_member *const member = &server.members[number];
    out->is_here = 1;
    out->is_practice = is_practice(number);
    out->is_leader = server.leader == number;
    out->ping = (int32_t)(member->channel.ping > 9999 ? 9999 : member->channel.ping);
    copy(out->name, sizeof out->name, member->name);
    copy(out->menu, sizeof out->menu, member->menu);
    if (!out->is_practice) {
        xl_write_address(&member->address, out->address);
    }
    return 1;
}

int32_t link_count(void) {
    return is_running ? xl_server_players(&server) : 0;
}

int32_t link_address(char *out) {
    xl_address own;
    out[0] = '\0';
    if (!xl_own_address(&own)) {
        return 0;
    }
    own.port = (uint16_t)(is_running ? port : XL_PORT);
    xl_write_address(&own, out);
    return 1;
}

void link_say(const char *text) {
    if (is_running && text[0] != '\0') {
        xl_server_say(&server, text);
    }
}

void link_kick(int32_t number) {
    if (is_running && number >= 0 && number < XL_MOST_PLAYERS && server.members[number].is_here) {
        xl_server_kick(&server, (uint8_t)number);
    }
}

void link_ban(int32_t number) {
    if (!is_running || number < 0 || number >= XL_MOST_PLAYERS || !server.members[number].is_here) {
        return;
    }
    if (!is_practice(number) && !is_banned(&server.members[number].address)) {
        if (ban_count == LINK_MOST_BANS) { /* the oldest one makes room */
            memmove(bans[0], bans[1], sizeof bans - sizeof bans[0]);
            ban_count--;
        }
        memcpy(bans[ban_count++], server.members[number].address.ip, sizeof bans[0]);
    }
    xl_server_kick(&server, (uint8_t)number);
}

void link_forgive(void) {
    ban_count = 0;
}

int32_t link_bans(void) {
    return ban_count;
}

void link_set_pvp(int32_t is_on) {
    if (is_running) {
        xl_server_set_pvp(&server, is_on != 0);
    }
}

void link_set_practice(int32_t count) {
    if (is_running) {
        xl_bots_set_count(&bots, count < 0 ? 0 : count > XL_MOST_BOTS ? XL_MOST_BOTS : count);
    }
}

/* --- Friends from anywhere --- */

void link_open(const char *test_router) {
    xl_router_places places;
    memset(&places, 0, sizeof places);
    if (!is_running || router.state == XL_ROUTER_ASKING || router.state == XL_ROUTER_OPEN) {
        return;
    }
    if (!test_router) {
        xl_router_open(&router, (uint16_t)port, xl_clock());
    } else if (xl_read_address(test_router, &places.search)) {
        xl_read_address("127.0.0.1", &places.own);
        places.gateways[0] = places.gateways[1] = places.search;
        xl_router_open_at(&router, (uint16_t)port, &places, xl_clock());
    }
}

int32_t link_get_way(char *code) {
    static const uint8_t problems[] = {LINK_WAY_NONE, LINK_WAY_NO_NETWORK, LINK_WAY_NO_ANSWER, LINK_WAY_REFUSED,
                                       LINK_WAY_SHARED};
    code[0] = '\0';
    switch (router.state) {
    case XL_ROUTER_ASKING:
        return LINK_WAY_ASKING;
    case XL_ROUTER_OPEN:
        return xl_write_code(&router.outside, used_password, code) ? LINK_WAY_OPEN : LINK_WAY_NONE;
    case XL_ROUTER_CLOSING:
        return LINK_WAY_CLOSING;
    case XL_ROUTER_FAILED:
        return problems[router.problem];
    default:
        return LINK_WAY_NONE;
    }
}

int32_t link_write_code(const char *address, const char *password, char *code) {
    xl_address place;
    code[0] = '\0';
    return xl_read_address(address, &place) && xl_write_code(&place, password, code);
}

int32_t link_read_code(const char *code, char *address, char *password) {
    xl_address place;
    address[0] = password[0] = '\0';
    if (!xl_read_code(code, &place, password)) {
        return 0;
    }
    xl_write_address(&place, address);
    return 1;
}

int32_t link_make_password(char *password) {
    uint8_t random[8];
    password[0] = '\0';
    if (!xl_random(random, sizeof random)) {
        return 0;
    }
    xl_make_code_password(random, password);
    return 1;
}
