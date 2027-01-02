/* XyraLink: see xyralink.h for how to use it and docs/PROTOCOL.md for what is sent. */
#include "xyralink.h"

#include <string.h>

#include "xl_wire.h"

/* The kinds of packets. */
enum { find_packet = 1, here_packet, hello_packet, challenge_packet, join_packet, refused_packet };
enum { data_packet = 0xd7 }; /* the first byte of everything that is encrypted */

/* What is in an encrypted packet. */
enum {
    ping_record = 0x01,
    pong_record = 0x02,
    bye_record = 0x03,
    player_record = 0x10,
    vehicle_record = 0x11,
    pings_record = 0x12,
    voice_record = 0x13,
    stream_record = 0x20,
    confirm_record = 0x21,
};

/* What must arrive. The numbers stay the same forever. */
enum {
    welcome_message = 0x40,
    settings_message = 0x41,
    player_message = 0x42,
    gone_message = 0x43,
    look_message = 0x44,
    vehicle_message = 0x45,
    vehicle_gone_message = 0x46,
    owner_message = 0x47,
    chat_message = 0x48,
    hit_message = 0x49,
    animation_message = 0x4a,
    custom_message = 0x4b,
    world_message = 0x4c,
    leader_message = 0x4d,
    command_message = 0x50,
    level_message = 0x51,
    order_message = 0x52,
};

enum {
    header_size = 6,
    open_size = 10,    /* of an encrypted packet: what can be read by everybody */
    asking_size = 128, /* an answer is never longer than the question */
    cookie_size = 24,
    join_body_size = 64, /* two names, flags and room for more */
    cannot_lead_flag = 1,
    knows_orders_flag = 2,
    hears_flag = 1, /* in a voice record */
};

enum {
    state_every = 25, /* milliseconds, and then with the next update */
    still_every = 200,  /* the same for somebody who stands still */
    parked_every = 500, /* and for a vehicle that does */
    send_every = 20,
    forward_every = 10, /* for the host, while there are few players */
    crowd = 13,         /* players from which on it sends less of each */
    ask_every = 300,
    give_up_after = 6000,
    lost_after = 10000,
    ping_every = 1000,
    quiet_at_most = 250,
    cookie_lasts = 10000,
    hearing_every = 2000, /* a listener says so, as long as it is so */
    hearing_lasts = 6000,
    talking_lasts = 400, /* for the host, after the last piece of a voice */
    world_every = 10000, /* when the host has the time */
};

/* What one player may send in a second. */
enum { most_packets = 300, most_messages = 60, most_voices = 70 };

static const uint8_t magic[4] = {'X', 'L', 'N', 'K'};

/* --- Small help --- */

static void copy_text(char *out, const char *text, size_t room) {
    size_t used = 0;
    for (; text && text[used] != '\0' && used + 1 < room; used++) {
        const uint8_t letter = (uint8_t)text[used];
        out[used] = letter >= 32 && letter < 127 ? (char)letter : '?';
    }
    memset(out + used, 0, room - used);
}

static int is_same_address(const xl_address *a, const xl_address *b) {
    return memcmp(a->ip, b->ip, sizeof a->ip) == 0 && a->port == b->port;
}

static float distance_squared(const xl_vector *a, const xl_vector *b) {
    const float x = a->x - b->x;
    const float y = a->y - b->y;
    const float z = a->z - b->z;
    return (x * x) + (y * y) + (z * z);
}

static float root(float value) {
    /* Without the math library: good to 1 in 10 million after these steps. */
    union {
        float number;
        uint32_t bits;
    } guess;
    if (!(value > 0.0F)) {
        return 0.0F;
    }
    guess.number = value;
    guess.bits = (guess.bits >> 1) + 0x1fbd1df5U;
    for (int i = 0; i < 3; i++) {
        guess.number = 0.5F * (guess.number + (value / guess.number));
    }
    return guess.number;
}

static float within_turn(float angle) {
    const float half = 3.14159265F;
    if (!(angle > -1000.0F && angle < 1000.0F)) {
        return 0.0F;
    }
    while (angle > half) {
        angle -= 2.0F * half;
    }
    while (angle < -half) {
        angle += 2.0F * half;
    }
    return angle;
}

const char *xl_reason_text(xl_reason reason) {
    switch (reason) {
    case XL_LEFT:
        return "left";
    case XL_NO_ANSWER:
        return "nobody answers there";
    case XL_LOST:
        return "lost the connection";
    case XL_FULL:
        return "the game is full";
    case XL_WRONG_PASSWORD:
        return "wrong password";
    case XL_OTHER_VERSION:
        return "the other one has another version";
    case XL_KICKED:
        return "kicked";
    case XL_CLOSED:
        return "the host closed the game";
    default:
        return "";
    }
}

int xl_read_address(const char *text, xl_address *out) {
    uint32_t parts[5] = {0, 0, 0, 0, XL_PORT};
    int part = 0;
    int digits = 0;
    for (; *text == ' '; text++) {
    }
    for (;; text++) {
        const char letter = *text;
        if (letter >= '0' && letter <= '9') {
            parts[part] = digits == 0 ? (uint32_t)(letter - '0') : (parts[part] * 10) + (uint32_t)(letter - '0');
            if (++digits > 5 || parts[part] > (part == 4 ? 65535U : 255U)) {
                return 0;
            }
        } else if (digits > 0 && ((letter == '.' && part < 3) || (letter == ':' && part == 3))) {
            part++;
            digits = 0;
        } else if (digits > 0 && part >= 3 && (letter == '\0' || letter == ' ')) {
            break;
        } else {
            return 0;
        }
    }
    if (parts[4] == 0) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        out->ip[i] = (uint8_t)parts[i];
    }
    out->port = (uint16_t)parts[4];
    return 1;
}

static char *write_number(char *out, uint32_t value) {
    char digits[10];
    int count = 0;
    do {
        digits[count++] = (char)('0' + (value % 10));
        value /= 10;
    } while (value != 0);
    while (count > 0) {
        *out++ = digits[--count];
    }
    return out;
}

void xl_write_address(const xl_address *address, char *out) {
    for (int i = 0; i < 4; i++) {
        out = write_number(out, address->ip[i]);
        *out++ = i < 3 ? '.' : ':';
    }
    *write_number(out, address->port) = '\0';
}

/* --- Packets that are not encrypted --- */

static void put_header(xl_writer *writer, int kind) {
    xl_put(writer, magic, sizeof magic);
    xl_put8(writer, (uint32_t)kind);
    xl_put8(writer, XL_VERSION);
}

/* Returns the kind, or 0 when it is not one of ours. */
static int get_header(xl_reader *reader, uint8_t *version) {
    uint8_t start[4];
    xl_get(reader, start, sizeof start);
    const int kind = xl_get8(reader);
    *version = xl_get8(reader);
    return !reader->is_bad && memcmp(start, magic, sizeof magic) == 0 ? kind : 0;
}

size_t xl_find(uint8_t packet[XL_PACKET], uint32_t token) {
    xl_writer writer = xl_write_to(packet, asking_size);
    memset(packet, 0, asking_size);
    put_header(&writer, find_packet);
    xl_put32(&writer, token);
    return asking_size;
}

int xl_found(const xl_address *from, const uint8_t *packet, size_t size, uint32_t token, xl_game *game) {
    xl_reader reader = xl_read_from(packet, size);
    uint8_t version = 0;
    if (get_header(&reader, &version) != here_packet || xl_get32(&reader) != token) {
        return 0;
    }
    memset(game, 0, sizeof *game);
    game->address = *from;
    game->version = version;
    game->has_password = (uint8_t)(xl_get8(&reader) & 1);
    game->players = xl_get8(&reader);
    game->most_players = xl_get8(&reader);
    xl_get_text(&reader, game->name, sizeof game->name);
    return !reader.is_bad;
}

/* --- What must arrive --- */

static uint32_t waiting(const xl_stream *stream) {
    return stream->end - stream->sent_from;
}

static int has_room(const xl_stream *stream, size_t size) {
    return XL_STREAM - waiting(stream) >= size + 3;
}

static void put_ring(xl_stream *stream, const uint8_t *bytes, size_t size) {
    while (size > 0) {
        const size_t at = stream->end % XL_STREAM;
        const size_t part = size < XL_STREAM - at ? size : XL_STREAM - at;
        memcpy(stream->out + at, bytes, part);
        stream->end += (uint32_t)part;
        bytes += part;
        size -= part;
    }
}

/* Returns 0 when there is no room now. */
static int put_message(xl_stream *stream, int type, const uint8_t *body, size_t size) {
    const uint8_t header[3] = {(uint8_t)type, (uint8_t)size, (uint8_t)(size >> 8)};
    if (size + 3 > XL_MESSAGE || !has_room(stream, size)) {
        return 0;
    }
    put_ring(stream, header, sizeof header);
    put_ring(stream, body, size);
    return 1;
}

static int finish_message(xl_stream *stream, int type, const uint8_t *body, const xl_writer *writer) {
    return !writer->is_full && put_message(stream, type, body, (size_t)(writer->at - body));
}

typedef int (*on_message)(void *context, int type, xl_reader *body);

/* Returns 0 when the other side sends nonsense. */
static int take_stream(xl_stream *stream, uint32_t offset, const uint8_t *bytes, size_t size, on_message handle,
                       void *context) {
    const uint32_t known = stream->received - offset;
    stream->has_news = 1;
    if (known >= size) { /* all of it, or something before it is missing */
        return 1;
    }
    bytes += known;
    size -= known;
    stream->received += (uint32_t)size;
    while (size > 0) {
        size_t wanted = 3;
        if (stream->message_size >= 3) {
            wanted = 3 + (size_t)stream->message[1] + ((size_t)stream->message[2] << 8);
            if (wanted > XL_MESSAGE) {
                return 0;
            }
        }
        const size_t missing = wanted - stream->message_size;
        const size_t part = size < missing ? size : missing;
        memcpy(stream->message + stream->message_size, bytes, part);
        stream->message_size += (uint32_t)part;
        bytes += part;
        size -= part;
        const size_t body =
            stream->message_size < 3 ? 0 : (size_t)stream->message[1] + ((size_t)stream->message[2] << 8);
        if (stream->message_size >= 3 && stream->message_size == 3 + body) {
            xl_reader reader = xl_read_from(stream->message + 3, body);
            const int type = stream->message[0];
            stream->message_size = 0;
            if (!handle(context, type, &reader)) {
                return 0;
            }
        }
    }
    return 1;
}

static void confirm_stream(xl_stream *stream, uint32_t offset, uint64_t now) {
    const uint32_t done = offset - stream->sent_from;
    if (done == 0 || done > waiting(stream)) {
        return;
    }
    if (stream->sent_to - stream->sent_from < done) {
        stream->sent_to = offset;
    }
    stream->sent_from = offset;
    stream->sent_at = now;
}

/* --- The encrypted way --- */

typedef struct packet {
    uint8_t bytes[XL_PACKET];
    xl_writer writer;
    int has_records;
} packet;

static void start_packet(packet *out) {
    out->writer = xl_write_to(out->bytes + open_size, XL_PACKET - open_size - XL_TAG);
    out->has_records = 0;
}

static void send_packet(xl_channel *channel, packet *out, const xl_address *to, xl_send send, void *context,
                        uint64_t now) {
    const size_t size = (size_t)(out->writer.at - (out->bytes + open_size));
    xl_writer open = xl_write_to(out->bytes, open_size);
    xl_put8(&open, data_packet);
    xl_put8(&open, XL_VERSION);
    xl_put64(&open, channel->next_number);
    xl_seal(channel->send_key, channel->next_number, out->bytes, open_size, out->bytes + open_size, size,
            out->bytes + open_size + size);
    channel->next_number++;
    channel->sent_at = now;
    send(context, to, out->bytes, open_size + size + XL_TAG);
    start_packet(out);
}

/* Returns 0 when it does not fit any more. */
static int put_record(packet *out, int type, const uint8_t *body, size_t size) {
    if (xl_room(&out->writer) < size + 3) {
        return 0;
    }
    xl_put8(&out->writer, (uint32_t)type);
    xl_put16(&out->writer, (uint32_t)size);
    xl_put(&out->writer, body, size);
    out->has_records = 1;
    return 1;
}

static void start_channel(xl_channel *channel, const uint8_t *send_key, const uint8_t *receive_key, uint64_t now) {
    memset(channel, 0, sizeof *channel);
    memcpy(channel->send_key, send_key, XL_KEY);
    memcpy(channel->receive_key, receive_key, XL_KEY);
    channel->next_number = 1; /* 0 was for joining */
    channel->heard_at = now;
}

/* Decrypts a packet in place. Returns 0 for one that is not from the other side, or that came in before. */
static int open_packet(xl_channel *channel, uint8_t *bytes, size_t size, xl_reader *records, uint64_t now) {
    xl_reader open = xl_read_from(bytes, size);
    if (size < open_size + XL_TAG || xl_get8(&open) != data_packet || xl_get8(&open) != XL_VERSION) {
        return 0;
    }
    const uint64_t number = xl_get64(&open);
    if (number == 0 || number == UINT64_MAX) {
        return 0;
    }
    if (number <= channel->newest) {
        const uint64_t before = channel->newest - number;
        if (before >= 64 || ((channel->seen >> before) & 1) != 0) {
            return 0;
        }
    }
    const size_t inner = size - open_size - XL_TAG;
    if (!xl_open(channel->receive_key, number, bytes, open_size, bytes + open_size, inner, bytes + open_size + inner)) {
        return 0;
    }
    if (number > channel->newest) {
        const uint64_t step = number - channel->newest;
        channel->seen = step >= 64 ? 1 : (channel->seen << step) | 1;
        channel->newest = number;
    } else {
        channel->seen |= (uint64_t)1 << (channel->newest - number);
    }
    channel->heard_at = now;
    *records = xl_read_from(bytes + open_size, inner);
    return 1;
}

/* The next record. Returns 0 at the end, or when the rest makes no sense. */
static int next_record(xl_reader *records, int *type, xl_reader *body) {
    if (xl_rest(records) == 0) {
        return 0;
    }
    *type = xl_get8(records);
    const size_t size = xl_get16(records);
    if (records->is_bad || xl_rest(records) < size) {
        return 0;
    }
    *body = xl_read_from(records->at, size);
    records->at += size;
    return 1;
}

/* What both sides treat the same. Returns 1 when it was one of those, and -1 for nonsense. */
static int take_common(xl_channel *channel, int type, xl_reader *body, on_message handle, void *context, uint64_t now) {
    if (type == ping_record) {
        channel->echo = xl_get32(body);
        channel->has_echo = 1;
    } else if (type == pong_record) {
        const uint32_t since = (uint32_t)now - xl_get32(body);
        if (!body->is_bad && since < 60000) {
            channel->ping = channel->ping == 0 ? since : ((channel->ping * 3) + since + 2) / 4;
        }
    } else if (type == stream_record) {
        const uint32_t offset = xl_get32(body);
        if (!body->is_bad && !take_stream(&channel->stream, offset, body->at, xl_rest(body), handle, context)) {
            return -1;
        }
    } else if (type == confirm_record) {
        const uint32_t offset = xl_get32(body);
        if (!body->is_bad) {
            confirm_stream(&channel->stream, offset, now);
        }
    } else {
        return 0;
    }
    return 1;
}

