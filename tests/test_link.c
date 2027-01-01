/* Players and a host in one program, with a network between them that can be as bad as we like. */
#include "xl_test.h"

#include "../link/xl_wire.h"
#include "../link/xyralink.h"

enum { mail_room = 60000 };

typedef struct mail {
    uint64_t at;
    xl_address from;
    xl_address to;
    uint16_t size;
    uint8_t bytes[XL_PACKET];
} mail;

typedef struct network {
    mail *mails;
    int count;
    int loss; /* in percent */
    int delay;
    int jitter;
    int twice; /* percent that come in two times */
    int broken; /* percent with a wrong byte */
    uint64_t now;
    uint64_t packets;
    uint64_t bytes;
    int largest;
} network;

typedef struct person {
    network *net;
    xl_address address;
    xl_client *client;
    int joined;
    int left;
    int chats;
    int hits;
    int customs;
    int animations;
    int worlds;
    char last[XL_TEXT];
    xl_event event;
} person;

static uint32_t dice_state = 12345;

static uint32_t dice(uint32_t sides) {
    dice_state ^= dice_state << 13;
    dice_state ^= dice_state >> 17;
    dice_state ^= dice_state << 5;
    return dice_state % sides;
}

static void random_bytes(uint8_t *out, size_t size) {
    for (size_t i = 0; i < size; i++) {
        out[i] = (uint8_t)dice(256);
    }
}

static const xl_address host_address = {{10, 0, 0, 1}, XL_PORT};

static void post(network *net, const xl_address *from, const xl_address *to, const uint8_t *bytes, size_t size) {
    net->packets++;
    net->bytes += size;
    net->largest = (int)size > net->largest ? (int)size : net->largest;
    CHECK(size <= XL_PACKET);
    for (int copy = 0; copy < ((int)dice(100) < net->twice ? 2 : 1); copy++) {
        if ((int)dice(100) < net->loss) {
            continue;
        }
        CHECK(net->count < mail_room);
        mail *const one = &net->mails[net->count++];
        one->at = net->now + (uint64_t)net->delay + (net->jitter ? dice((uint32_t)net->jitter) : 0);
        one->from = *from;
        one->to = *to;
        one->size = (uint16_t)size;
        memcpy(one->bytes, bytes, size);
        if ((int)dice(100) < net->broken) {
            one->bytes[dice((uint32_t)size)] ^= (uint8_t)(1 + dice(255));
        }
    }
}

static void send_from_person(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    person *const from = (person *)context;
    post(from->net, &from->address, to, bytes, size);
}

static void send_from_host(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    post((network *)context, &host_address, to, bytes, size);
}

static void on_event(void *context, const xl_event *event) {
    person *const who = (person *)context;
    who->event = *event;
    who->joined += event->kind == XL_EVENT_JOINED;
    who->left += event->kind == XL_EVENT_LEFT;
    who->hits += event->kind == XL_EVENT_HIT;
    who->customs += event->kind == XL_EVENT_CUSTOM;
    who->animations += event->kind == XL_EVENT_ANIMATION;
    who->worlds += event->kind == XL_EVENT_WORLD;
    if (event->kind == XL_EVENT_CHAT) {
        who->chats++;
        memcpy(who->last, event->text, sizeof who->last);
    }
}

typedef struct game {
    network net;
    xl_server *server;
    person people[XL_MOST_PLAYERS + 4];
    int count;
    void (*every_step)(struct game *game);
} game;

static game *new_game(int count, const char *password) {
    game *const g = (game *)calloc(1, sizeof *g);
    uint8_t random[64];
    g->net.mails = (mail *)malloc(sizeof(mail) * mail_room);
    g->net.now = 1000;
    g->net.delay = 3;
    g->server = (xl_server *)malloc(sizeof *g->server);
    random_bytes(random, sizeof random);
    xl_server_start(g->server, "Test game", password, XL_MOST_PLAYERS, 1, random, send_from_host, &g->net);
    g->count = count;
    for (int i = 0; i < count; i++) {
        person *const who = &g->people[i];
        who->net = &g->net;
        who->address = host_address;
        who->address.ip[3] = (uint8_t)(10 + i);
        who->address.port = (uint16_t)(5000 + i);
        who->client = (xl_client *)calloc(1, sizeof *who->client);
    }
    return g;
}

static void end_game(game *g) {
    for (int i = 0; i < XL_MOST_PLAYERS + 4; i++) {
        free(g->people[i].client);
    }
    free(g->server);
    free(g->net.mails);
    free(g);
}

static void join(game *g, int i, const char *password) {
    uint8_t random[32];
    char name[XL_NAME];
    random_bytes(random, sizeof random);
    snprintf(name, sizeof name, "Player %d", i);
    xl_client_join(g->people[i].client, &host_address, name, password, "Test", random, send_from_person, on_event,
                   &g->people[i], g->net.now);
}

static void deliver(game *g) {
    network *const net = &g->net;
    for (int i = 0; i < net->count;) {
        if (net->mails[i].at > net->now) {
            i++;
            continue;
        }
        static mail one;
        one = net->mails[i];
        net->mails[i] = net->mails[--net->count];
        if (one.to.ip[3] == host_address.ip[3]) {
            xl_server_receive(g->server, &one.from, one.bytes, one.size, net->now);
        } else {
            for (int p = 0; p < g->count; p++) {
                if (memcmp(&g->people[p].address, &one.to, sizeof one.to) == 0) {
                    xl_client_receive(g->people[p].client, &one.from, one.bytes, one.size, net->now);
                }
            }
        }
    }
}

