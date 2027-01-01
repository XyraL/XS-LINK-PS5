/* The host that the server and the program with a window share. Everything stays on this computer. */
#include <string.h>

#include "../link/xl_socket.h"
#include "../server/host.h"
#include "xl_test.h"

enum { test_port = 38761 };

static xl_client guest;
static xl_socket guest_socket;

static void send_guest(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    (void)context;
    xl_socket_send(&guest_socket, to, bytes, size);
}

static void ignore_event(void *context, const xl_event *event) {
    (void)context;
    (void)event;
}

static link_options usual(void) {
    link_options options = {"Test game", "", test_port, 4, 0, 1, 1};
    return options;
}

static void join_guest(const char *password) {
    const xl_address to = {{127, 0, 0, 1}, test_port};
    uint8_t random[32];
    xl_random(random, sizeof random);
    xl_socket_close(&guest_socket);
    CHECK(xl_socket_open_local(&guest_socket, 0));
    xl_client_join(&guest, &to, "Anna", password, "Test menu", random, send_guest, ignore_event, 0, xl_clock());
}

/* Runs both for some milliseconds, or until the guest has this status. */
static int run(int milliseconds, int wanted) {
    const uint64_t end = xl_clock() + (uint64_t)milliseconds;
    while (xl_clock() < end) {
        uint8_t packet[XL_PACKET + 1];
        xl_address from;
        size_t size;
        link_step();
        while (guest_socket.is_open && (size = xl_socket_receive(&guest_socket, &from, packet, sizeof packet)) > 0) {
            xl_client_receive(&guest, &from, packet, size, xl_clock());
        }
        if (guest_socket.is_open) {
            xl_client_update(&guest, xl_clock());
        }
        if (wanted >= 0 && (int)guest.status == wanted) {
            return 1;
        }
    }
    return 0;
}

static int next_of(int kind, link_event *out) {
    while (link_next(out)) {
        if (out->kind == kind) {
            return 1;
        }
    }
    return 0;
}

static void starts_and_stops(void) {
    link_options options = usual();
    link_player player;
    CHECK(link_start(&options) == LINK_GOOD);
    CHECK(link_start(&options) == LINK_RUNS_ALREADY);
    CHECK(link_count() == 0);
    CHECK(!link_get(0, &player));
    CHECK(!link_get(-1, &player));
    CHECK(!link_get(32, &player));
    link_stop();
    link_stop();
    link_step(); /* nothing happens without a game */
    link_say("hello");
    link_kick(0);
    CHECK(link_start(&options) == LINK_GOOD); /* the port is free again */
    link_stop();
    options.players = 33;
    CHECK(link_start(&options) == LINK_WRONG_OPTIONS);
    options = usual();
    options.port = 0;
    CHECK(link_start(&options) == LINK_WRONG_OPTIONS);
}

static void has_codes(void) {
    char code[XL_CODE];
    char address[24];
    char password[XL_PASSWORD];
    char again[XL_PASSWORD];
    CHECK(link_make_password(password) && strlen(password) == 7);
    CHECK(link_write_code("81.2.69.142", password, code));
    CHECK(link_read_code(code, address, again) && strcmp(again, password) == 0);
    CHECK(strcmp(address, "81.2.69.142:38600") == 0);
    CHECK(link_write_code("81.2.69.142:38605", "hunter2", code) && link_read_code(code, address, again) && again[0] == '\0');
    CHECK(strcmp(address, "81.2.69.142:38605") == 0);
    CHECK(link_write_code("203.0.113.25:41234", password, code) && strlen(code) == 24);
    CHECK(link_read_code(code, address, again) && strcmp(again, password) == 0);
    CHECK(strcmp(address, "203.0.113.25:41234") == 0);
    CHECK(!link_write_code("home", "", code) && code[0] == '\0');
    CHECK(!link_read_code("hello", address, again) && address[0] == '\0');
}

static void asks_the_router(void) {
    link_options options = usual();
    char code[XL_CODE];
    link_open("127.0.0.1:9"); /* nothing runs */
    CHECK(link_get_way(code) == LINK_WAY_NONE && code[0] == '\0');
    CHECK(link_start(&options) == LINK_GOOD);
    CHECK(link_get_way(code) == LINK_WAY_NONE);
    link_open("what");
    CHECK(link_get_way(code) == LINK_WAY_NONE);
    link_open("127.0.0.1:9"); /* a port that nobody listens on */
    CHECK(link_get_way(code) == LINK_WAY_ASKING && code[0] == '\0');
    link_open("127.0.0.1:9");
    run(100, -1);
    CHECK(link_get_way(code) == LINK_WAY_ASKING);
    link_stop();
    CHECK(link_get_way(code) == LINK_WAY_NONE); /* there is nothing to take back */
}

static void tells_who_comes_and_goes(void) {
    link_options options = usual();
    link_event event;
    link_player player;
    CHECK(link_start(&options) == LINK_GOOD);
    join_guest("");
    CHECK(run(3000, XL_JOINED));
    CHECK(next_of(XL_EVENT_JOINED, &event));
    CHECK(strcmp(event.name, "Anna") == 0);
    CHECK(link_get(event.player, &player));
    CHECK(strcmp(player.name, "Anna") == 0 && strcmp(player.menu, "Test menu") == 0);
    CHECK(strncmp(player.address, "127.0.0.1", 9) == 0);
    CHECK(!player.is_practice);
    CHECK(link_count() == 1);

    CHECK(xl_client_chat(&guest, "hi <b>"));
    run(200, -1);
    CHECK(next_of(XL_EVENT_CHAT, &event));
    CHECK(strcmp(event.name, "Anna") == 0 && strcmp(event.text, "hi <b>") == 0);

    link_kick(event.player);
    CHECK(run(3000, XL_OFFLINE));
    CHECK(guest.reason == XL_KICKED);
    CHECK(next_of(XL_EVENT_LEFT, &event));
    CHECK(event.reason == XL_KICKED && strcmp(event.name, "Anna") == 0);
    CHECK(link_bans() == 0);
    join_guest(""); /* who was only kicked may come back */
    CHECK(run(3000, XL_JOINED));
    link_stop();
    CHECK(run(3000, XL_OFFLINE));
    CHECK(guest.reason == XL_CLOSED);
}