static void put_common(xl_channel *channel, packet *out, uint64_t now) {
    enum { most_flying = 4096, smallest = 64 };
    xl_stream *const stream = &channel->stream;
    uint8_t body[XL_PACKET];
    if (channel->has_echo) {
        xl_writer writer = xl_write_to(body, 4);
        xl_put32(&writer, channel->echo);
        channel->has_echo = (uint8_t)!put_record(out, pong_record, body, 4);
    }
    if (channel->pinged_at == 0 || now - channel->pinged_at >= ping_every) {
        xl_writer writer = xl_write_to(body, 4);
        xl_put32(&writer, (uint32_t)now);
        if (put_record(out, ping_record, body, 4)) {
            channel->pinged_at = now;
        }
    }
    if (stream->has_news) {
        xl_writer writer = xl_write_to(body, 4);
        xl_put32(&writer, stream->received);
        stream->has_news = (uint8_t)!put_record(out, confirm_record, body, 4);
    }
    const uint64_t patience = 100 + ((uint64_t)(channel->ping < 1000 ? channel->ping : 1000) * 2);
    if (stream->sent_to != stream->sent_from && now - stream->sent_at > patience) {
        stream->sent_to = stream->sent_from; /* once more */
    }
    const uint32_t flying = stream->sent_to - stream->sent_from;
    const uint32_t rest = stream->end - stream->sent_to;
    const size_t room = xl_room(&out->writer);
    if (rest > 0 && flying < most_flying && room > 7 + smallest) {
        size_t part = rest;
        xl_writer writer = xl_write_to(body, sizeof body);
        if (part > room - 7) {
            part = room - 7;
        }
        if (part > most_flying - flying) {
            part = most_flying - flying;
        }
        xl_put32(&writer, stream->sent_to);
        for (size_t done = 0; done < part;) {
            const size_t at = (stream->sent_to + done) % XL_STREAM;
            const size_t piece = part - done < XL_STREAM - at ? part - done : XL_STREAM - at;
            xl_put(&writer, stream->out + at, piece);
            done += piece;
        }
        if (put_record(out, stream_record, body, 4 + part)) {
            /* Of the oldest that is on its way. Otherwise new ones would keep a lost one from being sent again. */
            stream->sent_at = flying == 0 ? now : stream->sent_at;
            stream->sent_to += (uint32_t)part;
        }
    }
}

static int has_common(const xl_channel *channel, uint64_t now) {
    const xl_stream *const stream = &channel->stream;
    return channel->has_echo || stream->has_news || stream->end != stream->sent_to ||
           now - channel->sent_at >= quiet_at_most;
}

/* --- States --- */

static const float fastest = 400.0F;
static const float farthest_aim = 600.0F;
static const float fastest_spin = 40.0F;

static void put_vector(xl_writer *writer, const xl_vector *vector) {
    xl_put_float(writer, vector->x);
    xl_put_float(writer, vector->y);
    xl_put_float(writer, vector->z);
}

static xl_vector get_vector(xl_reader *reader) {
    xl_vector vector;
    vector.x = xl_get_float(reader);
    vector.y = xl_get_float(reader);
    vector.z = xl_get_float(reader);
    return vector;
}

static void put_small_vector(xl_writer *writer, const xl_vector *vector, float most) {
    xl_put_small(writer, vector->x, most);
    xl_put_small(writer, vector->y, most);
    xl_put_small(writer, vector->z, most);
}

static xl_vector get_small_vector(xl_reader *reader, float most) {
    xl_vector vector;
    vector.x = xl_get_small(reader, most);
    vector.y = xl_get_small(reader, most);
    vector.z = xl_get_small(reader, most);
    return vector;
}

static void put_player_state(xl_writer *writer, const xl_player_state *state) {
    xl_vector aim = {0.0F, 0.0F, 0.0F};
    if ((state->flags & (XL_AIMING | XL_SHOOTING)) != 0) {
        aim.x = state->aim.x - state->position.x;
        aim.y = state->aim.y - state->position.y;
        aim.z = state->aim.z - state->position.z;
    }
    xl_put16(writer, state->flags);
    put_vector(writer, &state->position);
    put_small_vector(writer, &state->velocity, fastest);
    xl_put_small(writer, within_turn(state->heading), 3.2F);
    put_small_vector(writer, &aim, farthest_aim);
    xl_put32(writer, state->weapon);
    xl_put16(writer, state->vehicle);
    xl_put8(writer, (uint8_t)state->seat);
    xl_put8(writer, state->health);
    xl_put8(writer, state->armour);
    xl_put8(writer, state->shots);
    xl_put8(writer, state->jumps);
    xl_put8(writer, state->hits);
}

static void get_player_state(xl_reader *reader, xl_player_state *state) {
    state->flags = xl_get16(reader);
    state->position = get_vector(reader);
    state->velocity = get_small_vector(reader, fastest);
    state->heading = xl_get_small(reader, 3.2F);
    state->aim = get_small_vector(reader, farthest_aim);
    state->aim.x += state->position.x;
    state->aim.y += state->position.y;
    state->aim.z += state->position.z;
    state->weapon = xl_get32(reader);
    state->vehicle = xl_get16(reader);
    state->seat = (int8_t)xl_get8(reader);
    state->health = xl_get8(reader);
    state->armour = xl_get8(reader);
    state->shots = xl_get8(reader);
    state->jumps = xl_get8(reader);
    state->hits = xl_get8(reader);
}

/* Makes it as long as it must be. Returns 0 when that is not possible. */
static int straighten(xl_rotation *rotation) {
    const float square = (rotation->x * rotation->x) + (rotation->y * rotation->y) + (rotation->z * rotation->z) +
                         (rotation->w * rotation->w);
    if (!(square > 0.01F && square < 100.0F)) {
        return 0;
    }
    const float factor = 1.0F / root(square);
    rotation->x *= factor;
    rotation->y *= factor;
    rotation->z *= factor;
    rotation->w *= factor;
    return 1;
}

static void put_vehicle_state(xl_writer *writer, const xl_vehicle_state *state) {
    xl_put16(writer, state->flags);
    put_vector(writer, &state->position);
    xl_put_small(writer, state->rotation.x, 1.0F);
    xl_put_small(writer, state->rotation.y, 1.0F);
    xl_put_small(writer, state->rotation.z, 1.0F);
    xl_put_small(writer, state->rotation.w, 1.0F);
    put_small_vector(writer, &state->velocity, fastest);
    put_small_vector(writer, &state->spin, fastest_spin);
    xl_put_small(writer, state->steering, 1.0F);
    xl_put_small(writer, state->throttle, 1.0F);
    xl_put8(writer, state->health);
}

static void get_vehicle_state(xl_reader *reader, xl_vehicle_state *state) {
    state->flags = xl_get16(reader);
    state->position = get_vector(reader);
    state->rotation.x = xl_get_small(reader, 1.0F);
    state->rotation.y = xl_get_small(reader, 1.0F);
    state->rotation.z = xl_get_small(reader, 1.0F);
    state->rotation.w = xl_get_small(reader, 1.0F);
    state->velocity = get_small_vector(reader, fastest);
    state->spin = get_small_vector(reader, fastest_spin);
    state->steering = xl_get_small(reader, 1.0F);
    state->throttle = xl_get_small(reader, 1.0F);
    state->health = xl_get8(reader);
    if (!straighten(&state->rotation)) {
        reader->is_bad = 1;
    }
}

static void put_look(xl_writer *writer, const xl_look *look) {
    const uint16_t count = look->count < XL_LOOK ? look->count : XL_LOOK;
    xl_put64(writer, look->model);
    xl_put16(writer, count);
    for (int i = 0; i < count; i++) {
        xl_put32(writer, look->numbers[i]);
    }
}

static int get_look(xl_reader *reader, xl_look *look) {
    look->model = xl_get64(reader);
    look->count = xl_get16(reader);
    if (look->count > XL_LOOK) {
        return 0;
    }
    for (int i = 0; i < look->count; i++) {
        look->numbers[i] = xl_get32(reader);
    }
    return !reader->is_bad;
}

static void put_build(xl_writer *writer, const xl_build *build) {
    const uint16_t count = build->count < XL_PARTS ? build->count : XL_PARTS;
    xl_put64(writer, build->model);
    xl_put_text(writer, build->plate, sizeof build->plate);
    xl_put16(writer, count);
    for (int i = 0; i < count; i++) {
        xl_put32(writer, build->parts[i]);
    }
}

static int get_build(xl_reader *reader, xl_build *build) {
    build->model = xl_get64(reader);
    xl_get_text(reader, build->plate, sizeof build->plate);
    build->count = xl_get16(reader);
    if (build->count > XL_PARTS) {
        return 0;
    }
    for (int i = 0; i < build->count; i++) {
        build->parts[i] = xl_get32(reader);
    }
    return !reader->is_bad;
}

/* --- What came in, and what to show now --- */

static double least(double a, double b) {
    return a < b ? a : b;
}

static int is_still(const xl_vector *velocity) {
    const float slowest = 0.05F; /* metres per second */
    return (velocity->x * velocity->x) + (velocity->y * velocity->y) + (velocity->z * velocity->z) < slowest * slowest;
}

/* Returns NULL for one that is old. */
static xl_moment *new_moment(xl_track *track, uint32_t time, double way, int was_still, uint64_t now) {
    enum { restarted = 5000 };
    if (track->count > 0) {
        const int32_t step = (int32_t)(time - track->moments[track->newest].time);
        if (step <= 0 && step > -restarted) {
            return NULL;
        }
        if (step <= 0 || step > restarted * 2) {
            track->count = 0; /* a new clock, or it was away for long */
        } else {
            track->origin += step;
            if (!was_still) { /* then they come seldom, and that says nothing about the network */
                track->gap += ((double)(step < 500 ? step : 500) - track->gap) * 0.1;
            }
        }
    }
    const double here = (double)now;
    if (track->count == 0) {
        track->origin = (double)time;
        track->ahead = here - track->origin;
        track->late = 15.0;
        track->gap = 33.0;
        track->delay = 70.0;
        track->way = way;
        track->newest = -1;
    }
    const double away = here - track->origin - track->ahead;
    if (away < 0.0) {
        track->ahead += away; /* faster than all before */
    } else {
        track->ahead += away * 0.002; /* no two clocks run the same */
        track->late += away > track->late ? least((away - track->late) * 0.3, 15.0) : -least(track->late * 0.01, 0.3);
    }
    /* Long enough that the next one is mostly there before it is needed. */
    double wanted = (track->gap * 1.2) + track->late + 10.0;
    wanted = wanted < 50.0 ? 50.0 : wanted > 400.0 ? 400.0 : wanted;
    const double change = wanted - track->delay;
    track->delay += change > 6.0 ? 6.0 : change < -2.0 ? -2.0 : change;
    const double longer = way - track->way;
    track->way += longer > 1.0 ? 1.0 : longer < -1.0 ? -1.0 : longer; /* a jump of it would be one of what is shown */

    track->newest = (track->newest + 1) % XL_HISTORY;
    track->count += track->count < XL_HISTORY ? 1 : 0;
    track->moments[track->newest].time = time;
    return &track->moments[track->newest];
}

typedef struct span {
    const xl_moment *from;
    const xl_moment *to; /* NULL after the newest one */
    float share;         /* of the way between them */
    float seconds;       /* between them, or since the newest one */
} span;

/* `sooner` is in milliseconds. */
static int find_span(const xl_track *track, uint64_t now, double sooner, span *out) {
    if (track->count == 0) {
        return 0;
    }
    /* Before the newest one. */
    const double before = track->origin - ((double)now - track->ahead - track->delay + sooner);
    const xl_moment *later = NULL;
    const uint32_t newest = track->moments[track->newest].time;
    for (int i = 0; i < track->count; i++) {
        const xl_moment *const moment = &track->moments[(track->newest - i + XL_HISTORY) % XL_HISTORY];
        const double at = (double)(uint32_t)(newest - moment->time);
        if (at >= before) {
            out->from = moment;
            out->to = later;
            if (later) {
                const double length = (double)(uint32_t)(later->time - moment->time);
                out->share = (float)((at - before) / length);
                out->seconds = (float)(length / 1000.0);
            } else {
                out->share = 0.0F;
                out->seconds = (float)((at - before) / 1000.0);
            }
            return 1;
        }
        later = moment;
    }
    out->from = later; /* all of them are still to come */
    out->to = NULL;
    out->share = 0.0F;
    out->seconds = 0.0F;
    return 1;
}

/* What somebody does now gets here later, and is shown later still to be smooth. A vehicle cannot turn or stop at once,
 * so it is shown a bit ahead of what is known. Somebody on foot can, so they are hardly ever shown where they have not
 * been. */
static double sooner_driving(const xl_track *track) {
    return track->delay + least(track->way * 0.5, 60.0);
}

static double sooner_on_foot(const xl_track *track) {
    return track->delay * 0.25;
}

/* From them to the host and from there to us. Both pings have a wait for the next turn in them. */
static double way_from(const xl_client *client, uint8_t player) {
    const uint32_t both = client->channel.ping + (player < XL_MOST_PLAYERS ? client->players[player].ping : 0);
    const double way = ((double)(both < 1000 ? both : 1000) * 0.5) - 10.0;
    return way > 0.0 ? way : 0.0;
}

/* Goes on for a moment when nothing comes in, and then stands still. */
static float guessed_seconds(const span *at, int *is_over) {
    const float longest = 0.45F;
    *is_over = at->seconds > longest;
    return at->seconds < longest ? at->seconds : longest;
}

/* Somebody was put elsewhere. */
static int is_jump(const xl_vector *a, const xl_vector *b, const xl_vector *speed, float seconds) {
    const xl_vector none = {0.0F, 0.0F, 0.0F};
    const float way = (root(distance_squared(speed, &none)) * seconds * 3.0F) + 8.0F;
    return distance_squared(a, b) > way * way;
}

static float curve(float a, float b, float speed_a, float speed_b, float share, float seconds) {
    const float s2 = share * share;
    const float s3 = s2 * share;
    return (((2.0F * s3) - (3.0F * s2) + 1.0F) * a) + ((s3 - (2.0F * s2) + share) * seconds * speed_a) +
           (((-2.0F * s3) + (3.0F * s2)) * b) + ((s3 - s2) * seconds * speed_b);
}

static float between(float a, float b, float share) {
    return a + ((b - a) * share);
}

static xl_vector between_vectors(const xl_vector *a, const xl_vector *b, float share) {
    xl_vector out;
    out.x = between(a->x, b->x, share);
    out.y = between(a->y, b->y, share);
    out.z = between(a->z, b->z, share);
    return out;
}

static xl_vector along_curve(const xl_vector *a, const xl_vector *b, const xl_vector *speed_a, const xl_vector *speed_b,
                             const span *at) {
    xl_vector out;
    if (at->seconds > 0.4F) {
        return between_vectors(a, b, at->share);
    }
    out.x = curve(a->x, b->x, speed_a->x, speed_b->x, at->share, at->seconds);
    out.y = curve(a->y, b->y, speed_a->y, speed_b->y, at->share, at->seconds);
    out.z = curve(a->z, b->z, speed_a->z, speed_b->z, at->share, at->seconds);
    return out;
}