static void run(game *g, int milliseconds) {
    for (int t = 0; t < milliseconds; t += 10) {
        g->net.now += 10;
        if (g->every_step) {
            g->every_step(g);
        }
        for (int i = 0; i < g->count; i++) {
            xl_client_update(g->people[i].client, g->net.now);
        }
        xl_server_update(g->server, g->net.now);
        deliver(g);
    }
}

static int joined_count(const game *g) {
    int count = 0;
    for (int i = 0; i < g->count; i++) {
        count += g->people[i].client->status == XL_JOINED;
    }
    return count;
}

/* How many others somebody knows. */
static int known_to(const game *g, int i) {
    int count = 0;
    for (int p = 0; p < XL_MOST_PLAYERS; p++) {
        count += g->people[i].client->players[p].is_here;
    }
    return count;
}

/* --- Somebody who walks in a circle --- */

static const float walk_speed = 4.0F;

static void sine(float angle, float *s, float *c) {
    /* Small steps are enough here. */
    double x = angle;
    while (x > 3.14159265358979) {
        x -= 6.28318530717959;
    }
    while (x < -3.14159265358979) {
        x += 6.28318530717959;
    }
    double term = x;
    double sum = x;
    for (int i = 1; i < 12; i++) {
        term *= -x * x / ((2 * i) * ((2 * i) + 1));
        sum += term;
    }
    *s = (float)sum;
    term = 1;
    sum = 1;
    for (int i = 1; i < 12; i++) {
        term *= -x * x / ((2 * i) * ((2 * i) - 1));
        sum += term;
    }
    *c = (float)sum;
}

static xl_player_state walker(int i, uint64_t now) {
    const float radius = 20.0F;
    const float angle = ((float)now / 1000.0F * walk_speed / radius) + (float)i;
    float s = 0;
    float c = 0;
    xl_player_state state;
    memset(&state, 0, sizeof state);
    sine(angle, &s, &c);
    state.position.x = 1500.0F + (float)(i * 10) + (radius * c);
    state.position.y = -700.0F + (radius * s);
    state.position.z = 12.5F;
    state.velocity.x = -walk_speed * s;
    state.velocity.y = walk_speed * c;
    state.heading = angle;
    state.health = 100;
    state.weapon = 0xabcd0000U + (uint32_t)i;
    state.flags = XL_AIMING;
    state.aim = state.position;
    state.aim.x += 30.0F;
    return state;
}

static void all_walk(game *g) {
    for (int i = 0; i < g->count; i++) {
        const xl_player_state state = walker(i, g->net.now);
        xl_client_set_state(g->people[i].client, &state, (uint32_t)g->net.now);
    }
}

static float away(xl_vector a, xl_vector b) {
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    const float z = a.z - b.z;
    float guess = 1.0F;
    const float square = (x * x) + (y * y) + (z * z);
    for (int i = 0; i < 40; i++) {
        guess = 0.5F * (guess + (square / guess));
    }
    return guess;
}

/* --- The tests --- */

static void test_numbers(void) {
    uint8_t bytes[64];
    xl_writer writer = xl_write_to(bytes, sizeof bytes);
    xl_put8(&writer, 200);
    xl_put16(&writer, 60000);
    xl_put32(&writer, 4000000000U);
    xl_put64(&writer, 0x1122334455667788U);
    xl_put_float(&writer, -12.5F);
    xl_put_small(&writer, 50.0F, 400.0F);
    xl_put_small(&writer, -900.0F, 400.0F);
    xl_put_text(&writer, "Hi\x07you", 24);
    xl_reader reader = xl_read_from(bytes, (size_t)(writer.at - bytes));
    char text[4];
    CHECK(xl_get8(&reader) == 200 && xl_get16(&reader) == 60000 && xl_get32(&reader) == 4000000000U);
    CHECK(xl_get64(&reader) == 0x1122334455667788U && xl_get_float(&reader) == -12.5F);
    const float small = xl_get_small(&reader, 400.0F);
    CHECK(small > 49.98F && small < 50.02F && xl_get_small(&reader, 400.0F) == -400.0F);
    xl_get_text(&reader, text, sizeof text);
    CHECK(strcmp(text, "Hi?") == 0 && !reader.is_bad && xl_rest(&reader) == 0);
    CHECK(xl_get8(&reader) == 0 && reader.is_bad);

    const uint8_t not_a_number[4] = {0, 0, 0xc0, 0x7f};
    reader = xl_read_from(not_a_number, 4);
    CHECK(xl_get_float(&reader) == 0.0F && reader.is_bad);
    writer = xl_write_to(bytes, 3);
    xl_put32(&writer, 1);
    xl_put8(&writer, 1);
    CHECK(writer.is_full && writer.at == bytes);

    xl_address address;
    char out[22];
    CHECK(xl_read_address("192.168.1.20", &address) && address.port == XL_PORT && address.ip[3] == 20);
    CHECK(xl_read_address(" 10.1.2.3:9999 ", &address) && address.port == 9999);
    xl_write_address(&address, out);
    CHECK(strcmp(out, "10.1.2.3:9999") == 0);
    CHECK(!xl_read_address("10.1.2", &address) && !xl_read_address("10.1.2.256", &address));
    CHECK(!xl_read_address("", &address) && !xl_read_address("a.b.c.d", &address));
    CHECK(!xl_read_address("1.2.3.4:", &address) && !xl_read_address("1.2.3.4:0", &address));
    CHECK(!xl_read_address("1.2.3.4:70000", &address) && !xl_read_address("1..3.4", &address));
}

