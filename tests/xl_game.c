#include "xl_game.h"

static uint32_t dice_state = 12345;

uint32_t dice(uint32_t sides) {
    dice_state ^= dice_state << 13;
    dice_state ^= dice_state >> 17;
    dice_state ^= dice_state << 5;
    return dice_state % sides;
}

void random_bytes(uint8_t *out, size_t size) {
    for (size_t i = 0; i < size; i++) {
        out[i] = (uint8_t)dice(256);
    }
}

const xl_address host_address = {{10, 0, 0, 1}, XL_PORT};

void post(network *net, const xl_address *from, const xl_address *to, const uint8_t *bytes, size_t size) {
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
    who->voices += event->kind == XL_EVENT_VOICE;
    who->orders += event->kind == XL_EVENT_ORDER;
    if (event->kind == XL_EVENT_CHAT) {
        who->chats++;
        memcpy(who->last, event->text, sizeof who->last);
    }
}

game *new_game(int count, const char *password) {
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

void end_game(game *g) {
    for (int i = 0; i < XL_MOST_PLAYERS + 4; i++) {
        free(g->people[i].client);
    }
    free(g->server);
    free(g->net.mails);
    free(g);
}

void join(game *g, int i, const char *password) {
    uint8_t random[32];
    char name[XL_NAME];
    random_bytes(random, sizeof random);
    snprintf(name, sizeof name, "Player %d", i);
    xl_client_join(g->people[i].client, &host_address, name, password, "Test", random, send_from_person, on_event,
                   &g->people[i], g->net.now);
}

void deliver(game *g) {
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

void run(game *g, int milliseconds) {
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

int joined_count(const game *g) {
    int count = 0;
    for (int i = 0; i < g->count; i++) {
        count += g->people[i].client->status == XL_JOINED;
    }
    return count;
}

/* How many others somebody knows. */
int known_to(const game *g, int i) {
    int count = 0;
    for (int p = 0; p < XL_MOST_PLAYERS; p++) {
        count += g->people[i].client->players[p].is_here;
    }
    return count;
}

/* --- Somebody who walks in a circle --- */

static const float walk_speed = 4.0F;

void sine(float angle, float *s, float *c) {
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

xl_player_state walker(int i, uint64_t now) {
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

void all_walk(game *g) {
    for (int i = 0; i < g->count; i++) {
        const xl_player_state state = walker(i, g->net.now);
        xl_client_set_state(g->people[i].client, &state, (uint32_t)g->net.now);
    }
}

float away(xl_vector a, xl_vector b) {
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