static void go_on(xl_vector *position, xl_vector *velocity, const span *at) {
    int is_over = 0;
    const float seconds = guessed_seconds(at, &is_over);
    position->x += velocity->x * seconds;
    position->y += velocity->y * seconds;
    position->z += velocity->z * seconds;
    if (is_over) {
        velocity->x = 0.0F;
        velocity->y = 0.0F;
        velocity->z = 0.0F;
    }
}

/* As the moments say it, without the slip. */
static int known_player(const xl_track *track, uint64_t now, xl_player_state *out) {
    span at;
    if (!find_span(track, now, sooner_on_foot(track), &at)) {
        return 0;
    }
    const xl_player_state *const a = &at.from->state.player;
    *out = *a;
    if (!at.to) {
        go_on(&out->position, &out->velocity, &at);
        return 1;
    }
    const xl_player_state *const b = &at.to->state.player;
    if (is_jump(&a->position, &b->position, &a->velocity, at.seconds)) {
        return 1;
    }
    out->position = along_curve(&a->position, &b->position, &a->velocity, &b->velocity, &at);
    out->velocity = between_vectors(&a->velocity, &b->velocity, at.share);
    out->heading = within_turn(a->heading + (within_turn(b->heading - a->heading) * at.share));
    if ((a->flags & b->flags & (XL_AIMING | XL_SHOOTING)) != 0) {
        out->aim = between_vectors(&a->aim, &b->aim, at.share);
    }
    return 1;
}

static void turn_on(xl_rotation *rotation, const xl_vector *spin, float seconds) {
    const xl_rotation r = *rotation;
    const float x = spin->x * seconds * 0.5F;
    const float y = spin->y * seconds * 0.5F;
    const float z = spin->z * seconds * 0.5F;
    rotation->x += (x * r.w) + (y * r.z) - (z * r.y);
    rotation->y += (y * r.w) + (z * r.x) - (x * r.z);
    rotation->z += (z * r.w) + (x * r.y) - (y * r.x);
    rotation->w -= (x * r.x) + (y * r.y) + (z * r.z);
    if (!straighten(rotation)) {
        *rotation = r;
    }
}

/* By how much its speed has changed a second lately, as it goes on braking or turning. */
static xl_vector change_of(const xl_track *track) {
    enum { shortest = 45 };
    const float most = 14.0F; /* more is a crash */
    const xl_moment *const newest = &track->moments[track->newest];
    xl_vector change = {0.0F, 0.0F, 0.0F};
    for (int i = 1; i < track->count; i++) {
        const xl_moment *const before = &track->moments[(track->newest - i + XL_HISTORY) % XL_HISTORY];
        const uint32_t length = newest->time - before->time;
        if (length < shortest) {
            continue;
        }
        const xl_vector *const a = &before->state.vehicle.velocity;
        const xl_vector *const b = &newest->state.vehicle.velocity;
        const float times = 1000.0F / (float)length;
        if (length < 4 * shortest && distance_squared(a, b) * times * times < most * most) {
            change.x = (b->x - a->x) * times;
            change.y = (b->y - a->y) * times;
        }
        break;
    }
    return change;
}

/* Along that curve, but never back: what brakes stands still at last. */
static void go_on_curved(xl_vector *position, xl_vector *velocity, const xl_vector *change, const span *at) {
    int is_over = 0;
    const float all = guessed_seconds(at, &is_over);
    const float square = (change->x * change->x) + (change->y * change->y);
    const float along = (velocity->x * change->x) + (velocity->y * change->y);
    const float stops = along < 0.0F && square > 0.01F ? -along / square : all;
    const float seconds = all < stops ? all : stops;
    position->x += change->x * seconds * seconds * 0.5F;
    position->y += change->y * seconds * seconds * 0.5F;
    velocity->x += change->x * seconds;
    velocity->y += change->y * seconds;
    position->x += (velocity->x - (change->x * seconds)) * seconds;
    position->y += (velocity->y - (change->y * seconds)) * seconds;
    position->x += velocity->x * (all - seconds);
    position->y += velocity->y * (all - seconds);
    position->z += velocity->z * all;
    if (is_over) {
        velocity->x = 0.0F;
        velocity->y = 0.0F;
        velocity->z = 0.0F;
    }
}

static int known_vehicle(const xl_track *track, uint64_t now, xl_vehicle_state *out) {
    span at;
    if (!find_span(track, now, sooner_driving(track), &at)) {
        return 0;
    }
    const xl_vehicle_state *const a = &at.from->state.vehicle;
    *out = *a;
    if (!at.to) {
        int is_over = 0;
        const xl_vector change = change_of(track);
        turn_on(&out->rotation, &out->spin, guessed_seconds(&at, &is_over));
        go_on_curved(&out->position, &out->velocity, &change, &at);
        if (is_over) {
            out->spin = out->velocity;
        }
        return 1;
    }
    const xl_vehicle_state *const b = &at.to->state.vehicle;
    if (is_jump(&a->position, &b->position, &a->velocity, at.seconds)) {
        return 1;
    }
    out->position = along_curve(&a->position, &b->position, &a->velocity, &b->velocity, &at);
    out->velocity = between_vectors(&a->velocity, &b->velocity, at.share);
    out->spin = between_vectors(&a->spin, &b->spin, at.share);
    out->steering = between(a->steering, b->steering, at.share);
    out->throttle = between(a->throttle, b->throttle, at.share);
    const float same = (a->rotation.x * b->rotation.x) + (a->rotation.y * b->rotation.y) +
                       (a->rotation.z * b->rotation.z) + (a->rotation.w * b->rotation.w);
    const float side = same < 0.0F ? -1.0F : 1.0F; /* the short way round */
    out->rotation.x = between(a->rotation.x, b->rotation.x * side, at.share);
    out->rotation.y = between(a->rotation.y, b->rotation.y * side, at.share);
    out->rotation.z = between(a->rotation.z, b->rotation.z * side, at.share);
    out->rotation.w = between(a->rotation.w, b->rotation.w * side, at.share);
    if (!straighten(&out->rotation)) {
        out->rotation = a->rotation;
    }
    return 1;
}

/* --- From what was shown to what is known --- */

/* A packet can tell that somebody is not where they were shown. The difference is their slip. It is added to what is
 * known, and melts away, so nobody ever jumps. */

enum { melting_on_foot = 120, melting_driving = 200 }; /* milliseconds after which a bit more than a third is left */

/* How much of it is left, from 1 to 0. */
static float slip_left(const xl_track *track, uint64_t now, double melting) {
    const double x = now > track->slipped_at ? (double)(now - track->slipped_at) / melting : 0.0;
    return (float)(1.0 / (1.0 + x + (x * x * 0.5) + (x * x * x / 6.0) + (x * x * x * x / 24.0)));
}

static void add_slip(xl_vector *to, const xl_vector *slip, float share) {
    to->x += slip->x * share;
    to->y += slip->y * share;
    to->z += slip->z * share;
}

static xl_vector slip_between(const xl_vector *shown, const xl_vector *known) {
    const float most = 15.0F; /* metres; more is somebody who was put elsewhere */
    xl_vector slip = {shown->x - known->x, shown->y - known->y, shown->z - known->z};
    if (distance_squared(shown, known) > most * most) {
        memset(&slip, 0, sizeof slip);
    }
    return slip;
}

static int shown_player(const xl_track *track, uint64_t now, xl_player_state *out) {
    if (!known_player(track, now, out)) {
        return 0;
    }
    const float left = slip_left(track, now, melting_on_foot);
    add_slip(&out->position, &track->slip, left);
    out->heading = within_turn(out->heading + (track->slip_turn.z * left));
    return 1;
}

static int shown_vehicle(const xl_track *track, uint64_t now, xl_vehicle_state *out) {
    if (!known_vehicle(track, now, out)) {
        return 0;
    }
    const float left = slip_left(track, now, melting_driving);
    const float speed = -left * 1000.0F / (float)melting_driving; /* with which it goes away */
    add_slip(&out->position, &track->slip, left);
    add_slip(&out->velocity, &track->slip, speed);
    turn_on(&out->rotation, &track->slip_turn, left);
    add_slip(&out->spin, &track->slip_turn, speed);
    return 1;
}

/* Call these with what was shown until now, when something new came in. */
static void slip_player(xl_track *track, uint64_t now, const xl_player_state *shown) {
    xl_player_state known;
    if (!known_player(track, now, &known)) {
        return;
    }
    track->slip = slip_between(&shown->position, &known.position);
    track->slip_turn.z = within_turn(shown->heading - known.heading);
    track->slipped_at = now;
}

static void slip_vehicle(xl_track *track, uint64_t now, const xl_vehicle_state *shown) {
    xl_vehicle_state known;
    if (!known_vehicle(track, now, &known)) {
        return;
    }
    const xl_rotation *const a = &known.rotation;
    const xl_rotation *const b = &shown->rotation;
    const float w = (b->w * a->w) + (b->x * a->x) + (b->y * a->y) + (b->z * a->z);
    const float twice = w < 0.0F ? -2.0F : 2.0F; /* the short way round */
    track->slip = slip_between(&shown->position, &known.position);
    track->slip_turn.x = ((b->x * a->w) - (b->w * a->x) - (b->y * a->z) + (b->z * a->y)) * twice;
    track->slip_turn.y = ((b->y * a->w) - (b->w * a->y) - (b->z * a->x) + (b->x * a->z)) * twice;
    track->slip_turn.z = ((b->z * a->w) - (b->w * a->z) - (b->x * a->y) + (b->y * a->x)) * twice;
    track->slipped_at = now;
}

int xl_player_now(const xl_client *client, uint8_t player, uint64_t now, xl_player_state *out) {
    return player < XL_MOST_PLAYERS && client->players[player].is_here &&
           shown_player(&client->players[player].track, now, out);
}

int xl_vehicle_now(const xl_client *client, const xl_vehicle *vehicle, uint64_t now, xl_vehicle_state *out) {
    (void)client;
    return vehicle->is_here && shown_vehicle(&vehicle->track, now, out);
}

/* --- Keys --- */

static void hash_password(const char *password, uint8_t out[XL_HASH]) {
    xl_sha256 hash;
    xl_sha256_start(&hash);
    xl_sha256_add(&hash, "XyraLink password", 17);
    xl_sha256_add(&hash, password, strlen(password));
    xl_sha256_end(&hash, out);
}

/* One key for what the player sends, and one for what the host sends. */
static int make_keys(const uint8_t *secret, const uint8_t *other, const uint8_t *player_key, const uint8_t *host_key,
                     const uint8_t *cookie, const uint8_t *password_hash, uint8_t player_sends[XL_KEY],
                     uint8_t host_sends[XL_KEY]) {
    uint8_t mixed[XL_KEY + XL_HASH];
    uint8_t info[16 + (2 * XL_KEY)] = "XyraLink keys 1";
    uint8_t keys[2 * XL_KEY];
    if (!xl_shared_key(secret, other, mixed)) {
        return 0;
    }
    memcpy(mixed + XL_KEY, password_hash, XL_HASH);
    memcpy(info + 16, player_key, XL_KEY);
    memcpy(info + 16 + XL_KEY, host_key, XL_KEY);
    xl_hkdf(cookie, cookie_size, mixed, sizeof mixed, info, sizeof info, keys, sizeof keys);
    memcpy(player_sends, keys, XL_KEY);
    memcpy(host_sends, keys + XL_KEY, XL_KEY);
    return 1;
}

/* --- The one who plays --- */

void xl_client_join(xl_client *client, const xl_address *server, const char *name, const char *password,
                    const char *menu, const uint8_t random[32], xl_send send, xl_on_event on_event, void *context,
                    uint64_t now) {
    memset(client, 0, sizeof *client);
    client->status = XL_JOINING;
    client->me = XL_NOBODY;
    client->leader = XL_NOBODY;
    client->server = *server;
    client->send = send;
    client->on_event = on_event;
    client->context = context;
    client->started_at = now;
    memcpy(client->secret, random, XL_KEY);
    xl_public_key(client->secret, client->open_key);
    copy_text(client->name, name, sizeof client->name);
    copy_text(client->password, password, sizeof client->password);
    copy_text(client->menu, menu, sizeof client->menu);
    if (client->name[0] == '\0') {
        copy_text(client->name, "Player", sizeof client->name);
    }
    for (int i = 0; i < XL_RULES; i++) {
        client->rules[i] = xl_rule_about(i)->normal;
    }
}

static void stop_client(xl_client *client, xl_reason reason) {
    client->status = XL_OFFLINE;
    client->reason = reason;
}

static void tell_client(xl_client *client, const xl_event *event) {
    if (client->on_event) {
        client->on_event(client->context, event);
    }
}

const xl_vehicle *xl_client_vehicle(const xl_client *client, uint16_t vehicle) {
    for (int i = 0; vehicle != XL_NO_VEHICLE && i < XL_MOST_VEHICLES; i++) {
        if (client->vehicles[i].is_here && client->vehicles[i].id == vehicle) {
            return &client->vehicles[i];
        }
    }
    return NULL;
}

static int own_place(const xl_client *client, uint16_t vehicle) {
    for (int i = 0; vehicle != XL_NO_VEHICLE && i < XL_OWN_VEHICLES; i++) {
        if (client->own[i].id == vehicle) {
            return i;
        }
    }
    return -1;
}

int xl_client_owns(const xl_client *client, uint16_t vehicle) {
    const int place = own_place(client, vehicle);
    return place >= 0 && !client->own[place].is_leaving;
}

static int free_place(const xl_client *client) {
    for (int i = 0; i < XL_OWN_VEHICLES; i++) {
        if (client->own[i].id == XL_NO_VEHICLE) {
            return i;
        }
    }
    return -1;
}

static void take_over(xl_client *client, const xl_vehicle *vehicle) {
    int place = own_place(client, vehicle->id);
    if (place >= 0) {
        return;
    }
    place = free_place(client);
    if (place < 0) {
        return; /* it stays where it is until there is room */
    }
    memset(&client->own[place], 0, sizeof client->own[place]);
    client->own[place].id = vehicle->id;
    client->own[place].is_told = 1;
    client->own[place].build = vehicle->build;
}

static void set_owner(xl_client *client, xl_vehicle *vehicle, uint8_t owner) {
    if (vehicle->owner != owner) { /* the new one has another clock */
        vehicle->track.count = 0;
        vehicle->has_state = 0;
    }
    vehicle->owner = owner;
    if (owner == client->me) {
        take_over(client, vehicle);
        return;
    }
    const int place = own_place(client, vehicle->id);
    if (place >= 0) {
        client->own[place].id = XL_NO_VEHICLE;
    }
}