static void test_join(void) {
    game *const g = new_game(3, "");
    join(g, 0, "");
    run(g, 200);
    CHECK(g->people[0].client->status == XL_JOINED && g->people[0].client->me == 0);
    CHECK(strcmp(g->people[0].client->server_name, "Test game") == 0);
    CHECK(g->people[0].client->leader == 0 && g->people[0].client->is_pvp);
    join(g, 1, "a password that nobody asked for");
    join(g, 2, "");
    run(g, 200);
    CHECK(joined_count(g) == 3 && known_to(g, 0) == 2 && known_to(g, 1) == 2 && known_to(g, 2) == 2);
    CHECK(strcmp(g->people[0].client->players[1].name, "Player 1") == 0);
    CHECK(strcmp(g->people[0].client->players[1].menu, "Test") == 0);
    CHECK(g->people[0].joined == 2 && xl_server_players(g->server) == 3);

    xl_client_leave(g->people[0].client);
    run(g, 100);
    CHECK(g->people[1].left == 1 && g->people[1].event.number == XL_LEFT && known_to(g, 1) == 1);
    CHECK(g->people[1].client->leader == g->people[1].client->me);
    CHECK(strcmp(g->people[1].event.text, "") == 0 || strcmp(g->people[1].event.text, "Player 0") == 0);
    join(g, 0, "");
    run(g, 300);
    CHECK(joined_count(g) == 3 && known_to(g, 0) == 2 && g->people[1].client->leader == g->people[1].client->me);

    xl_server_kick(g->server, g->people[2].client->me);
    run(g, 100);
    CHECK(g->people[2].client->status == XL_OFFLINE && g->people[2].client->reason == XL_KICKED);
    xl_server_stop(g->server);
    run(g, 100);
    CHECK(g->people[0].client->status == XL_OFFLINE && g->people[0].client->reason == XL_CLOSED);
    end_game(g);
}

static void test_refused(void) {
    game *const g = new_game(4, "secret");
    join(g, 0, "secret");
    join(g, 1, "Secret");
    join(g, 2, "");
    run(g, 500);
    CHECK(g->people[0].client->status == XL_JOINED);
    CHECK(g->people[1].client->status == XL_OFFLINE && g->people[1].client->reason == XL_WRONG_PASSWORD);
    CHECK(g->people[2].client->status == XL_OFFLINE && g->people[2].client->reason == XL_WRONG_PASSWORD);
    for (int i = 0; i < 30; i++) {
        join(g, 1, "guess");
        run(g, 50);
    }
    join(g, 1, "secret"); /* has to wait, after so many guesses */
    run(g, 1000);
    CHECK(g->people[1].client->status == XL_JOINING);
    join(g, 3, "secret"); /* somebody else does not */
    run(g, 300);
    CHECK(g->people[3].client->status == XL_JOINED);
    run(g, 9500);
    join(g, 1, "secret");
    run(g, 300);
    CHECK(g->people[1].client->status == XL_JOINED);
    for (int i = 0; i < 3 * XL_GUESSERS; i++) { /* more addresses than it remembers */
        g->people[2].address.ip[2] = (uint8_t)i;
        join(g, 2, "guess");
        run(g, 60);
        CHECK(g->people[2].client->reason == XL_WRONG_PASSWORD);
    }
    end_game(g);

    game *const full = new_game(3, "");
    full->server->most_players = 2;
    for (int i = 0; i < 3; i++) {
        join(full, i, "");
        run(full, 100);
    }
    CHECK(joined_count(full) == 2 && full->people[2].client->reason == XL_FULL);
    full->net.loss = 100;
    join(full, 2, "");
    run(full, 6500);
    CHECK(full->people[2].client->status == XL_OFFLINE && full->people[2].client->reason == XL_NO_ANSWER);
    run(full, 4000);
    CHECK(full->people[0].client->reason == XL_LOST && xl_server_players(full->server) == 0);
    end_game(full);
}

static void test_find(void) {
    game *const g = new_game(1, "x");
    uint8_t packet[XL_PACKET];
    const size_t size = xl_find(packet, 77);
    CHECK(size == 128);
    xl_server_receive(g->server, &g->people[0].address, packet, size, 1000);
    CHECK(g->net.count == 1 && g->net.mails[0].size < size);
    xl_game found;
    CHECK(xl_found(&host_address, g->net.mails[0].bytes, g->net.mails[0].size, 77, &found));
    CHECK(strcmp(found.name, "Test game") == 0 && found.has_password && found.players == 0);
    CHECK(found.most_players == XL_MOST_PLAYERS && found.version == XL_VERSION && found.address.port == XL_PORT);
    CHECK(!xl_found(&host_address, g->net.mails[0].bytes, g->net.mails[0].size, 78, &found));
    g->net.count = 0;
    xl_server_receive(g->server, &g->people[0].address, packet, 40, 1000); /* too short to be answered */
    CHECK(g->net.count == 0);
    end_game(g);
}

static void check_everybody(game *g, const char *where) {
    float worst = 0.0F;
    int missing = 0;
    for (int i = 0; i < g->count; i++) {
        const xl_client *const client = g->people[i].client;
        for (int p = 0; p < g->count; p++) {
            xl_player_state now;
            if (p == client->me) {
                continue;
            }
            if (!xl_player_now(client, (uint8_t)p, g->net.now, &now)) {
                missing++;
                continue;
            }
            /* Whose walk it is can be told from the weapon. */
            const int who = (int)(now.weapon & 0xff);
            /* Against where they were when it was sent. */
            const double shown = (double)g->net.now - client->players[p].track.ahead - client->players[p].track.delay;
            const float off = away(now.position, walker(who, (uint64_t)shown).position);
            worst = off > worst ? off : worst;
            CHECK(client->players[p].track.delay < 400.0);
        }
    }
    printf("  %s: %d missing, worst %.3f m, %.0f kB/s, largest %d\n", where, missing, (double)worst,
           (double)g->net.bytes / 1000.0, g->net.largest);
    CHECK(missing == 0);
    CHECK(worst < 0.35F);
}

