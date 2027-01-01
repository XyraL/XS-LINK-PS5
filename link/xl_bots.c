#include "xl_bots.h"

#include <string.h>

#include "xl_socket.h"

enum {
    drivers = 2, /* who drive a car of their own, as the one who is followed does */
    riders = 2,  /* who get into the car of the one who is followed */
    full_health = 100,
    dead_for = 6000, /* milliseconds */
    between_bots = 400,
    first_delay = 2500,
    more_delay = 900,
    too_late = 15000,
};

static xl_address address_of(int bot) {
    const xl_address address = {{0, 77, 0, (uint8_t)(bot + 1)}, (uint16_t)(40000 + bot)};
    return address;
}

static int bot_at(const xl_address *address) {
    const int bot = (int)address->port - 40000;
    return address->ip[0] == 0 && address->ip[1] == 77 && bot >= 0 && bot < XL_MOST_BOTS ? bot : -1;
}

static int is_bot(const xl_member *member) {
    return bot_at(&member->address) >= 0;
}

void xl_bots_start(xl_bots *bots, xl_server *server, const char *password) {
    memset(bots, 0, sizeof *bots);
    for (size_t i = 0; password && password[i] && i + 1 < sizeof bots->password; i++) {
        bots->password[i] = password[i];
    }
    bots->server = server;
    bots->followed = XL_NOBODY;
}

void xl_bots_set_count(xl_bots *bots, int count) {
    bots->wanted = count < 0 ? 0 : count > XL_MOST_BOTS ? XL_MOST_BOTS : count;
}

static void send_to_server(void *context, const xl_address *to, const uint8_t *bytes, size_t size) {
    xl_bot *const bot = (xl_bot *)context;
    xl_bots *const bots = bot->all;
    const xl_address from = address_of((int)(bot - bots->bots));
    uint8_t copy[XL_PACKET];
    (void)to;
    if (size <= sizeof copy) {
        memcpy(copy, bytes, size);
        xl_server_receive(bots->server, &from, copy, size, bots->now);
    }
}

int xl_bots_has(const xl_address *address) {
    return bot_at(address) >= 0;
}

int xl_bots_take(xl_bots *bots, const xl_address *to, const uint8_t *bytes, size_t size) {
    const int place = bot_at(to);
    uint8_t copy[XL_PACKET];
    if (place < 0) {
        return 0;
    }
    if (bots->bots[place].is_here && size <= sizeof copy) {
        memcpy(copy, bytes, size);
        xl_client_receive(&bots->bots[place].client, &bots->bots[place].client.server, copy, size, bots->now);
    }
    return 1;
}

static void say_later(xl_bot *bot, const char *start, const char *rest, uint64_t at) {
    size_t used = 0;
    for (; *start && used + 1 < sizeof bot->says; start++) {
        bot->says[used++] = *start;
    }
    for (; *rest && used + 1 < sizeof bot->says; rest++) {
        bot->says[used++] = *rest;
    }
    bot->says[used] = '\0';
    bot->says_at = at;
}

static void on_event(void *context, const xl_event *event) {
    xl_bot *const bot = (xl_bot *)context;
    xl_bots *const bots = bot->all;
    const int is_first = bot == &bots->bots[0];
    if (event->kind == XL_EVENT_HIT && bot->dead_until == 0) {
        bot->health = (uint8_t)(event->number >= bot->health ? 0 : bot->health - event->number);
        if (bot->health == 0) {
            bot->dead_until = bots->now + dead_for;
        }
    } else if (event->kind == XL_EVENT_CHAT && is_first && event->player == bots->followed) {
        say_later(bot, "I read: ", event->text, bots->now + 1200);
    }
}

static void add_bot(xl_bots *bots, int place) {
    static const char digits[] = "0123456789";
    xl_bot *const bot = &bots->bots[place];
    char name[] = "Practice 00";
    uint8_t random[32];
    const xl_address server = {{0, 77, 1, 1}, XL_PORT}; /* nothing is ever sent there */
    name[9] = digits[((place + 1) / 10) % 10];
    name[10] = digits[(place + 1) % 10];
    memset(bot, 0, sizeof *bot);
    bot->all = bots;
    if (!xl_random(random, sizeof random)) {
        return;
    }
    xl_client_join(&bot->client, &server, name, bots->password, "Practice player", random, send_to_server, on_event,
                   bot, bots->now);
    bot->client.cannot_lead = 1;
    bot->health = full_health;
    bot->is_here = 1;
}