static int take_vehicle(xl_client *client, xl_reader *body) {
    const uint16_t id = xl_get16(body);
    const uint8_t owner = xl_get8(body);
    const uint8_t version = xl_get8(body);
    xl_vehicle *vehicle = (xl_vehicle *)xl_client_vehicle(client, id);
    if (id == XL_NO_VEHICLE || body->is_bad) {
        return 0;
    }
    for (int i = 0; !vehicle && i < XL_MOST_VEHICLES; i++) {
        if (!client->vehicles[i].is_here) {
            vehicle = &client->vehicles[i];
            memset(vehicle, 0, sizeof *vehicle);
        }
    }
    if (!vehicle || !get_build(body, &vehicle->build)) {
        return 0;
    }
    vehicle->is_here = 1;
    vehicle->id = id;
    vehicle->build_version = version;
    set_owner(client, vehicle, owner);
    return 1;
}

/* Hosts of an older version tell no rules, and those of a newer one more than we know. */
static int take_settings(xl_client *client, xl_reader *body) {
    client->is_pvp = xl_get8(body);
    client->most_players = xl_get8(body);
    while (xl_rest(body) >= 3) {
        const int rule = xl_get8(body);
        const uint16_t value = xl_get16(body);
        const xl_rule_info *const about = xl_rule_about(rule);
        if (rule < XL_RULES && value >= about->least && value <= about->most) {
            client->rules[rule] = value;
        }
    }
    client->rules_version++;
    return !body->is_bad;
}

static int take_level(xl_client *client, xl_reader *body) {
    const uint8_t player = xl_get8(body);
    const uint8_t level = xl_get8(body);
    if (body->is_bad || player >= XL_MOST_PLAYERS) {
        return 0;
    }
    client->players[player].level = level;
    client->level = player == client->me ? level : client->level;
    return 1;
}

static int take_client_message(void *context, int type, xl_reader *body) {
    xl_client *const client = (xl_client *)context;
    xl_event event;
    xl_world world;
    memset(&event, 0, sizeof event);
    if (type == welcome_message) {
        client->me = xl_get8(body);
        client->most_players = xl_get8(body);
        xl_get_text(body, client->server_name, sizeof client->server_name);
        if (body->is_bad || client->me >= XL_MOST_PLAYERS) {
            return 0;
        }
        client->status = XL_JOINED;
        return 1;
    }
    if (client->me == XL_NOBODY) {
        return 0; /* nothing comes before the welcome */
    }
    switch (type) {
    case settings_message:
        return take_settings(client, body);
    case level_message:
        return take_level(client, body);
    case order_message:
        event.kind = XL_EVENT_ORDER;
        event.number = xl_get8(body);
        event.player = xl_get8(body);
        event.other = xl_get16(body);
        event.place = get_vector(body);
        xl_get_text(body, event.text, sizeof event.text);
        break;
    case player_message: {
        event.player = xl_get8(body);
        if (event.player >= XL_MOST_PLAYERS) {
            return 0;
        }
        xl_player *const player = &client->players[event.player];
        memset(player, 0, sizeof *player);
        xl_get_text(body, player->name, sizeof player->name);
        xl_get_text(body, player->menu, sizeof player->menu);
        player->is_here = (uint8_t)!body->is_bad;
        event.kind = XL_EVENT_JOINED;
        memcpy(event.text, player->name, sizeof player->name);
        break;
    }
    case gone_message:
        event.player = xl_get8(body);
        event.number = xl_get8(body);
        if (event.player >= XL_MOST_PLAYERS) {
            return 0;
        }
        event.kind = XL_EVENT_LEFT;
        memcpy(event.text, client->players[event.player].name, XL_NAME);
        client->players[event.player].is_here = 0;
        break;
    case look_message: {
        const uint8_t id = xl_get8(body);
        const uint8_t version = xl_get8(body);
        if (id >= XL_MOST_PLAYERS || !get_look(body, &client->players[id].look)) {
            return 0;
        }
        client->players[id].look_version = version;
        return 1;
    }
    case vehicle_message:
        return take_vehicle(client, body);
    case vehicle_gone_message: {
        const uint16_t id = xl_get16(body);
        xl_vehicle *const vehicle = (xl_vehicle *)xl_client_vehicle(client, id);
        const int place = own_place(client, id);
        if (vehicle) {
            vehicle->is_here = 0;
        }
        if (place >= 0) {
            client->own[place].id = XL_NO_VEHICLE;
        }
        return !body->is_bad;
    }
    case owner_message: {
        const uint16_t id = xl_get16(body);
        const uint8_t owner = xl_get8(body);
        xl_vehicle *const vehicle = (xl_vehicle *)xl_client_vehicle(client, id);
        if (vehicle) {
            set_owner(client, vehicle, owner);
        }
        return !body->is_bad;
    }
    case chat_message:
        event.kind = XL_EVENT_CHAT;
        event.player = xl_get8(body);
        xl_get_text(body, event.text, sizeof event.text);
        break;
    case hit_message:
        event.kind = XL_EVENT_HIT;
        event.player = xl_get8(body);
        event.number = xl_get8(body);
        event.other = xl_get32(body);
        break;
    case animation_message:
        event.kind = XL_EVENT_ANIMATION;
        event.player = xl_get8(body);
        event.animation.file = xl_get32(body);
        event.animation.clip = xl_get32(body);
        event.animation.is_loop = xl_get8(body);
        break;
    case custom_message:
        event.kind = XL_EVENT_CUSTOM;
        event.player = xl_get8(body);
        event.number = xl_get32(body);
        if (body->is_bad || xl_rest(body) > XL_CUSTOM) {
            return 0;
        }
        event.size = (uint16_t)xl_rest(body);
        xl_get(body, event.bytes, event.size);
        break;
    case world_message:
        event.kind = XL_EVENT_WORLD;
        event.player = client->leader;
        world.time = xl_get32(body);
        world.weather = xl_get32(body);
        if (body->is_bad || world.time >= 86400) {
            return !body->is_bad;
        }
        client->world = world;
        client->has_world = 1;
        break;
    case leader_message:
        client->leader = xl_get8(body);
        return !body->is_bad;
    default:
        return 1; /* from a newer version */
    }
    if (body->is_bad) {
        return 0;
    }
    tell_client(client, &event);
    return 1;
}

static void take_client_record(xl_client *client, int type, xl_reader *body, uint64_t now) {
    if (type == player_record) {
        xl_player_state state;
        const uint8_t id = xl_get8(body);
        const uint32_t time = xl_get32(body);
        get_player_state(body, &state);
        if (body->is_bad || id >= XL_MOST_PLAYERS || !client->players[id].is_here) {
            return;
        }
        xl_track *const track = &client->players[id].track;
        xl_player_state shown;
        const int was_shown = shown_player(track, now, &shown);
        const int was_still = track->count > 0 && is_still(&track->moments[track->newest].state.player.velocity);
        xl_moment *const moment = new_moment(track, time, way_from(client, id), was_still, now);
        if (moment) {
            moment->state.player = state;
            client->players[id].has_state = 1;
            if (was_shown) {
                slip_player(track, now, &shown);
            }
        }
    } else if (type == vehicle_record) {
        xl_vehicle_state state;
        const uint16_t id = xl_get16(body);
        const uint32_t time = xl_get32(body);
        get_vehicle_state(body, &state);
        xl_vehicle *const vehicle = (xl_vehicle *)xl_client_vehicle(client, id);
        if (body->is_bad || !vehicle || vehicle->owner == client->me) {
            return;
        }
        xl_track *const track = &vehicle->track;
        xl_vehicle_state shown;
        const int was_shown = shown_vehicle(track, now, &shown);
        const int was_still = track->count > 0 && is_still(&track->moments[track->newest].state.vehicle.velocity);
        xl_moment *const moment = new_moment(track, time, way_from(client, vehicle->owner), was_still, now);
        if (moment) {
            moment->state.vehicle = state;
            vehicle->has_state = 1;
            if (was_shown) {
                slip_vehicle(track, now, &shown);
            }
        }
    } else if (type == pings_record) {
        while (xl_rest(body) >= 3) {
            const uint8_t id = xl_get8(body);
            const uint16_t ping = xl_get16(body);
            if (id < XL_MOST_PLAYERS) {
                client->players[id].ping = ping;
            }
        }
    } else if (type == voice_record) {
        xl_event event;
        memset(&event, 0, sizeof event);
        event.kind = XL_EVENT_VOICE;
        event.player = xl_get8(body);
        event.other = xl_get8(body);
        event.number = xl_get16(body);
        event.size = (uint16_t)xl_rest(body);
        if (body->is_bad || !client->hears || event.size > XL_VOICE || event.player >= XL_MOST_PLAYERS ||
            !client->players[event.player].is_here) {
            return;
        }
        xl_get(body, event.bytes, event.size);
        tell_client(client, &event);
    } else if (type == bye_record) {
        const uint8_t reason = xl_get8(body);
        stop_client(client, reason == XL_KICKED ? XL_KICKED : XL_CLOSED);
    }
}

static void take_challenge(xl_client *client, xl_reader *reader) {
    static const uint8_t none[XL_HASH] = {0};
    uint8_t host_key[XL_KEY];
    uint8_t player_sends[XL_KEY];
    uint8_t host_sends[XL_KEY];
    uint8_t password_hash[XL_HASH];
    uint8_t cookie[cookie_size];
    xl_get(reader, cookie, sizeof cookie);
    xl_get(reader, host_key, sizeof host_key);
    const int has_password = xl_get8(reader) & 1;
    if (reader->is_bad || client->has_cookie) {
        return;
    }
    memcpy(password_hash, none, sizeof none);
    if (has_password) {
        hash_password(client->password, password_hash);
    }
    if (!make_keys(client->secret, host_key, client->open_key, host_key, cookie, password_hash, player_sends,
                   host_sends)) {
        return;
    }
    memcpy(client->cookie, cookie, sizeof cookie);
    client->has_cookie = 1;
    client->cookie_tries = 0;
    client->asked_at = 0; /* join at once */
    start_channel(&client->channel, player_sends, host_sends, client->started_at);
}

void xl_client_receive(xl_client *client, const xl_address *from, uint8_t *bytes, size_t size, uint64_t now) {
    xl_reader reader = xl_read_from(bytes, size);
    xl_reader body;
    int type = 0;
    if (client->status == XL_OFFLINE || size > XL_PACKET || !is_same_address(from, &client->server)) {
        return;
    }
    if (size > 0 && bytes[0] == data_packet) {
        if (!client->has_cookie || !open_packet(&client->channel, bytes, size, &reader, now)) {
            return;
        }
        while (client->status != XL_OFFLINE && next_record(&reader, &type, &body)) {
            const int common = take_common(&client->channel, type, &body, take_client_message, client, now);
            if (common < 0) {
                stop_client(client, XL_OTHER_VERSION);
            } else if (common == 0) {
                take_client_record(client, type, &body, now);
            }
        }
        return;
    }
    uint8_t version = 0;
    const int kind = get_header(&reader, &version);
    if (client->status != XL_JOINING || kind == 0) {
        return;
    }
    if (kind == challenge_packet && version == XL_VERSION) {
        take_challenge(client, &reader);
    } else if (kind == refused_packet) {
        uint8_t key[8];
        xl_get(&reader, key, sizeof key);
        const uint8_t reason = xl_get8(&reader);
        if (!reader.is_bad && memcmp(key, client->open_key, sizeof key) == 0) {
            stop_client(client,
                        reason == XL_FULL || reason == XL_WRONG_PASSWORD ? (xl_reason)reason : XL_OTHER_VERSION);
        }
    }
}

static void ask_to_join(xl_client *client, uint64_t now) {
    uint8_t out[XL_PACKET];
    xl_writer writer = xl_write_to(out, sizeof out);
    memset(out, 0, asking_size);
    enum { most_tries = 6 };
    client->asked_at = now;
    if (client->has_cookie && client->cookie_tries++ >= most_tries) {
        client->has_cookie = 0; /* the host may not know it any more: start again */
    }
    if (!client->has_cookie) {
        put_header(&writer, hello_packet);
        xl_put(&writer, client->open_key, XL_KEY);
        client->send(client->context, &client->server, out, asking_size);
        return;
    }
    put_header(&writer, join_packet);
    xl_put(&writer, client->open_key, XL_KEY);
    xl_put(&writer, client->cookie, cookie_size);
    const size_t open = (size_t)(writer.at - out);
    xl_put_text(&writer, client->name, sizeof client->name);
    xl_put_text(&writer, client->menu, sizeof client->menu);
    xl_put8(&writer, (client->cannot_lead ? cannot_lead_flag : 0) | knows_orders_flag);
    /* Always as long, so that it tells nothing about the name. */
    const size_t inner = join_body_size;
    memset(writer.at, 0, (size_t)(out + open + inner - writer.at));
    xl_seal(client->channel.send_key, 0, out, open, out + open, inner, out + open + inner);
    client->send(client->context, &client->server, out, open + inner + XL_TAG);
}

static void pump_client(xl_client *client, uint64_t now) {
    enum { between_builds = 200 }; /* as they cost points */
    xl_stream *const stream = &client->channel.stream;
    uint8_t body[XL_MESSAGE];
    if (client->has_look && !client->is_look_told) {
        xl_writer writer = xl_write_to(body, sizeof body);
        xl_put8(&writer, client->me);
        xl_put8(&writer, 0);
        put_look(&writer, &client->look);
        client->is_look_told = (uint8_t)finish_message(stream, look_message, body, &writer);
    }
    for (int i = 0; i < XL_OWN_VEHICLES; i++) {
        xl_writer writer = xl_write_to(body, sizeof body);
        if (client->own[i].id == XL_NO_VEHICLE) {
            continue;
        }
        if (client->own[i].is_leaving) {
            xl_put16(&writer, client->own[i].id);
            if (finish_message(stream, vehicle_gone_message, body, &writer)) {
                client->own[i].id = XL_NO_VEHICLE;
            }
        } else if (!client->own[i].is_told && (client->built_at == 0 || now - client->built_at >= between_builds)) {
            client->built_at = now;
            xl_put16(&writer, client->own[i].id);
            xl_put8(&writer, client->me);
            xl_put8(&writer, 0);
            put_build(&writer, &client->own[i].build);
            client->own[i].is_told = (uint8_t)finish_message(stream, vehicle_message, body, &writer);
        }
    }
    /* One that became ours while there was no room. */
    for (int i = 0; i < XL_MOST_VEHICLES && free_place(client) >= 0; i++) {
        if (client->vehicles[i].is_here && client->vehicles[i].owner == client->me) {
            take_over(client, &client->vehicles[i]);
        }
    }
}

/* --- What is worth sending --- */

/* Standing around and parked vehicles need few packets, and the rest of the line is free for those who move. */

static int is_near(const xl_vector *a, const xl_vector *b, float most) {
    return distance_squared(a, b) <= most * most;
}

static int is_same_number(float a, float b, float most) {
    return a - b <= most && b - a <= most;
}

static int is_same_player(const xl_player_state *a, const xl_player_state *b) {
    const int is_aiming = (a->flags & (XL_AIMING | XL_SHOOTING)) != 0;
    return is_still(&a->velocity) && is_still(&b->velocity) && is_near(&a->position, &b->position, 0.01F) &&
           is_same_number(within_turn(a->heading - b->heading), 0.0F, 0.01F) &&
           (!is_aiming || is_near(&a->aim, &b->aim, 0.05F)) && a->weapon == b->weapon && a->flags == b->flags &&
           a->vehicle == b->vehicle && a->seat == b->seat && a->health == b->health && a->armour == b->armour &&
           a->shots == b->shots && a->jumps == b->jumps && a->hits == b->hits;
}