static void test_many(int count, int loss, int jitter, const char *where) {
    game *const g = new_game(count, "pw");
    g->every_step = all_walk;
    g->net.loss = loss;
    g->net.jitter = jitter;
    g->net.twice = loss;
    for (int i = 0; i < count; i++) {
        join(g, i, "pw");
        run(g, 30);
    }
    run(g, 3000);
    g->net.broken = loss ? 1 : 0; /* not before, as a password can arrive broken too */
    run(g, loss ? 12000 : 5000);
    CHECK(joined_count(g) == count);
    for (int i = 0; i < count; i++) {
        CHECK(known_to(g, i) == count - 1);
    }
    g->net.bytes = 0;
    run(g, 1000);
    check_everybody(g, where);
    end_game(g);
}

static void fill_build(xl_build *build, int seed, int count) {
    memset(build, 0, sizeof *build);
    build->model = 0x1234567800000000U + (uint64_t)seed;
    memcpy(build->plate, "XYRAL 1", 8);
    build->count = (uint16_t)count;
    for (int i = 0; i < count; i++) {
        build->parts[i] = (uint32_t)((seed * 1000) + i);
    }
}

static int same_build(const xl_build *a, const xl_build *b) {
    return a->model == b->model && a->count == b->count && strcmp(a->plate, b->plate) == 0 &&
           memcmp(a->parts, b->parts, a->count * sizeof a->parts[0]) == 0;
}

static xl_vehicle_state driving(uint64_t now) {
    xl_vehicle_state state;
    float s = 0;
    float c = 0;
    const float angle = (float)(now % 100000) / 1000.0F * 0.5F;
    memset(&state, 0, sizeof state);
    sine(angle, &s, &c);
    state.position.x = 40.0F * c;
    state.position.y = 40.0F * s;
    state.velocity.x = -20.0F * s;
    state.velocity.y = 20.0F * c;
    state.spin.z = 0.5F;
    sine(angle / 2.0F, &state.rotation.z, &state.rotation.w);
    state.steering = 0.25F;
    state.throttle = -0.5F;
    state.flags = XL_ENGINE | XL_SIREN;
    state.health = 90;
    return state;
}

static uint16_t driven;
static int driver;

static void one_drives(game *g) {
    for (int i = 0; i < g->count; i++) {
        xl_player_state state = walker(i, g->net.now);
        if (driven != XL_NO_VEHICLE && i == driver) {
            state.vehicle = driven;
            state.seat = XL_DRIVER;
        } else if (driven != XL_NO_VEHICLE) {
            state.vehicle = driven;
            state.seat = (int8_t)(i % 4);
        }
        xl_client_set_state(g->people[i].client, &state, (uint32_t)g->net.now);
        if (xl_client_owns(g->people[i].client, driven)) {
            const xl_vehicle_state car = driving(g->net.now);
            xl_client_set_vehicle(g->people[i].client, driven, &car, (uint32_t)g->net.now);
        }
    }
}

static void test_vehicles(void) {
    game *const g = new_game(4, "");
    xl_build build;
    xl_build other;
    driven = XL_NO_VEHICLE;
    driver = 0;
    g->every_step = one_drives;
    g->net.loss = 10;
    g->net.jitter = 20;
    for (int i = 0; i < 4; i++) {
        join(g, i, "");
    }
    run(g, 2000);
    CHECK(joined_count(g) == 4);
    fill_build(&build, 7, XL_PARTS);
    driven = xl_client_add_vehicle(g->people[0].client, &build);
    CHECK(driven != XL_NO_VEHICLE);
    run(g, 3000);
    for (int i = 0; i < 4; i++) {
        const xl_vehicle *const car = xl_client_vehicle(g->people[i].client, driven);
        CHECK(car && same_build(&car->build, &build) && car->owner == g->people[0].client->me);
        CHECK(xl_client_owns(g->people[i].client, driven) == (i == 0));
        xl_vehicle_state now;
        if (i > 0 && car) {
            CHECK(xl_vehicle_now(g->people[i].client, car, g->net.now, &now));
            const double shown = (double)g->net.now - car->track.ahead - car->track.delay;
            const xl_vehicle_state right = driving((uint64_t)shown);
            CHECK(away(now.position, right.position) < 0.5F);
            const float turn = (now.rotation.z * right.rotation.z) + (now.rotation.w * right.rotation.w);
            CHECK(turn > 0.999F || turn < -0.999F);
            CHECK(now.flags == (XL_ENGINE | XL_SIREN) && now.health == 90);
            CHECK(now.steering > 0.24F && now.steering < 0.26F && now.throttle < -0.49F);
        }
    }

    /* Another one cannot take the wheel while somebody drives, but can when they have left it. */
    driver = 2;
    run(g, 2000);
    for (int i = 0; i < 4; i++) {
        CHECK(xl_client_owns(g->people[i].client, driven) == (i == 2));
    }
    fill_build(&other, 9, 12);
    xl_client_set_build(g->people[0].client, driven, &other); /* no longer theirs */
    xl_client_set_build(g->people[2].client, driven, &other);
    run(g, 1500);
    const xl_vehicle *const car = xl_client_vehicle(g->people[0].client, driven);
    CHECK(car && same_build(&car->build, &other) && car->owner == g->people[2].client->me);

    /* When the driver goes, a passenger gets it. When nobody is in it, it goes too. */
    xl_client_leave(g->people[2].client);
    run(g, 1500);
    CHECK(car->is_here && car->owner != XL_NOBODY && g->people[0].client->players[car->owner].is_here +
                                                             (car->owner == g->people[0].client->me) == 1);
    const uint16_t gone = driven;
    driven = XL_NO_VEHICLE;
    run(g, 500);
    for (int i = 0; i < 4; i++) {
        if (i != 2 && xl_client_owns(g->people[i].client, gone)) {
            xl_client_remove_vehicle(g->people[i].client, gone);
        }
    }
    run(g, 1500);
    CHECK(!xl_client_vehicle(g->people[0].client, gone) && !xl_client_vehicle(g->people[3].client, gone));

    /* No more than eight each. */
    int added = 0;
    for (int i = 0; i < 12; i++) {
        added += xl_client_add_vehicle(g->people[1].client, &other) != XL_NO_VEHICLE;
    }
    CHECK(added == XL_OWN_VEHICLES);
    run(g, 2000);
    int seen = 0;
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        seen += g->people[3].client->vehicles[i].is_here;
    }
    CHECK(seen == XL_OWN_VEHICLES);
    xl_client_leave(g->people[1].client);
    run(g, 2000);
    seen = 0;
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        seen += g->people[3].client->vehicles[i].is_here;
    }
    CHECK(seen == 0);
    end_game(g);
}