static float squared(const xl_vector *a, const xl_vector *b) {
    const float x = a->x - b->x;
    const float y = a->y - b->y;
    const float z = a->z - b->z;
    return (x * x) + (y * y) + (z * z);
}

/* --- What the one who is followed did --- */

static const xl_shared_vehicle *shared_vehicle(const xl_server *server, uint16_t id) {
    for (int i = 0; id != XL_NO_VEHICLE && i < XL_MOST_VEHICLES; i++) {
        if (server->vehicles[i].id == id) {
            return &server->vehicles[i];
        }
    }
    return NULL;
}

static void choose_followed(xl_bots *bots) {
    const xl_server *const server = bots->server;
    int best = -1;
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        const xl_member *const member = &server->members[i];
        if (member->is_here && member->has_state && !is_bot(member) &&
            (best < 0 || member->number < server->members[best].number)) {
            best = i;
        }
    }
    if (best < 0) {
        bots->followed = XL_NOBODY;
        return;
    }
    if (bots->followed != best || bots->followed_turn != server->members[best].turn) {
        bots->followed = (uint8_t)best;
        bots->followed_turn = server->members[best].turn;
        bots->first = bots->end;
        bots->last_number = server->members[best].state_number - 1;
    }
}

static void record_followed(xl_bots *bots) {
    const xl_member *const member = &bots->server->members[bots->followed];
    if (member->state_number == bots->last_number) {
        return;
    }
    bots->last_number = member->state_number;
    if (bots->end != bots->first) {
        const int32_t step = (int32_t)(member->state_time - bots->record[(bots->end - 1) % XL_RECORD].time);
        if (step <= 0 || step > 10000) {
            bots->first = bots->end; /* another clock */
        }
    }
    xl_recorded *const added = &bots->record[bots->end % XL_RECORD];
    memset(added, 0, sizeof *added);
    added->time = member->state_time;
    added->player = member->state;
    const xl_shared_vehicle *const vehicle = shared_vehicle(bots->server, member->state.vehicle);
    if (vehicle && vehicle->has_state && member->state.seat == XL_DRIVER) {
        added->is_driving = 1;
        added->vehicle = vehicle->state;
    }
    bots->end++;
    bots->newest_at = bots->now;
    if (bots->end - bots->first > XL_RECORD) {
        bots->first = bots->end - XL_RECORD;
    }
}

static const xl_recorded *newest(const xl_bots *bots) {
    return &bots->record[(bots->end - 1) % XL_RECORD];
}

/* How many milliseconds before the newest state. */
static double before_newest(const xl_bots *bots, const xl_recorded *one) {
    return (double)(uint32_t)(newest(bots)->time - one->time);
}

static float halfway(float a, float b, float share) {
    return a + ((b - a) * share);
}

static xl_vector between_places(const xl_vector *a, const xl_vector *b, float share) {
    const xl_vector out = {halfway(a->x, b->x, share), halfway(a->y, b->y, share), halfway(a->z, b->z, share)};
    return squared(a, b) < 20.0F * 20.0F ? out : *a;
}

/* `before` is in milliseconds before the newest state. */
static xl_recorded look_up(const xl_bots *bots, double before) {
    uint32_t low = bots->first;
    uint32_t high = bots->end - 1;
    while (low < high) { /* the last one that is not later */
        const uint32_t middle = low + ((high - low + 1) / 2);
        if (before_newest(bots, &bots->record[middle % XL_RECORD]) >= before) {
            low = middle;
        } else {
            high = middle - 1;
        }
    }
    xl_recorded out = bots->record[low % XL_RECORD];
    if (low + 1 < bots->end) {
        const xl_recorded *const next = &bots->record[(low + 1) % XL_RECORD];
        const double length = (double)(uint32_t)(next->time - out.time);
        const double done = before_newest(bots, &out) - before;
        const float share = length > 0.0 && done > 0.0 ? (float)(done < length ? done / length : 1.0) : 0.0F;
        out.player.position = between_places(&out.player.position, &next->player.position, share);
        if (out.is_driving && next->is_driving) {
            out.vehicle.position = between_places(&out.vehicle.position, &next->vehicle.position, share);
        }
    }
    return out;
}

/* --- What they do --- */