static int is_same_vehicle(const xl_vehicle_state *a, const xl_vehicle_state *b) {
    const float turned = (a->rotation.x * b->rotation.x) + (a->rotation.y * b->rotation.y) +
                         (a->rotation.z * b->rotation.z) + (a->rotation.w * b->rotation.w);
    return is_still(&a->velocity) && is_still(&b->velocity) && is_still(&a->spin) &&
           is_near(&a->position, &b->position, 0.02F) && (turned > 0.99998F || turned < -0.99998F) &&
           is_same_number(a->steering, b->steering, 0.02F) && is_same_number(a->throttle, b->throttle, 0.02F) &&
           a->flags == b->flags && a->health == b->health;
}

enum { most_repeats = 3 }; /* at full speed, as the one that tells of the stop may get lost */

static int is_player_due(const xl_client *client, uint64_t now) {
    return client->has_news && (client->repeats < most_repeats || now - client->told_at >= still_every ||
                                !is_same_player(&client->state, &client->told));
}

static uint8_t repeats_after(uint8_t repeats, int is_same) {
    return (uint8_t)(!is_same ? 0 : repeats < most_repeats ? repeats + 1 : most_repeats);
}

static int is_vehicle_due(const xl_client *client, int place, uint64_t now) {
    if (client->own[place].id == XL_NO_VEHICLE || !client->own[place].has_news || !client->own[place].is_told) {
        return 0;
    }
    return client->own[place].repeats < most_repeats || now - client->own[place].told_at >= parked_every ||
           !is_same_vehicle(&client->own[place].state, &client->own[place].told);
}

static void put_client_states(xl_client *client, packet *out, uint64_t now) {
    uint8_t body[64];
    if (is_player_due(client, now)) {
        xl_writer writer = xl_write_to(body, sizeof body);
        xl_put8(&writer, client->me);
        xl_put32(&writer, client->state_time);
        put_player_state(&writer, &client->state);
        client->has_news = 0;
        client->repeats = repeats_after(client->repeats, is_same_player(&client->state, &client->told));
        client->told = client->state;
        client->told_at = now;
        put_record(out, player_record, body, (size_t)(writer.at - body));
    }
    for (int i = 0; i < XL_OWN_VEHICLES; i++) {
        xl_writer writer = xl_write_to(body, sizeof body);
        if (!is_vehicle_due(client, i, now)) {
            continue;
        }
        xl_put16(&writer, client->own[i].id);
        xl_put32(&writer, client->own[i].state_time);
        put_vehicle_state(&writer, &client->own[i].state);
        client->own[i].has_news = 0;
        client->own[i].repeats =
            repeats_after(client->own[i].repeats, is_same_vehicle(&client->own[i].state, &client->own[i].told));
        client->own[i].told = client->own[i].state;
        client->own[i].told_at = now;
        put_record(out, vehicle_record, body, (size_t)(writer.at - body));
    }
    client->stated_at = now;
}

/* That we listen has to be told again and again, as any packet may get lost. */
static int is_hearing_due(const xl_client *client, uint64_t now) {
    return !client->is_hearing_told || (client->hears && now - client->hearing_told_at >= hearing_every);
}

static void put_hearing(xl_client *client, packet *out, uint64_t now) {
    const uint8_t body[2] = {(uint8_t)(client->hears ? hears_flag : 0), client->channel_of_radio};
    if (put_record(out, voice_record, body, sizeof body)) {
        client->is_hearing_told = 1;
        client->hearing_told_at = now;
    }
}

static int has_states(const xl_client *client, uint64_t now) {
    int count = is_player_due(client, now);
    for (int i = 0; i < XL_OWN_VEHICLES; i++) {
        count += is_vehicle_due(client, i, now);
    }
    return count > 0;
}

void xl_client_update(xl_client *client, uint64_t now) {
    packet out;
    client->updated_at = now;
    if (client->status == XL_OFFLINE) {
        return;
    }
    if (client->status == XL_JOINING) {
        if (now - client->started_at >= give_up_after) {
            stop_client(client, XL_NO_ANSWER);
        } else if (client->asked_at == 0 || now - client->asked_at >= ask_every) {
            ask_to_join(client, now);
        }
        return;
    }
    if (now - client->channel.heard_at >= lost_after) {
        stop_client(client, XL_LOST);
        return;
    }
    pump_client(client, now);
    const int is_state_due = now - client->stated_at >= state_every && has_states(client, now);
    const int tells_hearing = is_hearing_due(client, now);
    if (!is_state_due && !tells_hearing &&
        (!has_common(&client->channel, now) || now - client->channel.sent_at < send_every)) {
        return;
    }
    start_packet(&out);
    if (tells_hearing) {
        put_hearing(client, &out, now);
    }
    put_common(&client->channel, &out, now);
    if (is_state_due) {
        /* A little room for them is always left by the longest piece of the stream being sent first and alone. */
        if (xl_room(&out.writer) < 64 * (1 + XL_OWN_VEHICLES)) {
            send_packet(&client->channel, &out, &client->server, client->send, client->context, now);
        }
        put_client_states(client, &out, now);
    }
    if (out.has_records) {
        send_packet(&client->channel, &out, &client->server, client->send, client->context, now);
    }
}

static void send_bye(xl_channel *channel, const xl_address *to, xl_send send, void *context, uint64_t now,
                     uint8_t reason) {
    for (int i = 0; i < 3; i++) { /* as any of them may get lost */
        packet out;
        start_packet(&out);
        put_record(&out, bye_record, &reason, 1);
        send_packet(channel, &out, to, send, context, now);
    }
}

void xl_client_leave(xl_client *client) {
    if (client->status == XL_JOINED) {
        send_bye(&client->channel, &client->server, client->send, client->context, client->channel.sent_at, XL_LEFT);
    }
    if (client->status != XL_OFFLINE) {
        stop_client(client, XL_LEFT);
    }
}

void xl_client_set_state(xl_client *client, const xl_player_state *state, uint32_t time) {
    if (client->status == XL_JOINED && (client->stated_at == 0 || time != client->state_time)) {
        client->state = *state;
        client->state_time = time;
        client->has_news = 1;
    }
}

void xl_client_set_look(xl_client *client, const xl_look *look) {
    client->look = *look;
    client->has_look = 1;
    client->is_look_told = 0;
}

uint16_t xl_client_add_vehicle(xl_client *client, const xl_build *build) {
    const int place = free_place(client);
    if (client->status != XL_JOINED || place < 0) {
        return XL_NO_VEHICLE;
    }
    for (int i = 0; i < 255; i++) {
        client->next_vehicle = (uint8_t)(client->next_vehicle == 255 ? 1 : client->next_vehicle + 1);
        const uint16_t id = (uint16_t)(((client->me + 1) << 8) | client->next_vehicle);
        if (!xl_client_vehicle(client, id) && own_place(client, id) < 0) {
            memset(&client->own[place], 0, sizeof client->own[place]);
            client->own[place].id = id;
            client->own[place].build = *build;
            return id;
        }
    }
    return XL_NO_VEHICLE;
}

void xl_client_set_build(xl_client *client, uint16_t vehicle, const xl_build *build) {
    const int place = own_place(client, vehicle);
    if (place >= 0) {
        client->own[place].build = *build;
        client->own[place].is_told = 0;
    }
}

void xl_client_set_vehicle(xl_client *client, uint16_t vehicle, const xl_vehicle_state *state, uint32_t time) {
    const int place = own_place(client, vehicle);
    if (place >= 0 && (client->own[place].state_time != time || client->own[place].state_time == 0)) {
        client->own[place].state = *state;
        client->own[place].state_time = time;
        client->own[place].has_news = 1;
    }
}

void xl_client_remove_vehicle(xl_client *client, uint16_t vehicle) {
    const int place = own_place(client, vehicle);
    if (place >= 0) {
        client->own[place].is_leaving = 1;
    }
}

int xl_client_chat(xl_client *client, const char *text) {
    uint8_t body[1 + XL_TEXT];
    xl_writer writer = xl_write_to(body, sizeof body);
    xl_put8(&writer, client->me);
    xl_put_text(&writer, text, XL_TEXT);
    return client->status == XL_JOINED && finish_message(&client->channel.stream, chat_message, body, &writer);
}

int xl_client_hit(xl_client *client, uint8_t player, uint32_t percent, uint32_t weapon) {
    uint8_t body[6];
    xl_writer writer = xl_write_to(body, sizeof body);
    xl_put8(&writer, player);
    xl_put8(&writer, percent < 255 ? percent : 255);
    xl_put32(&writer, weapon);
    return client->status == XL_JOINED && finish_message(&client->channel.stream, hit_message, body, &writer);
}

int xl_client_animate(xl_client *client, const xl_animation *animation) {
    uint8_t body[10];
    xl_writer writer = xl_write_to(body, sizeof body);
    xl_put8(&writer, client->me);
    xl_put32(&writer, animation->file);
    xl_put32(&writer, animation->clip);
    xl_put8(&writer, animation->is_loop);
    return client->status == XL_JOINED && finish_message(&client->channel.stream, animation_message, body, &writer);
}

int xl_client_custom(xl_client *client, uint8_t player, uint32_t kind, const void *bytes, size_t size) {
    uint8_t body[5 + XL_CUSTOM];
    xl_writer writer = xl_write_to(body, sizeof body);
    xl_put8(&writer, player);
    xl_put32(&writer, kind);
    xl_put(&writer, bytes, size);
    return client->status == XL_JOINED && finish_message(&client->channel.stream, custom_message, body, &writer);
}

int xl_client_set_world(xl_client *client, const xl_world *world) {
    uint8_t body[8];
    xl_writer writer = xl_write_to(body, sizeof body);
    xl_put32(&writer, world->time);
    xl_put32(&writer, world->weather);
    return client->status == XL_JOINED && client->leader == client->me &&
           finish_message(&client->channel.stream, world_message, body, &writer);
}

int xl_client_command(xl_client *client, xl_command command, uint8_t player, uint32_t number, const char *text) {
    uint8_t body[4 + XL_TEXT];
    xl_writer writer = xl_write_to(body, sizeof body);
    xl_put8(&writer, (uint32_t)command);
    xl_put8(&writer, player);
    xl_put16(&writer, number < 0xffff ? number : 0xffff);
    xl_put_text(&writer, text ? text : "", XL_TEXT);
    return client->status == XL_JOINED && finish_message(&client->channel.stream, command_message, body, &writer);
}

void xl_client_listen(xl_client *client, int is_on, uint8_t radio) {
    const uint8_t hears = is_on != 0;
    const uint8_t channel = (uint8_t)(hears ? radio : 0);
    if (client->hears != hears || client->channel_of_radio != channel) {
        client->hears = hears;
        client->channel_of_radio = channel;
        client->is_hearing_told = 0;
    }
}

void xl_client_talk(xl_client *client, xl_way way, const void *bytes, size_t size) {
    uint8_t body[5 + XL_VOICE];
    xl_writer writer = xl_write_to(body, sizeof body);
    packet out;
    if (client->status != XL_JOINED || size == 0 || size > XL_VOICE) {
        return;
    }
    xl_put8(&writer, client->hears ? hears_flag : 0);
    xl_put8(&writer, client->channel_of_radio);
    xl_put8(&writer, (uint32_t)way);
    xl_put16(&writer, client->voice_count++);
    xl_put(&writer, bytes, size);
    start_packet(&out);
    put_record(&out, voice_record, body, (size_t)(writer.at - body));
    send_packet(&client->channel, &out, &client->server, client->send, client->context, client->updated_at);
}

/* --- The one who hosts --- */

static int has_own_time(const xl_server *server) {
    return server->rules[XL_RULE_TIME] != 0;
}

static void set_clock(xl_server *server) {
    server->clock = (double)server->rules[XL_RULE_CLOCK] * 60.0;
}

void xl_server_start(xl_server *server, const char *name, const char *password, int most_players, int is_pvp,
                     const uint8_t random[64], xl_send send, void *context) {
    char plain[XL_PASSWORD];
    memset(server, 0, sizeof *server);
    server->is_running = 1;
    copy_text(server->name, name, sizeof server->name);
    copy_text(plain, password, sizeof plain);
    server->has_password = plain[0] != '\0';
    if (server->has_password) {
        hash_password(plain, server->password_hash);
    }
    server->most_players = (uint8_t)(most_players < 1                 ? 1
                                     : most_players > XL_MOST_PLAYERS ? XL_MOST_PLAYERS
                                                                      : most_players);
    server->is_pvp = is_pvp != 0;
    server->leader = XL_NOBODY;
    server->settings_version = 1;
    for (int i = 0; i < XL_RULES; i++) {
        server->rules[i] = xl_rule_about(i)->normal;
    }
    set_clock(server);
    server->send = send;
    server->context = context;
    memcpy(server->secret, random, XL_KEY);
    memcpy(server->cookie_key, random + XL_KEY, XL_KEY);
    xl_public_key(server->secret, server->open_key);
}

int xl_server_players(const xl_server *server) {
    int count = 0;
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        count += server->members[i].is_here;
    }
    return count;
}

static void log_event(const xl_server *server, xl_event_kind kind, uint8_t player, const char *text, uint32_t number) {
    xl_event event;
    if (!server->on_event) {
        return;
    }
    memset(&event, 0, sizeof event);
    event.kind = kind;
    event.player = player;
    event.number = number;
    copy_text(event.text, text, sizeof event.text);
    server->on_event(server->context, &event);
}

static void choose_leader(xl_server *server) {
    server->leader = XL_NOBODY;
    for (int i = 0; i < XL_MOST_PLAYERS && !has_own_time(server); i++) {
        if (server->members[i].is_here && !server->members[i].cannot_lead &&
            (server->leader == XL_NOBODY || server->members[i].number < server->members[server->leader].number)) {
            server->leader = (uint8_t)i;
        }
    }
}

static int member_drives(const xl_member *member, uint16_t vehicle) {
    return member->is_here && member->has_state && member->state.vehicle == vehicle && member->state.seat == XL_DRIVER;
}

/* Somebody who sits in it gets it, or it goes too. */
static void pass_on(xl_server *server, xl_shared_vehicle *vehicle) {
    int heir = -1;
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        const xl_member *const member = &server->members[i];
        if (member->is_here && member->has_state && member->state.vehicle == vehicle->id &&
            (heir < 0 || member->state.seat == XL_DRIVER)) {
            heir = i;
        }
    }
    if (heir < 0) {
        vehicle->id = XL_NO_VEHICLE;
    } else {
        vehicle->owner = (uint8_t)heir;
        vehicle->has_state = 0;
    }
}

static void remove_member(xl_server *server, int place, xl_reason reason) {
    xl_member *const member = &server->members[place];
    member->is_here = 0;
    member->left_because = (uint8_t)reason;
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        if (server->vehicles[i].id != XL_NO_VEHICLE && server->vehicles[i].owner == place) {
            pass_on(server, &server->vehicles[i]);
        }
    }
    log_event(server, XL_EVENT_LEFT, (uint8_t)place, member->name, reason);
    choose_leader(server);
}