/* Each game has a clock of its own, so what the last owner said of the time does not count any more. */
static uint32_t clock_of(const game *g, int i) {
    return (uint32_t)g->net.now + (i == 1 ? 0U : 4000U);
}

static void one_drives_by_own_clock(game *g) {
    for (int i = 0; i < g->count; i++) {
        xl_player_state state = walker(i, g->net.now);
        state.vehicle = i == driver ? driven : XL_NO_VEHICLE;
        state.seat = XL_DRIVER;
        xl_client_set_state(g->people[i].client, &state, clock_of(g, i));
        if (xl_client_owns(g->people[i].client, driven)) {
            const xl_vehicle_state car = driving(g->net.now);
            xl_client_set_vehicle(g->people[i].client, driven, &car, clock_of(g, i));
        }
    }
}

static void test_other_clock(void) {
    game *const g = new_game(3, "");
    xl_build build;
    xl_vehicle_state now;
    driven = XL_NO_VEHICLE;
    driver = 0;
    g->every_step = one_drives_by_own_clock;
    for (int i = 0; i < 3; i++) {
        join(g, i, "");
        run(g, 100);
    }
    fill_build(&build, 7, 3);
    driven = xl_client_add_vehicle(g->people[0].client, &build);
    run(g, 2000);
    driver = 1;
    run(g, 700);
    for (int i = 0; i < 3; i += 2) { /* it goes on at once, also where it was driven before */
        const xl_vehicle *const car = xl_client_vehicle(g->people[i].client, driven);
        CHECK(car && car->owner == g->people[1].client->me);
        CHECK(car && xl_vehicle_now(g->people[i].client, car, g->net.now, &now));
        CHECK(away(now.position, driving(g->net.now).position) < away(driving(g->net.now).position, driving(g->net.now - 300).position));
    }
    end_game(g);
}

/* A look or another paint is told once, so it has to arrive, also from somebody who talks a lot. */
static void test_told_once(void) {
    game *const g = new_game(2, "");
    xl_look look;
    xl_build build;
    for (int i = 0; i < 2; i++) {
        join(g, i, "");
        run(g, 1100);
    }
    fill_build(&build, 7, 3);
    const uint16_t id = xl_client_add_vehicle(g->people[1].client, &build);
    run(g, 1200);
    for (int i = 0; i < 12; i++) {
        xl_client_chat(g->people[1].client, "spam");
    }
    memset(&look, 0, sizeof look);
    look.model = 0xfeedU;
    xl_client_set_look(g->people[1].client, &look);
    fill_build(&build, 9, 5);
    xl_client_set_build(g->people[1].client, id, &build);
    run(g, 700);
    CHECK(g->people[0].client->players[1].look.model == 0xfeedU);
    const xl_vehicle *const car = xl_client_vehicle(g->people[0].client, id);
    CHECK(car && same_build(&car->build, &build));
    for (int i = 0; i < 400; i++) { /* but not without an end */
        look.model = 1000U + (uint64_t)i;
        xl_client_set_look(g->people[1].client, &look);
        if (i % 8 == 0) {
            run(g, 10);
        }
    }
    const uint8_t version = g->people[0].client->players[1].look_version;
    run(g, 300);
    CHECK((uint8_t)(g->people[0].client->players[1].look_version - version) < 60);
    CHECK(joined_count(g) == 2);
    end_game(g);
}