static void keeps_banned_players_out(void) {
    link_options options = usual();
    link_event event;
    CHECK(link_start(&options) == LINK_GOOD);
    join_guest("");
    CHECK(run(3000, XL_JOINED));
    CHECK(next_of(XL_EVENT_JOINED, &event));
    link_ban(event.player);
    CHECK(run(3000, XL_OFFLINE));
    CHECK(link_bans() == 1);
    join_guest("");
    CHECK(!run(1000, XL_JOINED));
    CHECK(link_count() == 0);
    link_forgive();
    CHECK(link_bans() == 0);
    join_guest("");
    CHECK(run(3000, XL_JOINED));
    link_stop();
}

static void keeps_rules(void) {
    link_options options = {"Rules", "", 38754, 8, 0, 1, 1};
    link_rule rule;
    link_event event;
    char address[24];
    const uint32_t before = link_changes();
    CHECK(link_get_rule(XL_RULE_JUMP, &rule) && strcmp(rule.key, "jump") == 0 && rule.value == 0 && rule.most == 20);
    CHECK(!link_get_rule(XL_RULES, &rule) && !link_get_rule(-1, &rule));
    CHECK(link_set_rule("jump", "6") && link_set_rule("police", "off") && link_set_rule("clock", "21:30"));
    CHECK(!link_set_rule("jump", "600") && !link_set_rule("jmp", "6") && !link_set_rule("jump", ""));
    CHECK(link_ban_address("203.0.113.9") && !link_ban_address("nobody") && link_bans() == 1);
    CHECK(link_changes() != before);
    CHECK(link_start(&options) == LINK_GOOD);
    CHECK(link_get_rule(XL_RULE_JUMP, &rule) && rule.value == 6 && strcmp(rule.text, "6") == 0);
    CHECK(link_get_rule(XL_RULE_POLICE, &rule) && strcmp(rule.text, "off") == 0);
    CHECK(link_get_ban(0, address) && strcmp(address, "203.0.113.9") == 0 && !link_get_ban(1, address));
    link_command(XL_COMMAND_RULE, XL_RULE_CARS, 2, "");
    CHECK(link_next(&event) && event.kind == XL_EVENT_COMMAND && strcmp(event.text, "sets cars to crazy") == 0);
    CHECK(strcmp(event.name, "Rules") == 0 && event.player == -1);
    link_command(XL_COMMAND_PVP, 0, 0, "");
    CHECK(link_next(&event) && strcmp(event.text, "stops players from hurting each other") == 0 && !link_get_pvp());
    link_command(99, 0, 0, "");
    link_command(XL_COMMAND_KICK, 5, 0, "");
    CHECK(!link_next(&event));
    link_stop();
    CHECK(link_get_rule(XL_RULE_CARS, &rule) && rule.value == 2 && link_bans() == 1);
    link_forgive();
    CHECK(link_bans() == 0);
    for (int i = 0; i < XL_RULES; i++) { /* as before, for the other tests */
        char text[16];
        xl_write_rule(i, xl_rule_about(i)->normal, text);
        CHECK(link_get_rule(i, &rule) && link_set_rule(rule.key, text));
    }
}

static void has_practice_players(void) {
    link_options options = usual();
    link_player player;
    options.practice = 2;
    options.players = 8;
    memcpy(options.password, "secret", 7);
    CHECK(link_start(&options) == LINK_GOOD);
    join_guest("secret");
    CHECK(run(3000, XL_JOINED));
    run(2500, -1);
    int practice = 0;
    int real = 0;
    int number = -1;
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        if (link_get(i, &player)) {
            practice += player.is_practice;
            real += !player.is_practice;
            number = player.is_practice ? i : number;
            CHECK(!player.is_practice || player.address[0] == '\0');
        }
    }
    CHECK(practice == 2 && real == 1);
    link_ban(number); /* goes, and no address is kept for it */
    CHECK(link_bans() == 0);
    link_set_practice(0);
    run(2500, -1);
    CHECK(link_count() == 1);
    link_stop();
}

/* Nobody reads them, as in a program that hangs. */
static void forgets_the_oldest_events(void) {
    link_options options = usual();
    link_event event;
    int count = 0;
    CHECK(link_start(&options) == LINK_GOOD);
    join_guest("");
    CHECK(run(3000, XL_JOINED));
    for (int i = 0; i < 12; i++) {
        xl_client_chat(&guest, i == 11 ? "last" : "x");
        run(i % 4 == 3 ? 1100 : 20, -1); /* there is a limit for each second */
    }
    while (link_next(&event)) {
        count++;
    }
    CHECK(count == LINK_EVENTS); /* the tests have a short list */
    CHECK(strcmp(event.text, "last") == 0);
    link_stop();
    xl_socket_close(&guest_socket);
}

void test_host(void) {
    has_codes();
    asks_the_router();
    starts_and_stops();
    tells_who_comes_and_goes();
    keeps_banned_players_out();
    keeps_rules();
    has_practice_players();
    forgets_the_oldest_events();
}