static void make_cookie(const xl_server *server, const xl_address *from, const uint8_t *player_key,
                        const uint8_t number[8], uint8_t out[cookie_size]) {
    uint8_t text[8 + 6 + XL_KEY];
    uint8_t hash[XL_HASH];
    memcpy(text, number, 8);
    memcpy(text + 8, from->ip, 4);
    text[12] = (uint8_t)from->port;
    text[13] = (uint8_t)(from->port >> 8);
    memcpy(text + 14, player_key, XL_KEY);
    xl_hmac(server->cookie_key, XL_KEY, text, sizeof text, hash);
    memcpy(out, number, 8);
    memcpy(out + 8, hash, cookie_size - 8);
}

static void refuse(const xl_server *server, const xl_address *to, const uint8_t *player_key, xl_reason reason) {
    uint8_t out[32];
    xl_writer writer = xl_write_to(out, sizeof out);
    put_header(&writer, refused_packet);
    xl_put(&writer, player_key, 8);
    xl_put8(&writer, (uint32_t)reason);
    server->send(server->context, to, out, (size_t)(writer.at - out));
}

static void answer_hello(xl_server *server, const xl_address *from, xl_reader *reader, uint8_t version, uint64_t now) {
    uint8_t out[asking_size];
    uint8_t key[XL_KEY];
    uint8_t number[8];
    uint8_t cookie[cookie_size];
    xl_writer writer = xl_write_to(out, sizeof out);
    xl_writer numbers = xl_write_to(number, sizeof number);
    xl_get(reader, key, sizeof key);
    if (reader->is_bad) {
        return;
    }
    if (version != XL_VERSION) {
        refuse(server, from, key, XL_OTHER_VERSION);
        return;
    }
    xl_put32(&numbers, (uint32_t)now);
    xl_put32(&numbers, server->cookie_count++);
    make_cookie(server, from, key, number, cookie);
    put_header(&writer, challenge_packet);
    xl_put(&writer, cookie, sizeof cookie);
    xl_put(&writer, server->open_key, XL_KEY);
    xl_put8(&writer, server->has_password);
    server->send(server->context, from, out, (size_t)(writer.at - out));
}

static int is_used(const xl_server *server, const uint8_t cookie[cookie_size]) {
    for (size_t i = 0; i < 64; i++) {
        if (memcmp(server->used_cookies[i], cookie, 8) == 0) {
            return 1;
        }
    }
    return 0;
}

enum { guess_time = 10000 };

/* The place of an address among those with a wrong password, or -1. */
static int guesser_at(const xl_server *server, const xl_address *from, uint64_t now) {
    for (int i = 0; i < XL_GUESSERS; i++) {
        if (server->guessers[i].count > 0 && now - server->guessers[i].at < guess_time &&
            memcmp(server->guessers[i].ip, from->ip, sizeof from->ip) == 0) {
            return i;
        }
    }
    return -1;
}

/* Too many wrong passwords in a short time, from the same address. The others can still join. */
static int is_guessing(const xl_server *server, const xl_address *from, uint64_t now) {
    enum { most_failures = 10 };
    const int place = guesser_at(server, from, now);
    return place >= 0 && server->guessers[place].count >= most_failures;
}

static void remember_guess(xl_server *server, const xl_address *from, uint64_t now) {
    int place = guesser_at(server, from, now);
    if (place < 0) {
        place = 0;
        for (int i = 1; i < XL_GUESSERS; i++) {
            place = server->guessers[i].at < server->guessers[place].at ? i : place;
        }
        memcpy(server->guessers[place].ip, from->ip, sizeof from->ip);
        server->guessers[place].count = 0;
    }
    server->guessers[place].count++;
    server->guessers[place].at = now;
}

static void let_in(xl_server *server, const xl_address *from, uint8_t *bytes, size_t size, xl_reader *reader,
                   uint64_t now) {
    enum { inner = join_body_size };
    uint8_t key[XL_KEY];
    uint8_t cookie[cookie_size];
    uint8_t right[cookie_size];
    uint8_t player_sends[XL_KEY];
    uint8_t host_sends[XL_KEY];
    int place = -1;
    xl_get(reader, key, sizeof key);
    xl_get(reader, cookie, sizeof cookie);
    if (reader->is_bad || xl_rest(reader) != inner + XL_TAG) {
        return;
    }
    make_cookie(server, from, key, cookie, right);
    xl_reader numbers = xl_read_from(cookie, 4);
    if (!xl_same(cookie, right, sizeof right) || (uint32_t)now - xl_get32(&numbers) > cookie_lasts) {
        return; /* not from us, or too old: they ask again */
    }
    if (is_used(server, cookie) || is_guessing(server, from, now)) {
        return; /* they are in already, and only asked twice */
    }
    if (!make_keys(server->secret, key, key, server->open_key, cookie, server->password_hash, player_sends,
                   host_sends)) {
        return;
    }
    const size_t open = size - inner - XL_TAG;
    if (!xl_open(player_sends, 0, bytes, open, bytes + open, inner, bytes + open + inner)) {
        remember_guess(server, from, now);
        refuse(server, from, key, XL_WRONG_PASSWORD);
        return;
    }
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        if (server->members[i].is_here && is_same_address(&server->members[i].address, from)) {
            remove_member(server, i, XL_LOST); /* the same one, who has started again */
        }
    }
    for (int i = 0; i < server->most_players && place < 0; i++) {
        place = server->members[i].is_here ? -1 : i;
    }
    if (place < 0) {
        refuse(server, from, key, XL_FULL);
        return;
    }
    memcpy(server->used_cookies[server->next_used++ % 64], cookie, 8);
    xl_member *const member = &server->members[place];
    const uint8_t turn = (uint8_t)(member->turn == 255 ? 1 : member->turn + 1);
    memset(member, 0, sizeof *member);
    member->turn = turn;
    member->address = *from;
    member->number = server->next_number++;
    member->told_leader = XL_NOBODY;
    member->packets_left = most_packets;
    member->messages_left = most_messages;
    member->budget_at = now;
    memcpy(member->open_key, key, XL_KEY);
    xl_reader body = xl_read_from(bytes + open, inner);
    xl_get_text(&body, member->name, sizeof member->name);
    xl_get_text(&body, member->menu, sizeof member->menu);
    const uint8_t flags = xl_get8(&body);
    member->cannot_lead = flags & cannot_lead_flag;
    member->knows_orders = (flags & knows_orders_flag) != 0;
    member->voices_left = most_voices;
    if (member->name[0] == '\0') {
        copy_text(member->name, "Player", sizeof member->name);
    }
    start_channel(&member->channel, host_sends, player_sends, now);
    member->is_here = 1;
    choose_leader(server);
    log_event(server, XL_EVENT_JOINED, (uint8_t)place, member->name, 0);
}

typedef struct sender {
    xl_server *server;
    int place;
    uint64_t now;
} sender;

/* One that does not get through to everybody is not worth stopping for. */
static void tell_all(xl_server *server, int except, int type, const uint8_t *body, const xl_writer *writer) {
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        if (i != except && server->members[i].is_here && server->members[i].is_welcome) {
            finish_message(&server->members[i].channel.stream, type, body, writer);
        }
    }
}

static int spend(xl_member *member, int price) {
    if (member->messages_left < price) {
        return 0;
    }
    member->messages_left -= price;
    return 1;
}

/* For what the sender does not send again: it may be paid in the next seconds. */
static int spend_ahead(xl_member *member, int price) {
    enum { most_debt = 2 * most_messages };
    if (member->messages_left <= -most_debt) {
        return 0;
    }
    member->messages_left -= price;
    return 1;
}

static xl_shared_vehicle *find_shared(xl_server *server, uint16_t id) {
    for (int i = 0; id != XL_NO_VEHICLE && i < XL_MOST_VEHICLES; i++) {
        if (server->vehicles[i].id == id) {
            return &server->vehicles[i];
        }
    }
    return NULL;
}

static void tell_gone(xl_server *server, int place, uint16_t vehicle) {
    uint8_t out[2];
    xl_writer writer = xl_write_to(out, sizeof out);
    xl_put16(&writer, vehicle);
    finish_message(&server->members[place].channel.stream, vehicle_gone_message, out, &writer);
}

static int is_empty(const xl_server *server, uint16_t vehicle) {
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        const xl_member *const member = &server->members[i];
        if (member->is_here && member->has_state && member->state.vehicle == vehicle) {
            return 0;
        }
    }
    return 1;
}

/* When there are too many, a parked one goes: of the player who has the most. */
static xl_shared_vehicle *clear_parked(xl_server *server) {
    int counts[XL_MOST_PLAYERS] = {0};
    xl_shared_vehicle *found = NULL;
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        if (server->vehicles[i].id != XL_NO_VEHICLE && server->vehicles[i].owner < XL_MOST_PLAYERS) {
            counts[server->vehicles[i].owner]++;
        }
    }
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        xl_shared_vehicle *const vehicle = &server->vehicles[i];
        if (vehicle->id != XL_NO_VEHICLE && vehicle->owner < XL_MOST_PLAYERS && is_empty(server, vehicle->id) &&
            (!found || counts[vehicle->owner] > counts[found->owner])) {
            found = vehicle;
        }
    }
    if (found) {
        tell_gone(server, found->owner, found->id);
        found->id = XL_NO_VEHICLE;
        found->owner = XL_NOBODY;
    }
    return found;
}

static int share_vehicle(xl_server *server, int place, xl_reader *body) {
    const uint16_t id = xl_get16(body);
    int owned = 0;
    xl_get16(body); /* the owner and the version are ours to say */
    xl_shared_vehicle *vehicle = find_shared(server, id);
    if (body->is_bad || id == XL_NO_VEHICLE) {
        return 0;
    }
    if (vehicle) {
        if (vehicle->owner != place) {
            return 1; /* it has just gone to somebody else */
        }
    } else if ((id >> 8) != place + 1) {
        return 1; /* gone in the meantime */
    }
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        owned += server->vehicles[i].id != XL_NO_VEHICLE && server->vehicles[i].owner == place;
        if (!vehicle && server->vehicles[i].id == XL_NO_VEHICLE) {
            vehicle = &server->vehicles[i];
            vehicle->owner = XL_NOBODY;
        }
    }
    const int is_new = !vehicle || vehicle->id == XL_NO_VEHICLE;
    const int is_allowed =
        is_new ? owned < XL_OWN_VEHICLES && spend(&server->members[place], 5) : spend_ahead(&server->members[place], 5);
    if (is_allowed && !vehicle) {
        vehicle = clear_parked(server);
    }
    if (!is_allowed || !vehicle) {
        if (is_new) {
            tell_gone(server, place, id); /* they can try it again */
        }
        return 1;
    }
    if (!get_build(body, &vehicle->build)) {
        vehicle->id = XL_NO_VEHICLE;
        return 0;
    }
    if (vehicle->id == XL_NO_VEHICLE) {
        vehicle->id = id;
        vehicle->owner = (uint8_t)place;
        vehicle->has_state = 0;
    }
    vehicle->build_version++;
    return 1;
}

/* --- Who hears and reads what --- */

static int is_listed(const xl_server *server, int place) {
    return place >= 0 && place < XL_MOST_PLAYERS && server->members[place].is_here && server->members[place].is_welcome;
}

/* `reach` is that of a rule: in metres, or XL_EVERYBODY. */
static int is_within(const xl_server *server, int a, int b, uint16_t reach) {
    const xl_member *const one = &server->members[a];
    const xl_member *const other = &server->members[b];
    const float most = (float)reach;
    if (reach >= XL_EVERYBODY || a == b) {
        return 1;
    }
    return reach != 0 && one->has_state && other->has_state &&
           distance_squared(&one->state.position, &other->state.position) <= most * most;
}

static void tell_line(xl_server *server, int place, int player, const char *text) {
    uint8_t body[1 + XL_TEXT];
    xl_writer writer = xl_write_to(body, sizeof body);
    xl_put8(&writer, player < 0 ? XL_NOBODY : (uint32_t)player);
    xl_put_text(&writer, text, XL_TEXT);
    finish_message(&server->members[place].channel.stream, chat_message, body, &writer);
}

static void tell_near(xl_server *server, int from, int player, const char *text, uint16_t reach) {
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        if (is_listed(server, i) && is_within(server, from, i, reach)) {
            tell_line(server, i, player, text);
        }
    }
}

/* Puts texts one after the other, and cuts off what does not fit. */
static void join_texts(char *out, size_t room, const char *a, const char *b, const char *c, const char *d) {
    const char *const parts[] = {a, b, c, d};
    size_t used = 0;
    for (int i = 0; i < 4; i++) {
        for (const char *at = parts[i]; *at && used + 1 < room; at++) {
            out[used++] = *at;
        }
    }
    out[used] = '\0';
}

/* Returns what comes after the command, or 0 when the text is another one. */
static const char *after_word(const char *text, const char *word) {
    const size_t length = strlen(word);
    if (strncmp(text, word, length) != 0 || (text[length] != ' ' && text[length] != '\0')) {
        return NULL;
    }
    for (text += length; *text == ' '; text++) {
    }
    return text;
}

static void take_chat(xl_server *server, int from, const char *text) {
    const xl_member *const member = &server->members[from];
    const uint16_t reach = server->rules[XL_RULE_CHAT];
    const char *const does = after_word(text, "/me");
    const char *const happens = after_word(text, "/do");
    const char *const aside = after_word(text, "/ooc"); /* as themselves, not as who they play */
    char line[XL_TEXT];
    if (member->is_silent || (reach == 0 && member->level == XL_GUEST)) {
        tell_line(server, from, -1, member->is_silent ? "An admin has silenced you." : "Messages are off here.");
        return;
    }
    if (does && *does) {
        join_texts(line, sizeof line, "* ", member->name, " ", does);
        tell_near(server, from, -1, line, reach);
    } else if (happens && *happens) {
        join_texts(line, sizeof line, "* ", happens, " - ", member->name);
        tell_near(server, from, -1, line, reach);
    } else if (aside && *aside) {
        join_texts(line, sizeof line, "(( ", aside, " ))", "");
        tell_near(server, from, from, line, XL_EVERYBODY);
    } else if (text[0] == '/') {
        tell_line(server, from, -1, "/me waves, /do It starts to rain, /ooc for everybody");
        return;
    } else {
        join_texts(line, sizeof line, text, "", "", "");
        tell_near(server, from, from, line, reach == 0 ? XL_EVERYBODY : reach);
    }
    log_event(server, XL_EVENT_CHAT, (uint8_t)from, text, 0);
}