static void test_messages(void) {
    game *const g = new_game(3, "");
    xl_look look;
    for (int i = 0; i < 3; i++) {
        join(g, i, "");
        run(g, 100);
    }
    memset(&look, 0, sizeof look);
    look.model = 0xfeedU;
    look.count = XL_LOOK;
    for (int i = 0; i < XL_LOOK; i++) {
        look.numbers[i] = (uint32_t)i * 3;
    }
    xl_client_set_look(g->people[1].client, &look);
    run(g, 200);
    CHECK(g->people[0].client->players[1].look.model == 0xfeedU && g->people[0].client->players[1].look.count == XL_LOOK);
    CHECK(g->people[0].client->players[1].look.numbers[95] == 285 && g->people[0].client->players[1].look.numbers[XL_LOOK - 1] == (XL_LOOK - 1) * 3);
    const uint8_t version = g->people[0].client->players[1].look_version;
    look.count = 2;
    xl_client_set_look(g->people[1].client, &look);
    run(g, 200);
    CHECK(g->people[0].client->players[1].look.count == 2 && g->people[0].client->players[1].look_version != version);

    CHECK(xl_client_chat(g->people[0].client, "Hello <b>you</b> \xc3\xa9"));
    run(g, 100);
    for (int i = 0; i < 3; i++) {
        CHECK(g->people[i].chats == 1 && strcmp(g->people[i].last, "Hello <b>you</b> ??") == 0);
    }
    for (int i = 0; i < 40; i++) {
        xl_client_chat(g->people[0].client, "spam");
    }
    run(g, 500);
    CHECK(g->people[1].chats < 14);
    run(g, 1000);
    xl_server_say(g->server, "From the host");
    run(g, 100);
    CHECK(strcmp(g->people[2].last, "From the host") == 0 && g->people[2].event.player == XL_NOBODY);

    CHECK(xl_client_hit(g->people[0].client, 2, 30, 0x55));
    run(g, 100);
    CHECK(g->people[2].hits == 1 && g->people[1].hits == 0 && g->people[2].event.number == 30);
    CHECK(g->people[2].event.other == 0x55 && g->people[2].event.player == 0);
    xl_server_set_pvp(g->server, 0);
    run(g, 100);
    xl_client_hit(g->people[0].client, 2, 30, 0x55);
    run(g, 100);
    CHECK(g->people[2].hits == 1 && !g->people[2].client->is_pvp);

    const xl_animation wave = {11, 22, 1};
    CHECK(xl_client_animate(g->people[2].client, &wave));
    CHECK(xl_client_custom(g->people[2].client, 1, 99, "abc", 3));
    CHECK(xl_client_custom(g->people[2].client, XL_NOBODY, 98, "", 0));
    run(g, 200);
    CHECK(g->people[0].animations == 1 && g->people[1].animations == 1 && g->people[2].animations == 0);
    CHECK(g->people[0].customs == 1 && g->people[1].customs == 2 && g->people[2].customs == 0);

    const xl_world world = {43200, 0x77};
    CHECK(xl_client_set_world(g->people[0].client, &world) && !xl_client_set_world(g->people[1].client, &world));
    run(g, 100);
    CHECK(g->people[1].worlds == 1 && g->people[1].client->world.time == 43200 && g->people[0].worlds == 0);
    CHECK(g->people[1].client->world.weather == 0x77);
    run(g, 3000);
    CHECK(g->people[0].client->players[1].ping > 0 && g->people[0].client->players[1].ping < 60);
    end_game(g);
}

/* While something new goes out all the time, what got lost still has to come soon. */
static void test_lost_message(void) {
    for (int pause = 20; pause <= 500; pause *= 5) {
        game *const g = new_game(2, "");
        g->net.delay = 15;
        join(g, 0, "");
        join(g, 1, "");
        run(g, 1000);
        xl_client_chat(g->people[0].client, "Did you get this?");
        g->net.loss = 100;
        run(g, 20);
        g->net.loss = 0;
        int waited = 0;
        for (; waited < 2000 && g->people[1].chats == 0; waited += pause) {
            xl_client_custom(g->people[0].client, XL_NOBODY, 1, "x", 1);
            run(g, pause);
        }
        CHECK(waited <= 500);
        end_game(g);
    }
}

/* More than there is room for: the parked ones make room, and those with somebody in them stay. */
static void test_too_many_vehicles(void) {
    enum { count = 10 };
    static xl_build build;
    uint16_t driven[count];
    game *const g = new_game(count + 1, "");
    for (int i = 0; i < count; i++) {
        join(g, i, "");
    }
    run(g, 500);
    for (int i = 0; i < count; i++) {
        xl_player_state state;
        memset(&state, 0, sizeof state);
        fill_build(&build, i, 4);
        driven[i] = xl_client_add_vehicle(g->people[i].client, &build);
        state.vehicle = driven[i];
        state.seat = XL_DRIVER;
        state.health = 100;
        xl_client_set_state(g->people[i].client, &state, 50);
    }
    run(g, 1000);
    for (int round = 0; round < XL_OWN_VEHICLES - 1; round++) {
        for (int i = 0; i < count; i++) {
            xl_client_add_vehicle(g->people[i].client, &build);
        }
        run(g, 1000);
    }
    int there = 0;
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        there += g->server->vehicles[i].id != XL_NO_VEHICLE;
    }
    CHECK(there == XL_MOST_VEHICLES);
    for (int i = 0; i < count; i++) {
        CHECK(xl_client_owns(g->people[i].client, driven[i]));
        CHECK(xl_client_vehicle(g->people[(i + 1) % count].client, driven[i]) != NULL);
    }
    join(g, count, "");
    run(g, 500);
    const uint16_t late = xl_client_add_vehicle(g->people[count].client, &build);
    run(g, 500);
    CHECK(xl_client_owns(g->people[count].client, late) && xl_client_vehicle(g->people[0].client, late) != NULL);
    end_game(g);
}

