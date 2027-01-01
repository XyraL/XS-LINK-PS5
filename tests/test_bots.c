/* One real player and sixteen practice players, and the same over real sockets in this computer. */
#include "xl_test.h"

#include "../link/xl_bots.h"
#include "../link/xl_socket.h"
#include "../link/xyralink.h"

static xl_server *server;
static xl_bots *bots;
static xl_client *player;
static uint64_t now;
static xl_event last;
static int chats;
static const xl_address here = {{10, 0, 0, 9}, 1234};
static const xl_address host = {{10, 0, 0, 1}, XL_PORT};

static void from_host(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    static uint8_t copy[XL_PACKET];
    (void)context;
    if (!xl_bots_take(bots, to, bytes, size)) {
        memcpy(copy, bytes, size);
        xl_client_receive(player, &host, copy, size, now);
    }
}

static void from_player(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    static uint8_t copy[XL_PACKET];
    (void)context;
    (void)to;
    memcpy(copy, bytes, size);
    xl_server_receive(server, &here, copy, size, now);
}

static void on_event(void *context, const xl_event *event) {
    (void)context;
    if (event->kind == XL_EVENT_CHAT && event->player != player->me) {
        last = *event;
        chats++;
    }
}

static xl_player_state me;
static xl_vehicle_state car;
static uint16_t car_id;

static void run(int milliseconds, float speed) {
    for (int t = 0; t < milliseconds; t += 10) {
        now += 10;
        me.velocity.x = speed;
        me.position.x += speed * 0.01F;
        if (car_id != XL_NO_VEHICLE) {
            car.position = me.position;
            car.velocity = me.velocity;
            xl_client_set_vehicle(player, car_id, &car, (uint32_t)now);
        }
        xl_client_set_state(player, &me, (uint32_t)now);
        xl_client_update(player, now);
        xl_server_update(server, now);
        xl_bots_update(bots, now);
    }
}

static float gap(int a, int b) { /* between two players as the real one sees them, or from him with -1 */
    xl_player_state one = me;
    xl_player_state two = me;
    if (a >= 0) {
        CHECK(xl_player_now(player, (uint8_t)a, now, &one));
    }
    CHECK(xl_player_now(player, (uint8_t)b, now, &two));
    return one.position.x - two.position.x;
}

void test_bots(void) {
    uint8_t random[96];
    server = (xl_server *)calloc(1, sizeof *server);
    bots = (xl_bots *)calloc(1, sizeof *bots);
    player = (xl_client *)calloc(1, sizeof *player);
    printf("  server %zu, client %zu, bots %zu bytes\n", sizeof *server, sizeof *player, sizeof *bots);
    now = 5000;
    CHECK(xl_random(random, sizeof random));
    xl_server_start(server, "Practice", "pass", XL_MOST_PLAYERS, 1, random, from_host, NULL);
    xl_bots_start(bots, server, "pass");
    xl_bots_set_count(bots, 6);
    memset(&me, 0, sizeof me);
    me.health = 100;
    me.seat = 0;
    run(3000, 0.0F);
    CHECK(xl_server_players(server) == 6 && server->leader == XL_NOBODY);

    xl_client_join(player, &host, "Me", "pass", "Test", random + 64, from_player, on_event, NULL, now);
    run(1000, 0.0F);
    CHECK(player->status == XL_JOINED && player->leader == player->me && player->me == 6);
    CHECK(strcmp(player->players[0].name, "Practice 01") == 0);
    xl_look look;
    memset(&look, 0, sizeof look);
    look.model = 5;
    xl_client_set_look(player, &look);

    /* On foot: a line behind the player, and nobody runs into anybody. */
    run(25000, 4.0F);
    for (int i = 0; i < 6; i++) {
        CHECK(gap(-1, i) > 1.5F && gap(-1, i) < 45.0F);
        CHECK(i == 0 || gap(i - 1, i) > 0.8F);
    }
    run(12000, 0.0F);
    for (int i = 0; i < 6; i++) {
        xl_player_state state;
        CHECK(gap(-1, i) > 1.2F && gap(-1, i) < 14.0F);
        CHECK(xl_player_now(player, (uint8_t)i, now, &state) && state.velocity.x == 0.0F);
    }
    CHECK(chats == 1 && strcmp(last.text, "Hi! We do what you do.") == 0);
    CHECK(xl_client_chat(player, "hello"));
    run(3000, 0.0F);
    CHECK(chats == 2 && strcmp(last.text, "I read: hello") == 0);

    /* In a car: two drive their own, two sit in this one, and two in those of the others. */
    xl_build build;
    memset(&build, 0, sizeof build);
    build.model = 77;
    car.rotation.w = 1.0F;
    car.health = 100;
    car_id = xl_client_add_vehicle(player, &build);
    CHECK(car_id != XL_NO_VEHICLE);
    me.vehicle = car_id;
    me.seat = XL_DRIVER;
    run(1000, 0.0F);
    run(20000, 20.0F);
    for (int i = 0; i < 6; i++) {
        xl_player_state state;
        CHECK(xl_player_now(player, (uint8_t)i, now, &state));
        CHECK(state.vehicle != XL_NO_VEHICLE);
        CHECK(state.seat == (i < 2 ? XL_DRIVER : i == 2 ? 0 : i == 3 ? 1 : 0));
        CHECK((state.vehicle == car_id) == (i == 2 || i == 3));
        if (i < 2) {
            const xl_vehicle *const copy = xl_client_vehicle(player, state.vehicle);
            xl_vehicle_state moving;
            CHECK(copy && copy->build.model == 77 && copy->owner == i);
            CHECK(copy && xl_vehicle_now(player, copy, now, &moving) && moving.velocity.x > 15.0F);
            CHECK(gap(-1, i) > 15.0F && gap(-1, i) < 150.0F);
        }
    }
    /* Everybody stops and gets out, and the copies go away later. */
    run(8000, 0.0F);
    CHECK(gap(-1, 0) > 8.0F && gap(0, 1) > 8.0F);
    me.vehicle = XL_NO_VEHICLE;
    me.seat = 0;
    run(12000, 0.0F);
    for (int i = 0; i < 6; i++) {
        xl_player_state state;
        CHECK(xl_player_now(player, (uint8_t)i, now, &state) && state.vehicle == XL_NO_VEHICLE);
    }
    xl_client_remove_vehicle(player, car_id);
    car_id = XL_NO_VEHICLE;
    run(25000, 1.0F);
    int vehicles = 0;
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        vehicles += player->vehicles[i].is_here;
    }
    CHECK(vehicles == 0);

    /* They can be killed, and come back. */
    for (int i = 0; i < 4; i++) {
        CHECK(xl_client_hit(player, 1, 30, 1));
    }
    run(500, 0.0F);
    xl_player_state state;
    CHECK(xl_player_now(player, 1, now, &state) && (state.flags & XL_DEAD) != 0 && state.health == 0);
    CHECK(xl_player_now(player, 2, now, &state) && (state.flags & XL_DEAD) == 0 && state.health == 100);
    run(7000, 0.0F);
    CHECK(xl_player_now(player, 1, now, &state) && (state.flags & XL_DEAD) == 0 && state.health == 100);

    xl_bots_set_count(bots, XL_MOST_BOTS);
    run(6000, 3.0F);
    CHECK(xl_server_players(server) == XL_MOST_BOTS + 1);
    xl_bots_set_count(bots, 0);
    run(9000, 3.0F);
    CHECK(xl_server_players(server) == 1 && player->status == XL_JOINED);
    xl_server_stop(server);
    free(server);
    free(bots);
    free(player);
}