/* Whether this listener has room for one more voice. The nearest ones win when there are too many. */
static int let_talk(const xl_server *server, xl_member *listener, int talker, uint64_t now) {
    int chosen = -1;
    float farthest = distance_squared(&listener->state.position, &server->members[talker].state.position);
    for (int i = 0; i < XL_TALKERS; i++) {
        const int is_over = now - listener->talkers[i].at > talking_lasts || listener->talkers[i].at == 0;
        if (!is_over && listener->talkers[i].player == talker) {
            listener->talkers[i].at = now;
            return 1;
        }
        chosen = is_over && chosen < 0 ? i : chosen;
    }
    for (int i = 0; chosen < 0 && i < XL_TALKERS; i++) {
        const float away =
            distance_squared(&listener->state.position, &server->members[listener->talkers[i].player].state.position);
        if (away > farthest * 1.2F) { /* otherwise two at the same distance would take turns */
            farthest = away;
            chosen = i;
        }
    }
    if (chosen < 0) {
        return 0;
    }
    listener->talkers[chosen].player = (uint8_t)talker;
    listener->talkers[chosen].at = now;
    return 1;
}

static void take_voice(xl_server *server, int place, xl_reader *body, uint64_t now) {
    xl_member *const member = &server->members[place];
    const uint8_t flags = xl_get8(body);
    const uint8_t radio = xl_get8(body);
    uint8_t out[4 + XL_VOICE];
    xl_writer writer = xl_write_to(out, sizeof out);
    if (body->is_bad) {
        return;
    }
    member->hears = (flags & hears_flag) != 0;
    member->radio = radio;
    member->hears_at = now;
    if (xl_rest(body) == 0) {
        return;
    }
    const uint8_t way = xl_get8(body);
    const uint16_t number = xl_get16(body);
    const int is_radio = way == XL_RADIO;
    if (body->is_bad || xl_rest(body) == 0 || xl_rest(body) > XL_VOICE || member->voices_left <= 0 ||
        member->is_silent || (is_radio && (radio == 0 || server->rules[XL_RULE_RADIO] == 0)) ||
        server->rules[XL_RULE_VOICE] == 0) {
        return;
    }
    member->voices_left--;
    xl_put8(&writer, (uint32_t)place);
    xl_put8(&writer, XL_NEAR);
    xl_put16(&writer, number);
    xl_put(&writer, body->at, xl_rest(body));
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        xl_member *const listener = &server->members[i];
        const int gets_radio = is_radio && listener->radio == radio; /* those next to you hear you without one */
        packet sent;
        if (i == place || !is_listed(server, i) || !listener->hears || now - listener->hears_at > hearing_lasts ||
            listener->told_turn[place] != member->turn ||
            (!gets_radio && !is_within(server, place, i, server->rules[XL_RULE_VOICE])) ||
            !let_talk(server, listener, place, now)) {
            continue;
        }
        out[1] = gets_radio ? XL_RADIO : XL_NEAR;
        start_packet(&sent);
        put_record(&sent, voice_record, out, (size_t)(writer.at - out));
        send_packet(&listener->channel, &sent, &listener->address, server->send, server->context, now);
    }
}

/* --- Admins --- */

static int is_banned(const xl_server *server, const uint8_t ip[4]) {
    for (int i = 0; i < server->ban_count; i++) {
        if (memcmp(server->bans[i], ip, 4) == 0) {
            return 1;
        }
    }
    return 0;
}

void xl_server_ban_address(xl_server *server, const uint8_t ip[4]) {
    if (ip[0] == 0 || is_banned(server, ip)) { /* no network has an address with a 0 there, only practice players */
        return;
    }
    if (server->ban_count == XL_BANS) { /* the oldest one makes room */
        memmove(server->bans[0], server->bans[1], sizeof server->bans - sizeof server->bans[0]);
        server->ban_count--;
    }
    memcpy(server->bans[server->ban_count++], ip, 4);
}

static void send_order(xl_server *server, int place, int by, int order, uint32_t number, const xl_vector *where,
                       const char *text) {
    static const xl_vector nowhere = {0.0F, 0.0F, 0.0F};
    uint8_t body[16 + XL_TEXT];
    xl_writer writer = xl_write_to(body, sizeof body);
    if (!server->members[place].knows_orders) {
        if (order == XL_ORDER_ANNOUNCE) {
            tell_line(server, place, -1, text);
        }
        return;
    }
    xl_put8(&writer, (uint32_t)order);
    xl_put8(&writer, by < 0 ? XL_NOBODY : (uint32_t)by);
    xl_put16(&writer, number);
    put_vector(&writer, where ? where : &nowhere);
    xl_put_text(&writer, text, XL_TEXT);
    finish_message(&server->members[place].channel.stream, order_message, body, &writer);
}

static void log_in(xl_server *server, int from, const char *password, uint64_t now) {
    xl_member *const member = &server->members[from];
    uint8_t hash[XL_HASH];
    if (member->level != XL_GUEST) {
        return;
    }
    if (!server->has_admin_password) {
        tell_line(server, from, -1, "This game has no password for admins.");
        return;
    }
    hash_password(password, hash);
    if (!is_guessing(server, &member->address, now) && xl_same(hash, server->admin_hash, XL_HASH)) {
        member->level = XL_ADMIN;
        tell_line(server, from, -1, "You are an admin now.");
        log_event(server, XL_EVENT_COMMAND, (uint8_t)from, "", XL_COMMAND_LOGIN);
    } else {
        remember_guess(server, &member->address, now);
        tell_line(server, from, -1, "The password for admins is wrong.");
    }
}

static void log_command(xl_server *server, int from, int command, uint32_t number, const char *text) {
    xl_event event;
    if (!server->on_event) {
        return;
    }
    memset(&event, 0, sizeof event);
    event.kind = XL_EVENT_COMMAND;
    event.player = from < 0 ? XL_NOBODY : (uint8_t)from;
    event.number = (uint32_t)command;
    event.other = number;
    copy_text(event.text, text, sizeof event.text);
    server->on_event(server->context, &event);
}

/* `from` is -1 for the host itself. Nobody can do anything to somebody of the same level, or of a higher one. */
static void take_command(xl_server *server, int from, int command, uint8_t player, uint32_t number, const char *text,
                         uint64_t now) {
    const int level = from < 0 ? XL_OWNER + 1 : server->members[from].level;
    const int is_one = is_listed(server, player);
    const int is_below = is_one && (server->members[player].level < level) && player != from;
    xl_member *const target = is_one ? &server->members[player] : NULL;
    if (command == XL_COMMAND_LOGIN) {
        if (from >= 0) {
            log_in(server, from, text, now);
        }
        return;
    }
    if (level < XL_ADMIN) {
        return;
    }
    switch (command) {
    case XL_COMMAND_RULE:
        if (player >= XL_RULES) {
            return;
        }
        xl_server_set_rule(server, player, number);
        log_command(server, from, command, server->rules[player], xl_rule_about(player)->key);
        return;
    case XL_COMMAND_PVP:
        xl_server_set_pvp(server, number != 0);
        log_command(server, from, command, number != 0, "");
        return;
    case XL_COMMAND_KICK:
    case XL_COMMAND_BAN:
        if (!is_below) {
            return;
        }
        log_command(server, from, command, 0, target->name);
        if (command == XL_COMMAND_BAN) {
            xl_server_ban_address(server, target->address.ip);
        }
        xl_server_kick(server, player);
        return;
    case XL_COMMAND_SILENCE:
        if (!is_below) {
            return;
        }
        target->is_silent = number != 0;
        tell_line(server, player, -1, number != 0 ? "An admin has silenced you." : "You can talk and write again.");
        log_command(server, from, command, number != 0, target->name);
        return;
    case XL_COMMAND_ADMIN:
        if (!is_below || level < XL_OWNER) {
            return;
        }
        target->level = number != 0 ? XL_ADMIN : XL_GUEST;
        tell_line(server, player, -1, number != 0 ? "You are an admin now." : "You are no admin any more.");
        log_command(server, from, command, number != 0, target->name);
        return;
    case XL_COMMAND_FORGIVE:
        server->ban_count = 0;
        log_command(server, from, command, 0, "");
        return;
    case XL_COMMAND_ANNOUNCE:
        if (text[0] == '\0') {
            return;
        }
        for (int i = 0; i < XL_MOST_PLAYERS; i++) {
            if (is_listed(server, i)) {
                send_order(server, i, from, XL_ORDER_ANNOUNCE, 0, NULL, text);
            }
        }
        log_command(server, from, command, 0, text);
        return;
    case XL_COMMAND_BRING:
    case XL_COMMAND_FREEZE:
    case XL_COMMAND_HEAL: {
        const int order = command == XL_COMMAND_BRING    ? XL_ORDER_GO
                          : command == XL_COMMAND_FREEZE ? XL_ORDER_FREEZE
                                                         : XL_ORDER_HEAL;
        const xl_vector *const where = from >= 0 ? &server->members[from].state.position : NULL;
        if (player != XL_NOBODY && !is_one) {
            return;
        }
        if (command == XL_COMMAND_BRING && (from < 0 || !server->members[from].has_state)) {
            return;
        }
        for (int i = 0; i < XL_MOST_PLAYERS; i++) {
            const int may = command == XL_COMMAND_HEAL ||
                            (i != from && (command != XL_COMMAND_FREEZE || server->members[i].level < level));
            if (is_listed(server, i) && may && (player == XL_NOBODY || player == i)) {
                send_order(server, i, from, order, number != 0, where, "");
            }
        }
        log_command(server, from, command, number != 0, player == XL_NOBODY ? "everybody" : target->name);
        return;
    }
    default:
        return;
    }
}

static int take_server_message(void *context, int type, xl_reader *in) {
    const sender *const from = (const sender *)context;
    xl_server *const server = from->server;
    xl_member *const member = &server->members[from->place];
    uint8_t out[XL_MESSAGE];
    xl_writer writer = xl_write_to(out, sizeof out);
    switch (type) {
    case look_message:
        xl_get16(in);
        if (!spend_ahead(member, 5)) {
            return 1;
        }
        if (!get_look(in, &member->look)) {
            return 0;
        }
        member->look_version = (uint8_t)(member->look_version == 255 ? 1 : member->look_version + 1);
        return 1;
    case vehicle_message:
        return share_vehicle(server, from->place, in);
    case vehicle_gone_message: {
        xl_shared_vehicle *const vehicle = find_shared(server, xl_get16(in));
        if (vehicle && vehicle->owner == from->place) {
            vehicle->id = XL_NO_VEHICLE;
        }
        return !in->is_bad;
    }
    case chat_message: {
        char text[XL_TEXT];
        xl_get8(in);
        xl_get_text(in, text, sizeof text);
        if (!in->is_bad && text[0] != '\0' && spend(member, 10)) {
            take_chat(server, from->place, text);
        }
        return !in->is_bad;
    }
    case command_message: {
        char text[XL_TEXT];
        const uint8_t command = xl_get8(in);
        const uint8_t player = xl_get8(in);
        const uint16_t number = xl_get16(in);
        xl_get_text(in, text, sizeof text);
        if (!in->is_bad && (member->level != XL_GUEST || spend(member, 10))) {
            take_command(server, from->place, command, player, number, text, from->now);
        }
        return !in->is_bad;
    }
    case hit_message: {
        const uint8_t target = xl_get8(in);
        const uint8_t percent = xl_get8(in);
        const uint32_t weapon = xl_get32(in);
        if (in->is_bad) {
            return 0;
        }
        const uint32_t harm = ((uint32_t)percent * server->rules[XL_RULE_DAMAGE]) / 100;
        if (server->is_pvp && server->rules[XL_RULE_DEATH] == 0 && harm > 0 && target < XL_MOST_PLAYERS &&
            target != from->place && server->members[target].is_here && server->members[target].is_welcome &&
            spend(member, 1)) {
            xl_put8(&writer, (uint32_t)from->place);
            xl_put8(&writer, harm < 255 ? harm : 255);
            xl_put32(&writer, weapon);
            finish_message(&server->members[target].channel.stream, hit_message, out, &writer);
        }
        return 1;
    }
    case animation_message:
        xl_get8(in);
        xl_put8(&writer, (uint32_t)from->place);
        xl_put32(&writer, xl_get32(in));
        xl_put32(&writer, xl_get32(in));
        xl_put8(&writer, xl_get8(in));
        if (!in->is_bad && spend(member, 4)) {
            tell_all(server, from->place, animation_message, out, &writer);
        }
        return !in->is_bad;
    case custom_message: {
        const uint8_t target = xl_get8(in);
        xl_put8(&writer, (uint32_t)from->place);
        xl_put32(&writer, xl_get32(in));
        if (in->is_bad || xl_rest(in) > XL_CUSTOM) {
            return 0;
        }
        xl_put(&writer, in->at, xl_rest(in));
        if (!spend(member, 2)) {
            return 1;
        }
        if (target == XL_NOBODY) {
            tell_all(server, from->place, custom_message, out, &writer);
        } else if (target < XL_MOST_PLAYERS && server->members[target].is_here && server->members[target].is_welcome) {
            finish_message(&server->members[target].channel.stream, custom_message, out, &writer);
        }
        return 1;
    }
    case world_message: {
        xl_world world;
        world.time = xl_get32(in);
        world.weather = xl_get32(in);
        if (!in->is_bad && server->leader == from->place && world.time < 86400) {
            server->world = world;
            server->has_world = 1;
            server->world_version = (uint8_t)(server->world_version == 255 ? 1 : server->world_version + 1);
        }
        return !in->is_bad;
    }
    default:
        return 1; /* from a newer version */
    }
}

static void take_server_record(xl_server *server, int place, int type, xl_reader *body, uint64_t now) {
    xl_member *const member = &server->members[place];
    if (type == player_record) {
        xl_player_state state;
        xl_get8(body);
        const uint32_t time = xl_get32(body);
        get_player_state(body, &state);
        if (body->is_bad || (member->has_state && (int32_t)(time - member->state_time) <= 0 &&
                             (int32_t)(time - member->state_time) > -5000)) {
            return;
        }
        member->state = state;
        member->state_time = time;
        member->has_state = 1;
        member->state_number++;
        xl_shared_vehicle *const vehicle = find_shared(server, state.vehicle);
        if (vehicle && state.seat == XL_DRIVER && vehicle->owner != place &&
            (vehicle->owner >= XL_MOST_PLAYERS || !member_drives(&server->members[vehicle->owner], vehicle->id))) {
            vehicle->owner = (uint8_t)place;
            vehicle->has_state = 0; /* those of the last owner have another clock */
        }
    } else if (type == vehicle_record) {
        xl_vehicle_state state;
        xl_shared_vehicle *const vehicle = find_shared(server, xl_get16(body));
        const uint32_t time = xl_get32(body);
        get_vehicle_state(body, &state);
        if (!body->is_bad && vehicle && vehicle->owner == place) {
            vehicle->state = state;
            vehicle->state_time = time;
            vehicle->has_state = 1;
            vehicle->state_number++;
        }
    } else if (type == voice_record) {
        take_voice(server, place, body, now);
    } else if (type == bye_record) {
        remove_member(server, place, XL_LEFT);
    }
}

