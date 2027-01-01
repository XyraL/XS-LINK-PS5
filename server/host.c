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

/* What stays when the game ends. While it runs, that of the server counts. */
static struct {
    int is_known;
    uint16_t rules[XL_RULES];
    char admin_password[XL_PASSWORD];
    uint8_t bans[XL_BANS][4];
    int32_t ban_count;
} kept;
static uint32_t changes;

static void copy(char *out, size_t room, const char *text) {
    size_t i = 0;
    for (; i + 1 < room && text[i] != '\0'; i++) {
        out[i] = text[i];
    }
    out[i] = '\0';
}

/* Puts texts one after the other, and cuts off what does not fit. */
static void add(char *out, size_t room, const char *text) {
    const size_t used = strlen(out);
    copy(out + used, room - used, text);
}

static const uint16_t *rules_now(void) {
    for (int i = 0; !kept.is_known && i < XL_RULES; i++) {
        kept.rules[i] = xl_rule_about(i)->normal;
    }
    kept.is_known = 1;
    return is_running ? server.rules : kept.rules;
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

/* What an admin did, to be read after their name. */
static void tell_command(const xl_event *event, char *out, size_t room) {
    static const struct {
        const char *off;
        const char *on;
    } words[] = {
        [XL_COMMAND_LOGIN] = {"is an admin now", "is an admin now"},
        [XL_COMMAND_RULE] = {"sets ", "sets "},
        [XL_COMMAND_PVP] = {"stops players from hurting each other", "lets players hurt each other"},
        [XL_COMMAND_KICK] = {"kicks ", "kicks "},
        [XL_COMMAND_BAN] = {"bans ", "bans "},
        [XL_COMMAND_SILENCE] = {"gives a voice again to ", "silences "},
        [XL_COMMAND_BRING] = {"brings ", "brings "},
        [XL_COMMAND_FREEZE] = {"frees ", "freezes "},
        [XL_COMMAND_HEAL] = {"heals ", "heals "},
        [XL_COMMAND_ANNOUNCE] = {"announces: ", "announces: "},
        [XL_COMMAND_ADMIN] = {"takes the admin rights from ", "gives admin rights to "},
        [XL_COMMAND_FORGIVE] = {"lifts all bans", "lifts all bans"},
    };
    char value[16];
    out[0] = '\0';
    if (event->number >= sizeof words / sizeof words[0] || !words[event->number].on) {
        return;
    }
    add(out, room, event->other ? words[event->number].on : words[event->number].off);
    add(out, room, event->text);
    if (event->number == XL_COMMAND_RULE) {
        xl_write_rule(xl_rule_named(event->text), (uint16_t)event->other, value);
        add(out, room, " to ");
        add(out, room, value);
    }
}

static void on_event(void *context, const xl_event *event) {
    link_event *const out = &events[end_event % most_events];
    (void)context;
    if (event->kind != XL_EVENT_JOINED && event->kind != XL_EVENT_LEFT && event->kind != XL_EVENT_CHAT &&
        event->kind != XL_EVENT_COMMAND) {
        return;
    }
    changes += event->kind == XL_EVENT_COMMAND;
    memset(out, 0, sizeof *out);
    out->kind = (int32_t)event->kind;
    out->player = event->player < XL_MOST_PLAYERS ? event->player : -1;
    if (event->kind == XL_EVENT_CHAT) {
        copy(out->name, sizeof out->name, out->player >= 0 ? server.members[out->player].name : server.name);
        copy(out->text, sizeof out->text, event->text);
    } else if (event->kind == XL_EVENT_COMMAND) {
        copy(out->name, sizeof out->name, out->player >= 0 ? server.members[out->player].name : server.name);
        tell_command(event, out->text, sizeof out->text);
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
    rules_now();
    for (int i = 0; i < XL_RULES; i++) {
        xl_server_set_rule(&server, i, kept.rules[i]);
    }
    xl_server_set_admin_password(&server, kept.admin_password);
    for (int i = 0; i < kept.ban_count; i++) {
        xl_server_ban_address(&server, kept.bans[i]);
    }
    copy(used_password, sizeof used_password, password);
    xl_bots_start(&bots, &server, password);
    xl_bots_set_count(&bots, options->practice);
    is_running = 1;
    return LINK_GOOD;
}

void link_stop(void) {
    if (is_running) {
        memcpy(kept.rules, server.rules, sizeof kept.rules);
        memcpy(kept.bans, server.bans, sizeof kept.bans);
        kept.ban_count = server.ban_count;
        xl_server_stop(&server);
        xl_socket_close(&net);
        xl_router_close(&router, xl_clock());
        is_running = 0;
    }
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
        xl_server_receive(&server, &from, packet, size, now);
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
    out->level = member->level;
    out->is_silent = member->is_silent;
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
    xl_server_ban_address(&server, server.members[number].address.ip);
    xl_server_kick(&server, (uint8_t)number);
    changes++;
}

void link_forgive(void) {
    server.ban_count = kept.ban_count = 0;
    changes++;
}

int32_t link_bans(void) {
    return is_running ? server.ban_count : kept.ban_count;
}

int32_t link_get_ban(int32_t number, char *out) {
    xl_address address = {{0, 0, 0, 0}, XL_PORT};
    out[0] = '\0';
    if (number < 0 || number >= link_bans()) {
        return 0;
    }
    memcpy(address.ip, is_running ? server.bans[number] : kept.bans[number], sizeof address.ip);
    xl_write_address(&address, out);
    *strchr(out, ':') = '\0';
    return 1;
}

int32_t link_ban_address(const char *address) {
    xl_address place;
    if (!xl_read_address(address, &place)) {
        return 0;
    }
    if (is_running) {
        xl_server_ban_address(&server, place.ip);
    } else if (kept.ban_count < XL_BANS) {
        memcpy(kept.bans[kept.ban_count++], place.ip, sizeof place.ip);
    }
    changes++;
    return 1;
}

void link_set_pvp(int32_t is_on) {
    if (is_running) {
        xl_server_set_pvp(&server, is_on != 0);
        changes++;
    }
}

int32_t link_get_pvp(void) {
    return is_running && server.is_pvp;
}

int32_t link_get_rule(int32_t rule, link_rule *out) {
    const xl_rule_info *const about = xl_rule_about(rule);
    memset(out, 0, sizeof *out);
    if (rule < 0 || rule >= XL_RULES) {
        return 0;
    }
    out->value = rules_now()[rule];
    out->least = about->least;
    out->most = about->most;
    out->normal = about->normal;
    copy(out->key, sizeof out->key, about->key);
    xl_write_rule(rule, (uint16_t)out->value, out->text);
    return 1;
}

int32_t link_set_rule(const char *key, const char *text) {
    const int rule = xl_rule_named(key);
    uint16_t value = 0;
    if (rule < 0 || !xl_read_rule(rule, text, &value)) {
        return 0;
    }
    rules_now();
    if (is_running) {
        xl_server_set_rule(&server, rule, value);
    } else {
        kept.rules[rule] = value;
    }
    changes++;
    return 1;
}

void link_set_admin_password(const char *password) {
    copy(kept.admin_password, sizeof kept.admin_password, password);
    if (is_running) {
        xl_server_set_admin_password(&server, kept.admin_password);
    }
}

void link_command(int32_t command, int32_t player, int32_t number, const char *text) {
    if (is_running && player < XL_MOST_PLAYERS) {
        xl_server_command(&server, (xl_command)command, player < 0 ? XL_NOBODY : (uint8_t)player,
                          number < 0 ? 0 : (uint32_t)number, text);
    }
}

uint32_t link_changes(void) {
    return changes;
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