/* Somebody who changes their vehicle all the time. */
static void test_busy_vehicle(void) {
    static xl_build build;
    game *const g = new_game(3, "");
    for (int i = 0; i < 3; i++) {
        join(g, i, "");
    }
    run(g, 500);
    const uint16_t id = xl_client_add_vehicle(g->people[0].client, &build);
    run(g, 500);
    const uint64_t before = g->net.bytes;
    for (int i = 0; i < 500; i++) {
        fill_build(&build, i, XL_PARTS);
        xl_client_set_build(g->people[0].client, id, &build);
        run(g, 10);
    }
    CHECK(g->net.bytes - before < 5 * 60000);
    run(g, 1000);
    const xl_vehicle *const seen = xl_client_vehicle(g->people[1].client, id);
    CHECK(seen && seen->build.model == build.model && memcmp(seen->build.parts, build.parts, sizeof build.parts) == 0);
    end_game(g);
}

/* A time that does not exist from a host that does not care. */
static void test_wrong_time(void) {
    game *const g = new_game(2, "");
    join(g, 0, "");
    run(g, 200);
    join(g, 1, "");
    run(g, 500);
    const int before = g->people[1].worlds;
    g->server->world.time = 0x80000000U;
    g->server->has_world = 1;
    g->server->world_version++;
    run(g, 500);
    CHECK(g->people[1].worlds == before && g->people[1].client->world.time < 86400);
    CHECK(g->people[1].client->status == XL_JOINED);
    end_game(g);
}

static void test_same_place(void) {
    game *const g = new_game(3, "");
    join(g, 0, "");
    join(g, 1, "");
    run(g, 300);
    g->net.loss = 100;
    xl_server_kick(g->server, g->people[1].client->me);
    run(g, 50);
    g->net.loss = 0;
    join(g, 2, "");
    run(g, 800);
    CHECK(known_to(g, 0) == 1 && strcmp(g->people[0].client->players[1].name, "Player 2") == 0);
    CHECK(g->people[0].left == 1 && g->people[0].joined == 2);
    CHECK(g->people[2].client->status == XL_JOINED);
    /* The kicked one never heard of it, and notices by itself. */
    run(g, 11000);
    CHECK(g->people[1].client->status == XL_OFFLINE && g->people[1].client->reason == XL_LOST);
    end_game(g);
}

/* A game that is paused stops telling where it is, and later goes on with a clock that has moved on. */
static void test_pause(void) {
    game *const g = new_game(2, "");
    xl_player_state now;
    g->every_step = all_walk;
    join(g, 0, "");
    join(g, 1, "");
    run(g, 2000);
    g->every_step = NULL;
    run(g, 20000);
    CHECK(joined_count(g) == 2);
    CHECK(xl_player_now(g->people[0].client, 1, g->net.now, &now) && now.velocity.x == 0.0F && now.velocity.y == 0.0F);
    const xl_vector stays = now.position;
    run(g, 500);
    CHECK(xl_player_now(g->people[0].client, 1, g->net.now, &now) && away(stays, now.position) < 0.001F);
    g->every_step = all_walk;
    run(g, 1000);
    CHECK(xl_player_now(g->people[0].client, 1, g->net.now, &now));
    CHECK(away(now.position, walker(1, g->net.now).position) < 1.5F);
    end_game(g);
}