void xl_server_receive(xl_server *server, const xl_address *from, uint8_t *bytes, size_t size, uint64_t now) {
    xl_reader reader = xl_read_from(bytes, size);
    xl_reader body;
    int type = 0;
    if (!server->is_running || size < header_size || size > XL_PACKET || is_banned(server, from->ip)) {
        return;
    }
    if (bytes[0] == data_packet) {
        for (int i = 0; i < XL_MOST_PLAYERS; i++) {
            xl_member *const member = &server->members[i];
            sender context;
            context.server = server;
            context.place = i;
            context.now = now;
            if (!member->is_here || !is_same_address(&member->address, from)) {
                continue;
            }
            if (member->packets_left <= 0 || !open_packet(&member->channel, bytes, size, &reader, now)) {
                return;
            }
            member->packets_left--;
            while (member->is_here && next_record(&reader, &type, &body)) {
                const int common = take_common(&member->channel, type, &body, take_server_message, &context, now);
                if (common < 0) {
                    remove_member(server, i, XL_KICKED);
                } else if (common == 0) {
                    take_server_record(server, i, type, &body, now);
                }
            }
            return;
        }
        return;
    }
    uint8_t version = 0;
    const int kind = get_header(&reader, &version);
    if (kind == find_packet && size >= asking_size) {
        uint8_t out[asking_size];
        xl_writer writer = xl_write_to(out, sizeof out);
        put_header(&writer, here_packet);
        xl_put32(&writer, xl_get32(&reader));
        xl_put8(&writer, server->has_password);
        xl_put8(&writer, (uint32_t)xl_server_players(server));
        xl_put8(&writer, server->most_players);
        xl_put_text(&writer, server->name, sizeof server->name);
        server->send(server->context, from, out, (size_t)(writer.at - out));
    } else if (kind == hello_packet && size >= asking_size) {
        answer_hello(server, from, &reader, version, now);
    } else if (kind == join_packet && version == XL_VERSION) {
        let_in(server, from, bytes, size, &reader, now);
    }
}

/* Tells one of them what they do not know yet. Stops when there is no more room, and goes on the next time. */
static void pump_member(xl_server *server, int place) {
    xl_member *const member = &server->members[place];
    xl_stream *const stream = &member->channel.stream;
    uint8_t body[XL_MESSAGE];
    xl_writer writer = xl_write_to(body, sizeof body);
    if (!member->is_welcome) {
        xl_put8(&writer, (uint32_t)place);
        xl_put8(&writer, server->most_players);
        xl_put_text(&writer, server->name, sizeof server->name);
        if (!finish_message(stream, welcome_message, body, &writer)) {
            return;
        }
        member->is_welcome = 1;
    }
    if (member->told_settings != server->settings_version) {
        writer = xl_write_to(body, sizeof body);
        xl_put8(&writer, server->is_pvp);
        xl_put8(&writer, server->most_players);
        for (int i = 0; i < XL_RULES; i++) {
            xl_put8(&writer, (uint32_t)i);
            xl_put16(&writer, server->rules[i]);
        }
        if (!finish_message(stream, settings_message, body, &writer)) {
            return;
        }
        member->told_settings = server->settings_version;
    }
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        const xl_member *const other = &server->members[i];
        const uint8_t turn = other->is_here && i != place ? other->turn : 0;
        if (member->told_turn[i] != turn && member->told_turn[i] != 0) {
            writer = xl_write_to(body, sizeof body);
            xl_put8(&writer, (uint32_t)i);
            xl_put8(&writer, other->is_here ? XL_LEFT : other->left_because);
            if (!finish_message(stream, gone_message, body, &writer)) {
                return;
            }
            member->told_turn[i] = 0;
        }
        if (member->told_turn[i] != turn) {
            writer = xl_write_to(body, sizeof body);
            xl_put8(&writer, (uint32_t)i);
            xl_put_text(&writer, other->name, sizeof other->name);
            xl_put_text(&writer, other->menu, sizeof other->menu);
            if (!finish_message(stream, player_message, body, &writer)) {
                return;
            }
            member->told_turn[i] = turn;
            member->told_look[i] = 0;
            member->told_state[i] = 0;
            member->told_level[i] = XL_GUEST;
        }
        if (other->is_here && (turn != 0 || i == place) && member->told_level[i] != other->level) {
            writer = xl_write_to(body, sizeof body);
            xl_put8(&writer, (uint32_t)i);
            xl_put8(&writer, other->level);
            if (!finish_message(stream, level_message, body, &writer)) {
                return;
            }
            member->told_level[i] = other->level;
        }
        if (turn != 0 && member->told_look[i] != other->look_version) {
            writer = xl_write_to(body, sizeof body);
            xl_put8(&writer, (uint32_t)i);
            xl_put8(&writer, other->look_version);
            put_look(&writer, &other->look);
            if (!finish_message(stream, look_message, body, &writer)) {
                return;
            }
            member->told_look[i] = other->look_version;
        }
    }
    if (member->told_leader != server->leader) {
        writer = xl_write_to(body, sizeof body);
        xl_put8(&writer, server->leader);
        if (!finish_message(stream, leader_message, body, &writer)) {
            return;
        }
        member->told_leader = server->leader;
    }
    if (server->has_world && member->told_world != server->world_version) {
        if (server->leader != place) {
            writer = xl_write_to(body, sizeof body);
            xl_put32(&writer, server->world.time);
            xl_put32(&writer, server->world.weather);
            if (!finish_message(stream, world_message, body, &writer)) {
                return;
            }
        }
        member->told_world = server->world_version;
    }
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        const xl_shared_vehicle *const vehicle = &server->vehicles[i];
        const int is_same = member->told_vehicle[i] == vehicle->id;
        if (member->told_vehicle[i] != XL_NO_VEHICLE && !is_same) {
            writer = xl_write_to(body, sizeof body);
            xl_put16(&writer, member->told_vehicle[i]);
            if (!finish_message(stream, vehicle_gone_message, body, &writer)) {
                return;
            }
            member->told_vehicle[i] = XL_NO_VEHICLE;
        }
        if (vehicle->id == XL_NO_VEHICLE) {
            continue;
        }
        if (member->told_vehicle[i] == XL_NO_VEHICLE || member->told_build[i] != vehicle->build_version) {
            writer = xl_write_to(body, sizeof body);
            xl_put16(&writer, vehicle->id);
            xl_put8(&writer, vehicle->owner);
            xl_put8(&writer, vehicle->build_version);
            put_build(&writer, &vehicle->build);
            if (!finish_message(stream, vehicle_message, body, &writer)) {
                return;
            }
            member->told_move[i] = is_same ? member->told_move[i] : 0;
        } else if (member->told_owner[i] != vehicle->owner) {
            writer = xl_write_to(body, sizeof body);
            xl_put16(&writer, vehicle->id);
            xl_put8(&writer, vehicle->owner);
            if (!finish_message(stream, owner_message, body, &writer)) {
                return;
            }
        }
        member->told_vehicle[i] = vehicle->id;
        member->told_build[i] = vehicle->build_version;
        member->told_owner[i] = vehicle->owner;
    }
}

/* Somebody far away is not worth 30 packets a second, and nobody is when there are many. */
static uint64_t pause_for(const xl_server *server, const xl_member *member, const xl_vector *place) {
    const uint64_t shortest = server->is_crowded ? 45 : 0;
    if (!member->has_state) {
        return 200;
    }
    const float square = distance_squared(&member->state.position, place);
    return square < 350.0F * 350.0F     ? shortest
           : square < 900.0F * 900.0F   ? 100
           : square < 2500.0F * 2500.0F ? 250
                                        : 500;
}

static void add_record(xl_server *server, xl_member *member, packet *out, int type, const uint8_t *body,
                       const xl_writer *writer, uint64_t now) {
    const size_t size = (size_t)(writer->at - body);
    if (!put_record(out, type, body, size)) {
        send_packet(&member->channel, out, &member->address, server->send, server->context, now);
        put_record(out, type, body, size);
    }
}

static void update_member(xl_server *server, int place, uint64_t now) {
    enum { pings_every = 2000 };
    xl_member *const member = &server->members[place];
    packet out;
    uint8_t body[3 * XL_MOST_PLAYERS];
    pump_member(server, place);
    start_packet(&out);
    put_common(&member->channel, &out, now);
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        const xl_member *const other = &server->members[i];
        if (i == place || !other->is_here || !other->has_state || member->told_turn[i] != other->turn ||
            member->told_state[i] == other->state_number ||
            now - member->told_state_at[i] < pause_for(server, member, &other->state.position)) {
            continue;
        }
        xl_writer writer = xl_write_to(body, sizeof body);
        xl_put8(&writer, (uint32_t)i);
        xl_put32(&writer, other->state_time);
        put_player_state(&writer, &other->state);
        add_record(server, member, &out, player_record, body, &writer, now);
        member->told_state[i] = other->state_number;
        member->told_state_at[i] = now;
    }
    for (int i = 0; i < XL_MOST_VEHICLES; i++) {
        const xl_shared_vehicle *const vehicle = &server->vehicles[i];
        if (vehicle->id == XL_NO_VEHICLE || !vehicle->has_state || vehicle->owner == place ||
            member->told_vehicle[i] != vehicle->id || member->told_move[i] == vehicle->state_number ||
            now - member->told_move_at[i] < pause_for(server, member, &vehicle->state.position)) {
            continue;
        }
        xl_writer writer = xl_write_to(body, sizeof body);
        xl_put16(&writer, vehicle->id);
        xl_put32(&writer, vehicle->state_time);
        put_vehicle_state(&writer, &vehicle->state);
        add_record(server, member, &out, vehicle_record, body, &writer, now);
        member->told_move[i] = vehicle->state_number;
        member->told_move_at[i] = now;
    }
    if (now - member->pings_at >= pings_every) {
        xl_writer writer = xl_write_to(body, sizeof body);
        for (int i = 0; i < XL_MOST_PLAYERS; i++) {
            const uint32_t ping = server->members[i].channel.ping;
            if (server->members[i].is_here) {
                xl_put8(&writer, (uint32_t)i);
                xl_put16(&writer, ping < 9999 ? ping : 9999);
            }
        }
        add_record(server, member, &out, pings_record, body, &writer, now);
        member->pings_at = now;
    }
    if (out.has_records || now - member->channel.sent_at >= quiet_at_most) {
        send_packet(&member->channel, &out, &member->address, server->send, server->context, now);
    }
}

/* The sky of a host that has the time itself: mostly fine, and it rains now and then. */
static uint32_t weather_now(const xl_server *server) {
    static const uint8_t turns[] = {1, 2, 3, 2, 1, 4, 9, 10, 4, 3, 1, 2, 6, 3, 1, 12, 10, 8, 3, 2};
    const uint16_t wanted = server->rules[XL_RULE_WEATHER];
    return xl_weather(wanted != 0 ? wanted : turns[server->weather_turn % sizeof turns]);
}

static void run_world(xl_server *server, uint64_t now) {
    enum { weather_every = 12 * 60 * 1000 };
    const double day = 86400.0;
    const uint64_t passed = server->updated_at == 0 || now - server->updated_at > 60000 ? 0 : now - server->updated_at;
    if (!has_own_time(server)) {
        return;
    }
    if (server->rules[XL_RULE_TIME] == 1) {
        server->clock += (double)passed * day / ((double)server->rules[XL_RULE_DAY] * 60000.0);
        server->clock = server->clock >= day ? server->clock - day : server->clock;
    }
    if (server->weather_at == 0 || now - server->weather_at >= weather_every) {
        server->weather_turn += server->weather_at == 0 ? 0 : 1;
        server->weather_at = now;
    }
    const uint32_t weather = weather_now(server);
    if (server->world_at == 0 || now - server->world_at >= world_every || weather != server->world.weather) {
        server->world_at = now;
        server->world.time = (uint32_t)server->clock;
        server->world.weather = weather;
        server->has_world = 1;
        server->world_version = (uint8_t)(server->world_version == 255 ? 1 : server->world_version + 1);
    }
}

void xl_server_update(xl_server *server, uint64_t now) {
    if (!server->is_running || now - server->updated_at < (server->is_crowded ? send_every : forward_every)) {
        return;
    }
    run_world(server, now);
    server->updated_at = now;
    server->is_crowded = xl_server_players(server) >= crowd;
    for (int i = 0; i < XL_MOST_PLAYERS; i++) {
        xl_member *const member = &server->members[i];
        if (!member->is_here) {
            continue;
        }
        if (now - member->channel.heard_at >= lost_after) {
            remove_member(server, i, XL_LOST);
            continue;
        }
        if (now - member->budget_at >= 1000) {
            member->packets_left = most_packets;
            member->messages_left += most_messages;
            member->messages_left = member->messages_left < most_messages ? member->messages_left : most_messages;
            member->voices_left = most_voices;
            member->budget_at = now;
        }
        update_member(server, i, now);
    }
}

void xl_server_stop(xl_server *server) {
    for (int i = 0; server->is_running && i < XL_MOST_PLAYERS; i++) {
        xl_member *const member = &server->members[i];
        if (member->is_here) {
            send_bye(&member->channel, &member->address, server->send, server->context, server->updated_at, XL_CLOSED);
            member->is_here = 0;
        }
    }
    server->is_running = 0;
}

static void settings_changed(xl_server *server) {
    server->settings_version = (uint8_t)(server->settings_version == 255 ? 1 : server->settings_version + 1);
}

void xl_server_set_pvp(xl_server *server, int is_on) {
    server->is_pvp = is_on != 0;
    settings_changed(server);
}

void xl_server_set_rule(xl_server *server, int rule, uint32_t value) {
    const xl_rule_info *const about = xl_rule_about(rule);
    if (rule < 0 || rule >= XL_RULES) {
        return;
    }
    const uint32_t within = value < about->least ? about->least : value > about->most ? about->most : value;
    const int is_same = server->rules[rule] == within;
    server->rules[rule] = (uint16_t)within;
    if (rule == XL_RULE_CLOCK) { /* also the same again, as the time has gone on since */
        set_clock(server);
        server->world_at = 0;
    }
    if (is_same) {
        return;
    }
    settings_changed(server);
    if (rule == XL_RULE_TIME) {
        server->world_at = 0;
        choose_leader(server);
    }
}

void xl_server_set_admin_password(xl_server *server, const char *password) {
    char plain[XL_PASSWORD];
    copy_text(plain, password, sizeof plain);
    server->has_admin_password = plain[0] != '\0';
    hash_password(plain, server->admin_hash);
}

void xl_server_set_level(xl_server *server, uint8_t player, xl_level level) {
    if (player < XL_MOST_PLAYERS && server->members[player].is_here) {
        server->members[player].level = (uint8_t)level;
    }
}

void xl_server_command(xl_server *server, xl_command command, uint8_t player, uint32_t number, const char *text) {
    take_command(server, -1, (int)command, player, number, text ? text : "", server->updated_at);
}

void xl_server_kick(xl_server *server, uint8_t player) {
    if (player < XL_MOST_PLAYERS && server->members[player].is_here) {
        xl_member *const member = &server->members[player];
        send_bye(&member->channel, &member->address, server->send, server->context, server->updated_at, XL_KICKED);
        remove_member(server, player, XL_KICKED);
    }
}

void xl_server_say(xl_server *server, const char *text) {
    uint8_t body[1 + XL_TEXT];
    char plain[XL_TEXT];
    xl_writer writer = xl_write_to(body, sizeof body);
    copy_text(plain, text, sizeof plain);
    xl_put8(&writer, XL_NOBODY);
    xl_put_text(&writer, plain, sizeof plain);
    tell_all(server, -1, chat_message, body, &writer);
}
