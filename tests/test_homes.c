/* Friends in three homes join a game in a fourth one with its friend code. Each home has a pretend router, which
 * changes the address of every packet, and a way of its own length to the host. Everything stays on this computer. */
#include <stdio.h>
#include <string.h>

#include "../link/xl_socket.h"
#include "../server/host.h"
#include "xl_test.h"

enum { host_port = 38608, door_port = 38612, router_port = 38783, homes = 3, most_waiting = 512 };

typedef struct waiting {
    uint64_t at;
    size_t size; /* 0 when it is free */
    uint8_t bytes[XL_PACKET];
} waiting;

typedef struct home {
    xl_client client;
    xl_socket router; /* how the host sees this home */
    int delay;        /* one way, in milliseconds */
    int lost;         /* of a hundred packets */
    int is_answered;  /* with a chat line */
    waiting out[most_waiting];
    waiting in[most_waiting];
} home;

static const xl_address public_address = {{81, 2, 69, 142}, door_port};
static const xl_address inside = {{127, 0, 0, 1}, host_port};

static home all[homes];
static xl_socket host_router;
static int is_open;
static uint32_t dice;
static uint64_t started_at;

static void hold(waiting *list, const home *from, const uint8_t *bytes, size_t size) {
    dice = (dice * 1103515245U) + 12345U;
    if ((int)((dice >> 16U) % 100U) < from->lost) {
        return;
    }
    for (int i = 0; i < most_waiting; i++) {
        if (list[i].size == 0) {
            list[i].at = xl_clock() + (uint64_t)from->delay;
            list[i].size = size;
            memcpy(list[i].bytes, bytes, size);
            return;
        }
    }
    CHECK(0); /* there is always room */
}

/* Nothing but the address in the code is ever used. */
static void send_from_home(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    home *from = (home *)context;
    CHECK(memcmp(to->ip, public_address.ip, 4) == 0 && to->port == public_address.port);
    hold(from->out, from, bytes, size);
}

static void hear(void *context, const xl_event *event) {
    if (event->kind == XL_EVENT_CHAT && strcmp(event->text, "hello everybody") == 0) {
        ((home *)context)->is_answered = 1;
    }
}

/* Knows NAT-PMP, and gives another port than the one that was asked for. */
static void step_host_router(void) {
    uint8_t in[64];
    xl_address from;
    const size_t size = xl_socket_receive(&host_router, &from, in, sizeof in);
    if (size == 2) {
        const uint8_t out[12] = {0,
                                 128,
                                 0,
                                 0,
                                 0,
                                 0,
                                 0,
                                 1,
                                 public_address.ip[0],
                                 public_address.ip[1],
                                 public_address.ip[2],
                                 public_address.ip[3]};
        xl_socket_send(&host_router, &from, out, sizeof out);
    } else if (size == 12) {
        const uint8_t out[16] = {0,
                                 129,
                                 0,
                                 0,
                                 0,
                                 0,
                                 0,
                                 1,
                                 in[4],
                                 in[5],
                                 (uint8_t)(door_port >> 8),
                                 (uint8_t)(door_port & 255),
                                 in[8],
                                 in[9],
                                 in[10],
                                 in[11]};
        CHECK(((in[4] << 8) | in[5]) == host_port);
        is_open = in[8] || in[9] || in[10] || in[11];
        xl_socket_send(&host_router, &from, out, sizeof out);
    }
}

static void step_home(home *one, uint64_t now) {
    uint8_t packet[XL_PACKET + 1];
    xl_address from;
    size_t size;
    for (int i = 0; i < most_waiting; i++) {
        if (one->out[i].size != 0 && one->out[i].at <= now) {
            if (is_open) { /* the router of the host lets it in, and the host sees the address of this home */
                xl_socket_send(&one->router, &inside, one->out[i].bytes, one->out[i].size);
            }
            one->out[i].size = 0;
        }
        if (one->in[i].size != 0 && one->in[i].at <= now) {
            xl_client_receive(&one->client, &public_address, one->in[i].bytes, one->in[i].size, now);
            one->in[i].size = 0;
        }
    }
    while ((size = xl_socket_receive(&one->router, &from, packet, sizeof packet)) > 0) {
        hold(one->in, one, packet, size);
    }
    xl_client_update(&one->client, now);
}

static xl_vector place_of(int number, uint64_t now) {
    const xl_vector out = {(float)(number * 100) + ((float)(now - started_at) * 0.004F), (float)number, 30.0F};
    return out;
}

static int are_joined(void) {
    int count = 0;
    for (int i = 0; i < homes; i++) {
        count += all[i].client.status == XL_JOINED;
    }
    return count;
}