/* Anything may come in from anywhere. */
static void test_nonsense(void) {
    game *const g = new_game(3, "");
    static uint8_t bytes[XL_PACKET + 10];
    g->every_step = all_walk;
    join(g, 0, "");
    join(g, 1, "");
    run(g, 500);
    for (int i = 0; i < 30000; i++) {
        const size_t size = dice(XL_PACKET + 10);
        random_bytes(bytes, size);
        if (size > 6 && dice(2)) {
            memcpy(bytes, "XLNK", 4);
            bytes[4] = (uint8_t)(1 + dice(8));
            bytes[5] = XL_VERSION;
        } else if (size > 2) {
            bytes[0] = 0xd7;
            bytes[1] = XL_VERSION;
        }
        g->net.count = 0;
        xl_server_receive(g->server, &g->people[dice(3)].address, bytes, size, g->net.now);
        xl_client_receive(g->people[dice(2)].client, &host_address, bytes, size, g->net.now);
    }
    g->net.count = 0;
    run(g, 1000);
    CHECK(joined_count(g) == 2 && known_to(g, 0) == 1);

    /* From somebody who is in, and so with the right key: records and messages that make no sense. */
    for (int round = 0; round < 3000; round++) {
        xl_client *const bad = g->people[2].client;
        if (bad->status != XL_JOINED) {
            join(g, 2, "");
            run(g, 200);
            CHECK(bad->status == XL_JOINED);
        }
        xl_channel *const channel = &bad->channel;
        static uint8_t out[XL_PACKET];
        size_t size = 10;
        out[0] = 0xd7;
        out[1] = XL_VERSION;
        for (int i = 0; i < 8; i++) {
            out[2 + i] = (uint8_t)(channel->next_number >> (8 * i));
        }
        static const uint8_t types[] = {1, 2, 3, 0x10, 0x11, 0x12, 0x20, 0x21, 0x55};
        for (int i = 0; i < 4; i++) {
            const size_t body = dice(260);
            const uint8_t type = types[dice(sizeof types)];
            out[size] = type == 3 && dice(20) ? 1 : type;
            out[size + 1] = (uint8_t)body;
            out[size + 2] = (uint8_t)(body >> 8);
            random_bytes(out + size + 3, body);
            if (type == 0x20 && body > 20) {
                const uint32_t at = g->server->members[bad->me].channel.stream.received;
                const size_t inner = dice(3) ? body - 7 : dice(65536);
                for (int b = 0; b < 4; b++) {
                    out[size + 3 + (size_t)b] = (uint8_t)(at >> (8 * b));
                }
                out[size + 7] = (uint8_t)(0x40 + dice(16));
                out[size + 8] = (uint8_t)inner;
                out[size + 9] = (uint8_t)(inner >> 8);
            }
            size += 3 + body;
        }
        xl_seal(channel->send_key, channel->next_number, out, 10, out + 10, size - 10, out + size);
        channel->next_number++;
        xl_server_receive(g->server, &g->people[2].address, out, size + XL_TAG, g->net.now);
        if (round % 4 == 0) {
            run(g, 10);
        }
    }
    g->people[2].client->status = XL_OFFLINE;
    run(g, 12000);
    CHECK(g->people[0].client->status == XL_JOINED && g->people[1].client->status == XL_JOINED);
    CHECK(known_to(g, 0) == 1 && known_to(g, 1) == 1);

    /* The same from a host, to a player. */
    for (int round = 0; round < 3000; round++) {
        xl_client *const client = g->people[1].client;
        xl_server *const server = g->server;
        if (client->status != XL_JOINED) {
            join(g, 1, "");
            run(g, 300);
            CHECK(client->status == XL_JOINED);
        }
        xl_channel *const channel = &server->members[client->me].channel;
        static uint8_t out[XL_PACKET];
        size_t size = 10;
        out[0] = 0xd7;
        out[1] = XL_VERSION;
        for (int i = 0; i < 8; i++) {
            out[2 + i] = (uint8_t)(channel->next_number >> (8 * i));
        }
        static const uint8_t types[] = {1, 2, 0x10, 0x11, 0x12, 0x20, 0x20, 0x21};
        for (int i = 0; i < 3; i++) {
            const size_t body = dice(300);
            const uint8_t type = types[dice(sizeof types)];
            out[size] = type;
            out[size + 1] = (uint8_t)body;
            out[size + 2] = (uint8_t)(body >> 8);
            random_bytes(out + size + 3, body);
            if (type == 0x20 && body > 20) {
                const uint32_t at = client->channel.stream.received;
                const size_t inner = dice(3) ? body - 7 : dice(65536);
                for (int b = 0; b < 4; b++) {
                    out[size + 3 + (size_t)b] = (uint8_t)(at >> (8 * b));
                }
                out[size + 7] = (uint8_t)(0x41 + dice(15));
                out[size + 8] = (uint8_t)inner;
                out[size + 9] = (uint8_t)(inner >> 8);
            }
            size += 3 + body;
        }
        xl_seal(channel->send_key, channel->next_number, out, 10, out + 10, size - 10, out + size);
        channel->next_number++;
        xl_client_receive(client, &host_address, out, size + XL_TAG, g->net.now);
        for (int p = 0; p < XL_MOST_PLAYERS; p++) {
            xl_player_state now;
            if (xl_player_now(client, (uint8_t)p, g->net.now, &now)) {
                CHECK(now.position.x == now.position.x && now.heading > -3.3F && now.heading < 3.3F);
            }
        }
        for (int v = 0; v < XL_MOST_VEHICLES; v++) {
            xl_vehicle_state now;
            if (xl_vehicle_now(client, &client->vehicles[v], g->net.now, &now)) {
                CHECK(now.rotation.w == now.rotation.w && now.position.x == now.position.x);
            }
        }
        if (round % 4 == 0) {
            run(g, 10);
        }
    }
    end_game(g);
}

/* A packet that was caught and is sent again does nothing. */
static void test_again(void) {
    game *const g = new_game(2, "");
    static mail kept[64];
    int count = 0;
    join(g, 0, "");
    for (int t = 0; t < 40; t++) {
        g->net.now += 10;
        xl_client_update(g->people[0].client, g->net.now);
        xl_server_update(g->server, g->net.now);
        for (int i = 0; i < g->net.count && count < 64; i++) {
            if (g->net.mails[i].to.ip[3] == host_address.ip[3] && g->net.mails[i].at == g->net.now + 3) {
                kept[count++] = g->net.mails[i];
            }
        }
        deliver(g);
    }
    CHECK(g->people[0].client->status == XL_JOINED && count >= 3);
    const uint32_t joined = g->server->next_number;
    const uint64_t newest = g->server->members[0].channel.newest;
    for (int round = 0; round < 2; round++) {
        for (int i = 0; i < count; i++) {
            static mail one;
            one = kept[i];
            xl_server_receive(g->server, &one.from, one.bytes, one.size, g->net.now);
        }
    }
    CHECK(g->server->next_number == joined && g->server->members[0].channel.newest == newest);
    xl_client_leave(g->people[0].client);
    run(g, 100);
    CHECK(xl_server_players(g->server) == 0);
    for (int i = 0; i < count; i++) { /* also not when they have left */
        static mail one;
        one = kept[i];
        xl_server_receive(g->server, &one.from, one.bytes, one.size, g->net.now);
    }
    CHECK(xl_server_players(g->server) == 0);
    end_game(g);
}

void test_link(void) {
    test_numbers();
    test_find();
    test_join();
    test_refused();
    test_again();
    test_messages();
    test_same_place();
    test_pause();
    test_vehicles();
    test_other_clock();
    test_told_once();
    test_lost_message();
    test_too_many_vehicles();
    test_busy_vehicle();
    test_wrong_time();
    test_many(12, 0, 5, "12 players, good network");
    test_many(32, 0, 10, "32 players, good network");
    test_many(16, 8, 40, "16 players, 8 % lost and 40 ms jitter");
    test_nonsense();
}
