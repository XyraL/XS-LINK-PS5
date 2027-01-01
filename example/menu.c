/*
 * The smallest menu that can play with others. It has no game: its player walks in a circle, and it prints where the
 * others are. In your menu, read your player where this one calculates, and move a person of the game where this one
 * prints.
 *
 *     build/example 192.168.0.5          joins that game
 *     build/example                      joins the first game it finds in the network
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../link/xl_socket.h"
#include "../link/xyralink.h"

static xl_socket net;
static xl_client client; /* large, so not on the stack */

static void send_packet(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    (void)context;
    xl_socket_send(&net, to, bytes, size);
}

static void on_event(void *context, const xl_event *event) {
    (void)context;
    if (event->kind == XL_EVENT_JOINED) {
        printf("%s is here, with %s\n", event->text, client.players[event->player].menu);
    } else if (event->kind == XL_EVENT_LEFT) {
        printf("%s has left\n", event->text);
    } else if (event->kind == XL_EVENT_CHAT && event->player != client.me) {
        printf("%s: %s\n", event->player < XL_MOST_PLAYERS ? client.players[event->player].name : "Host", event->text);
    } else if (event->kind == XL_EVENT_HIT) {
        printf("%s hit you: -%u %%\n", client.players[event->player].name, event->number);
    }
}

static void wait_a_moment(void) {
#ifndef _WIN32
    const struct timespec length = {0, 10 * 1000 * 1000};
    nanosleep(&length, 0);
#endif
}

static int find_game(xl_address *out) {
    uint8_t packet[XL_PACKET];
    xl_address from;
    xl_game game;
    const uint64_t start = xl_clock();
    xl_socket_send_all(&net, XL_PORT, packet, xl_find(packet, 1234));
    while (xl_clock() - start < 2000) {
        const size_t size = xl_socket_receive(&net, &from, packet, sizeof packet);
        if (size > 0 && xl_found(&from, packet, size, 1234, &game)) {
            printf("Found \"%s\" with %d of %d players\n", game.name, game.players, game.most_players);
            *out = game.address;
            return 1;
        }
        wait_a_moment();
    }
    return 0;
}

/* Your player, 30 times a second or as often as your menu runs. */
static void tell_player(uint64_t now) {
    const float angle = (float)(now % 100000) * 0.0005F;
    xl_player_state state;
    memset(&state, 0, sizeof state);
    state.position.x = 100.0F + (cosf(angle) * 4.0F);
    state.position.y = 200.0F + (sinf(angle) * 4.0F);
    state.position.z = 30.0F;
    state.velocity.x = -sinf(angle) * 2.0F;
    state.velocity.y = cosf(angle) * 2.0F;
    state.heading = angle;
    state.health = 100;
    xl_client_set_state(&client, &state, (uint32_t)now);
}

int main(int count, char **words) {
    uint8_t random[32];
    uint8_t packet[XL_PACKET];
    xl_address server;
    xl_address from;
    uint64_t printed = 0;
    setvbuf(stdout, 0, _IOLBF, 0);
    if (!xl_socket_open(&net, 0) || !xl_random(random, sizeof random)) {
        printf("There is no network.\n");
        return 1;
    }
    if (count > 1 ? !xl_read_address(words[1], &server) : !find_game(&server)) {
        printf(count > 1 ? "That is not an address.\n" : "There is no game in this network.\n");
        return 1;
    }
    xl_client_join(&client, &server, count > 2 ? words[2] : "Example", "", "My menu", random, send_packet, on_event, 0,
                   xl_clock());
    const uint64_t start = xl_clock();
    const uint64_t length = count > 3 ? 15000 : UINT64_MAX; /* with any third word it stops by itself */
    while (client.status != XL_OFFLINE && xl_clock() - start < length) {
        const uint64_t now = xl_clock();
        size_t size = 0;
        while ((size = xl_socket_receive(&net, &from, packet, sizeof packet)) > 0) {
            xl_client_receive(&client, &from, packet, size, now);
        }
        tell_player(now);
        xl_client_update(&client, now);
        if (now - printed > 2000 && client.status == XL_JOINED) {
            printed = now;
            for (uint8_t i = 0; i < XL_MOST_PLAYERS; i++) {
                xl_player_state state;
                if (i != client.me && xl_player_now(&client, i, now, &state)) { /* move their person there */
                    printf("  %-16s %8.1f %8.1f %6.1f  %u ms\n", client.players[i].name, state.position.x,
                           state.position.y, state.position.z, client.players[i].ping);
                }
            }
        }
        wait_a_moment();
    }
    if (client.status == XL_OFFLINE) {
        printf("Over: %s\n", xl_reason_text(client.reason));
    }
    xl_client_leave(&client);
    xl_socket_close(&net);
    return 0;
}