static void run_for(int milliseconds) {
    const uint64_t end = xl_clock() + (uint64_t)milliseconds;
    for (uint64_t now = xl_clock(); now < end; now = xl_clock()) {
        step_host_router();
        link_step();
        for (int i = 0; i < homes; i++) {
            if (all[i].router.is_open) {
                xl_player_state state;
                memset(&state, 0, sizeof state);
                state.position = place_of(i, now);
                xl_client_set_state(&all[i].client, &state, (uint32_t)now);
                step_home(&all[i], now);
            }
        }
    }
}

static void join_from(int number, const char *code, int delay, int lost) {
    home *one = &all[number];
    const xl_address own = {{127, 0, 0, (uint8_t)(20 + number)}, 0};
    uint8_t random[32];
    char name[] = "Friend 1";
    char password[XL_CODE_PASSWORD];
    xl_address to;
    memset(one, 0, sizeof *one);
    name[7] = (char)('1' + number);
    one->delay = delay;
    one->lost = lost;
    CHECK(xl_socket_open_from(&one->router, &own));
    CHECK(xl_read_code(code, &to, password));
    CHECK(xl_random(random, sizeof random));
    xl_client_join(&one->client, &to, name, password, "Test", random, send_from_home, hear, one, xl_clock());
}

void test_homes(void) {
    link_options options = {"Night drive", "", host_port, 8, 0, 1, 1};
    char code[XL_CODE];
    dice = 7;
    started_at = xl_clock();
    CHECK(link_make_password(options.password));
    CHECK(xl_socket_open_local(&host_router, router_port));
    CHECK(link_start(&options) == LINK_GOOD);

    char old_code[XL_CODE];
    CHECK(xl_write_code(&public_address, "0000ABC", old_code));
    join_from(0, old_code, 5, 0); /* before the router lets anybody in */
    run_for(300);
    CHECK(link_count() == 0);
    xl_socket_close(&all[0].router);

    link_open("127.0.0.1:38783");
    for (int i = 0; i < 100 && link_get_way(code) != LINK_WAY_OPEN; i++) {
        run_for(100);
    }
    CHECK(is_open && link_get_way(code) == LINK_WAY_OPEN);

    join_from(0, old_code, 5, 0); /* the address is right, and the password is not */
    run_for(1000);
    CHECK(all[0].client.status == XL_OFFLINE && all[0].client.reason == XL_WRONG_PASSWORD && link_count() == 0);
    xl_socket_close(&all[0].router);

    /* New Jersey, Virginia and the United Kingdom, as seen from one of them, on Wi-Fi that loses a few */
    join_from(0, code, 6, 1);
    join_from(1, code, 12, 1);
    join_from(2, code, 45, 3);
    for (int i = 0; i < 60 && are_joined() < homes; i++) {
        run_for(100);
    }
    CHECK(are_joined() == homes);
    CHECK(link_count() == homes);
    link_say("hello everybody");
    run_for(3000);
    float worst = 0.0F;
    const uint64_t now = xl_clock();
    for (int i = 0; i < homes; i++) {
        link_player seen;
        int others = 0;
        CHECK(all[i].is_answered);
        for (uint8_t slot = 0; slot < XL_MOST_PLAYERS; slot++) {
            xl_player_state state;
            if (slot == all[i].client.me || !xl_player_now(&all[i].client, slot, now, &state)) {
                continue;
            }
            const int who = all[i].client.players[slot].name[7] - '1';
            const float late = (place_of(who, now).x - state.position.x) / 4.0F; /* in seconds, as they move at 4 m/s */
            others++;
            CHECK(state.position.y == (float)who);
            CHECK(late >= 0.0F && late < 0.6F);
            worst = late > worst ? late : worst;
        }
        CHECK(others == homes - 1);
        CHECK(link_get(all[i].client.me, &seen));
        CHECK(strncmp(seen.address, "127.0.0.2", 9) == 0); /* the router of that home, not the friend's own address */
        CHECK(seen.ping >= 2 * all[i].delay && seen.ping < (2 * all[i].delay) + 60);
    }
    printf("  friends in %d homes: joined by code, seen at most %d ms late\n", homes, (int)(worst * 1000.0F));

    link_stop();
    for (int i = 0; i < 20 && is_open; i++) {
        run_for(50);
    }
    CHECK(!is_open); /* and the router of the host is as it was */
    run_for(200);
    for (int i = 0; i < homes; i++) {
        CHECK(all[i].client.status == XL_OFFLINE && all[i].client.reason == XL_CLOSED);
        xl_socket_close(&all[i].router);
    }
    xl_socket_close(&host_router);
}