static void leave_vehicle(xl_bot *bot, uint64_t now) {
    if (bot->state.vehicle == bot->vehicle && bot->vehicle != XL_NO_VEHICLE && bot->parked_at == 0) {
        bot->parked_at = now;
        memset(&bot->vehicle_state.velocity, 0, sizeof bot->vehicle_state.velocity);
        memset(&bot->vehicle_state.spin, 0, sizeof bot->vehicle_state.spin);
        bot->vehicle_state.throttle = 0.0F;
        bot->vehicle_state.flags = 0;
    }
    bot->state.vehicle = XL_NO_VEHICLE;
    bot->state.seat = 0;
}

static void stand_still(xl_player_state *state) {
    memset(&state->velocity, 0, sizeof state->velocity);
    state->flags &= (uint16_t) ~(XL_SPRINTING | XL_FALLING | XL_CLIMBING);
}

static void ride(xl_bot *bot, const xl_shared_vehicle *vehicle, int seat) {
    bot->state.vehicle = vehicle->id;
    bot->state.seat = (int8_t)seat;
    bot->state.position = vehicle->state.position;
    bot->state.velocity = vehicle->state.velocity;
    bot->state.flags = 0;
}

/* Stays behind the one who is followed, and behind those in front. */
static int is_too_close(const xl_bots *bots, int place, const xl_recorded *there) {
    const xl_member *const member = &bots->server->members[bots->followed];
    const float gap = there->is_driving ? 10.0F + (10.0F * (float)place) : 1.8F + (1.2F * (float)place);
    if (squared(&there->player.position, &member->state.position) < gap * gap) {
        return 1;
    }
    for (int i = 0; there->is_driving && i < XL_MOST_VEHICLES; i++) {
        const xl_shared_vehicle *const vehicle = &bots->server->vehicles[i];
        if (vehicle->id != XL_NO_VEHICLE && vehicle->has_state && vehicle->id != bots->bots[place].vehicle &&
            squared(&there->vehicle.position, &vehicle->state.position) < 9.0F * 9.0F) {
            return 1;
        }
    }
    return 0;
}

static void drive(xl_bots *bots, int place, const xl_recorded *there, int is_held) {
    xl_bot *const bot = &bots->bots[place];
    const xl_member *const member = &bots->server->members[bots->followed];
    const xl_shared_vehicle *const model = shared_vehicle(bots->server, member->state.vehicle);
    if (bot->parked_at != 0 || !xl_client_owns(&bot->client, bot->vehicle)) {
        xl_client_remove_vehicle(&bot->client, bot->vehicle);
        bot->vehicle = model ? xl_client_add_vehicle(&bot->client, &model->build) : XL_NO_VEHICLE;
        bot->parked_at = 0;
    }
    if (bot->vehicle == XL_NO_VEHICLE) {
        stand_still(&bot->state);
        return;
    }
    if (!is_held) {
        bot->vehicle_state = there->vehicle;
    } else {
        memset(&bot->vehicle_state.velocity, 0, sizeof bot->vehicle_state.velocity);
        memset(&bot->vehicle_state.spin, 0, sizeof bot->vehicle_state.spin);
        bot->vehicle_state.throttle = 0.0F;
        bot->vehicle_state.flags |= XL_BRAKE;
    }
    bot->state.vehicle = bot->vehicle;
    bot->state.seat = XL_DRIVER;
    bot->state.position = bot->vehicle_state.position;
    bot->state.velocity = bot->vehicle_state.velocity;
    bot->state.flags = 0;
}