static xl_socket host_socket;
static xl_socket player_socket;

static void send_host(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    (void)context;
    xl_socket_send(&host_socket, to, bytes, size);
}

static void send_player(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    (void)context;
    xl_socket_send(&player_socket, to, bytes, size);
}

void test_sockets(void) {
    enum { port = 38655 };
    const xl_address local = {{127, 0, 0, 1}, port};
    uint8_t random[96];
    uint8_t packet[XL_PACKET];
    xl_address from;
    xl_socket other;
    size_t size = 0;
    server = (xl_server *)calloc(1, sizeof *server);
    player = (xl_client *)calloc(1, sizeof *player);
    CHECK(xl_socket_open(&host_socket, port));
    CHECK(!xl_socket_open(&other, port)); /* in use */
    CHECK(xl_socket_open(&player_socket, 0));
    CHECK(xl_socket_receive(&player_socket, &from, packet, sizeof packet) == 0);
    CHECK(xl_random(random, sizeof random));
    xl_server_start(server, "Sockets", "", 4, 1, random, send_host, NULL);
    xl_client_join(player, &local, "Me", "", "Test", random + 64, send_player, NULL, NULL, xl_clock());
    const uint64_t start = xl_clock();
    while (player->status != XL_JOINED && xl_clock() - start < 3000) {
        now = xl_clock();
        while ((size = xl_socket_receive(&host_socket, &from, packet, sizeof packet)) > 0) {
            xl_server_receive(server, &from, packet, size, now);
        }
        while ((size = xl_socket_receive(&player_socket, &from, packet, sizeof packet)) > 0) {
            xl_client_receive(player, &from, packet, size, now);
        }
        xl_server_update(server, now);
        xl_client_update(player, now);
    }
    CHECK(player->status == XL_JOINED && strcmp(player->server_name, "Sockets") == 0);

    /* Empty ones and ones that are too large do not hide those behind them. */
    static uint8_t large[XL_PACKET + 400];
    while (xl_socket_receive(&host_socket, &from, packet, sizeof packet) > 0) {
    }
    for (int i = 0; i < 50; i++) {
        xl_socket_send(&player_socket, &local, large, 0);
    }
    xl_socket_send(&player_socket, &local, large, sizeof large);
    xl_socket_send(&player_socket, &local, (const uint8_t *)"abc", 3);
    size = 0;
    for (const uint64_t from_then = xl_clock(); size != 3 && xl_clock() - from_then < 2000;) {
        size = xl_socket_receive(&host_socket, &from, packet, sizeof packet);
    }
    CHECK(size == 3 && memcmp(packet, "abc", 3) == 0);
    xl_socket_close(&host_socket);
    xl_socket_close(&player_socket);
    CHECK(xl_socket_open(&other, port));
    xl_socket_close(&other);
    free(server);
    free(player);
}