static void follow(xl_bots *bots, int place, double passed) {
    xl_bot *const bot = &bots->bots[place];
    const xl_recorded *const last = newest(bots);
    const double since = (double)(bots->now - bots->newest_at);
    const double wanted = (double)(first_delay + (more_delay * place));
    const xl_member *const member = &bots->server->members[bots->followed];
    const int drives_now = last->is_driving;

    /* Into the car of the one who is followed, or that of another one. */
    if (drives_now && place >= drivers) {
        const int is_rider = place < drivers + riders;
        const xl_bot *const other = place < 2 * drivers + riders ? &bots->bots[place - drivers - riders] : NULL;
        const uint16_t id = is_rider ? member->state.vehicle : other ? other->state.vehicle : XL_NO_VEHICLE;
        const xl_shared_vehicle *const vehicle = shared_vehicle(bots->server, id);
        if (vehicle && vehicle->has_state) {
            ride(bot, vehicle, is_rider ? place - drivers : 0);
            bot->is_riding = 1;
        } else {
            leave_vehicle(bot, bots->now);
            stand_still(&bot->state);
        }
        bot->at = wanted;
        return;
    }
    if (bot->is_riding) {
        bot->is_riding = 0;
        bot->at = wanted < before_newest(bots, &bots->record[bots->first % XL_RECORD])
                      ? wanted
                      : before_newest(bots, &bots->record[bots->first % XL_RECORD]);
        leave_vehicle(bot, bots->now);
    }

    /* `at` is how long before now it happened. Standing still, it grows. */
    const double oldest = before_newest(bots, &bots->record[bots->first % XL_RECORD]) + since;
    double at = bot->at;
    if (at > (double)too_late || at > oldest) {
        at = wanted < oldest ? wanted : oldest;
    }
    const double step = at > wanted + 200.0 ? passed * 0.25 : 0.0; /* catch up */
    const double next = at - step > 0.0 ? at - step : 0.0;
    const xl_recorded there = look_up(bots, next > since ? next - since : 0.0);
    const int is_held = is_too_close(bots, place, &there);
    if (is_held) {
        bot->at = at + passed;
        bot->holds_since = bot->holds_since == 0 ? bots->now : bot->holds_since;
    } else {
        bot->at = next;
        bot->holds_since = 0;
    }
    if (there.is_driving) {
        drive(bots, place, &there, is_held);
        /* The one who is followed has stopped and got out. */
        if (is_held && !drives_now && bots->now - bot->holds_since > 3000) {
            bot->at = wanted;
            bot->holds_since = 0;
            leave_vehicle(bot, bots->now);
        }
        return;
    }
    if (bot->state.vehicle != XL_NO_VEHICLE) {
        leave_vehicle(bot, bots->now);
    }
    if (is_held && bot->has_look) {
        stand_still(&bot->state);
        return;
    }
    bot->state = there.player;
    bot->state.vehicle = XL_NO_VEHICLE;
    bot->state.seat = 0;
}

static void update_bot(xl_bots *bots, int place, double passed) {
    xl_bot *const bot = &bots->bots[place];
    const xl_member *const member = bots->followed < XL_MOST_PLAYERS ? &bots->server->members[bots->followed] : NULL;
    if (bot->client.status == XL_JOINED && member && bots->end != bots->first) {
        if (bot->dead_until != 0 && bots->now >= bot->dead_until) {
            bot->dead_until = 0;
            bot->health = full_health;
        }
        if (bot->dead_until == 0) {
            follow(bots, place, passed);
        } else {
            leave_vehicle(bot, bots->now);
            stand_still(&bot->state);
        }
        if (!bot->has_look) {
            bot->has_look = 1;
            if (place % 2 == 0 && member->look.model != 0) { /* the others look like anybody */
                xl_client_set_look(&bot->client, &member->look);
            }
            if (place == 0) {
                say_later(bot, "Hi! We do what you do.", "", bots->now + 2000);
            }
        }
        bot->state.health = bot->health;
        bot->state.flags = (uint16_t)((bot->state.flags & ~(XL_DEAD | XL_PAUSED)) | (bot->dead_until ? XL_DEAD : 0));
        xl_client_set_state(&bot->client, &bot->state, (uint32_t)bots->now);
        if (bot->vehicle != XL_NO_VEHICLE) {
            xl_client_set_vehicle(&bot->client, bot->vehicle, &bot->vehicle_state, (uint32_t)bots->now);
            if (bot->parked_at != 0 && bots->now - bot->parked_at > 20000) {
                xl_client_remove_vehicle(&bot->client, bot->vehicle);
                bot->vehicle = XL_NO_VEHICLE;
                bot->parked_at = 0;
            }
        }
    }
    if (bot->says_at != 0 && bots->now >= bot->says_at && xl_client_chat(&bot->client, bot->says)) {
        bot->says_at = 0;
    }
    xl_client_update(&bot->client, bots->now);
}

void xl_bots_update(xl_bots *bots, uint64_t now) {
    const double passed = bots->now == 0 || now - bots->now > 1000 ? 0.0 : (double)(now - bots->now);
    bots->now = now;
    if (bots->wanted == 0 && bots->count == 0) {
        return;
    }
    if (now - bots->added_at >= between_bots && bots->count != bots->wanted) {
        bots->added_at = now;
        if (bots->count < bots->wanted) {
            add_bot(bots, bots->count++);
        } else {
            xl_bot *const last = &bots->bots[--bots->count];
            xl_client_leave(&last->client);
            last->is_here = 0;
        }
    }
    choose_followed(bots);
    if (bots->followed != XL_NOBODY) {
        record_followed(bots);
    }
    for (int i = 0; i < bots->count; i++) {
        if (bots->bots[i].is_here) {
            update_bot(bots, i, passed);
        }
    }
}
