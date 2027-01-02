/*
 * XyraLink: play GTA VI with others over your own network, from any mod menu.
 *
 * This is the whole interface. The library has no memory of its own, opens no sockets and knows nothing about the game:
 * it turns what you tell it about your player and vehicles into packets, and packets into where everybody else is.
 * xl_socket.h has ready-made sockets. docs/PROTOCOL.md has every byte, for a menu that wants to do it by itself.
 *
 * Everything is in metres, seconds and radians unless it says otherwise. Places are those of the world: x to the east,
 * y to the north, z up. A heading of 0 is north, and it grows to the west, as in the game.
 *
 * MIT license, see LICENSE.
 */
#ifndef XYRALINK_H
#define XYRALINK_H

#include <stddef.h>
#include <stdint.h>

#include "xl_crypto.h"
#include "xl_rules.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XL_VERSION 1
#define XL_PORT 38600
#define XL_MOST_PLAYERS 32
#define XL_MOST_VEHICLES 64
#define XL_OWN_VEHICLES 8 /* that one player may have */
#define XL_GUESSERS 32    /* addresses with wrong passwords that a host remembers */
#define XL_NAME 24        /* with the zero at its end */
#define XL_PASSWORD 32    /* with the zero at its end */
#define XL_TEXT 128       /* with the zero at its end */
#define XL_PLATE 9        /* with the zero at its end */
#define XL_LOOK 200       /* numbers for what somebody wears */
#define XL_PARTS 320      /* numbers for what a vehicle has on it */
#define XL_CUSTOM 256     /* bytes in a message of your own */
#define XL_VOICE 240      /* the most bytes in one piece of a voice. xl_voice.h makes them */
#define XL_TALKERS 6      /* voices that one player gets at the same time */
#define XL_BANS 64        /* addresses that a host keeps out */
#define XL_PACKET 1200    /* the largest packet */

#define XL_NOBODY 0xff
#define XL_NO_VEHICLE 0
#define XL_DRIVER (-1)

typedef struct xl_address {
    uint8_t ip[4]; /* 192.168.0.5 is {192, 168, 0, 5} */
    uint16_t port;
} xl_address;

/* Gives a packet to the network. */
typedef void (*xl_send)(void *context, const xl_address *to, const uint8_t *bytes, size_t size);

/* --- What goes around --- */

typedef struct xl_vector {
    float x, y, z;
} xl_vector;

typedef struct xl_rotation {
    float x, y, z, w;
} xl_rotation;

/* What a player does. */
enum {
    XL_DEAD = 1 << 0,
    XL_AIMING = 1 << 1,
    XL_SHOOTING = 1 << 2,
    XL_CROUCHING = 1 << 3,
    XL_SWIMMING = 1 << 4,
    XL_FALLING = 1 << 5, /* or thrown around, without control over the body */
    XL_CLIMBING = 1 << 6,
    XL_RELOADING = 1 << 7,
    XL_PARACHUTE = 1 << 8,
    XL_SPRINTING = 1 << 9,
    XL_PAUSED = 1 << 10, /* looks at a menu, or the game does not run */
    XL_HIDDEN = 1 << 11, /* not to be shown */
};

typedef struct xl_player_state {
    xl_vector position; /* of the middle of the body, as the game gives it */
    xl_vector velocity;
    xl_vector aim; /* the point that they aim at, while XL_AIMING or XL_SHOOTING */
    float heading;
    uint32_t weapon; /* the hash of what is in their hands, or 0 */
    uint16_t flags;
    uint16_t vehicle; /* or XL_NO_VEHICLE */
    int8_t seat;      /* XL_DRIVER, or from 0 on */
    uint8_t health;   /* in percent */
    uint8_t armour;   /* in percent */
    uint8_t shots;    /* goes up with every shot, and starts again after 255 */
    uint8_t jumps;    /* the same for jumps */
    uint8_t hits;     /* the same for punches and the like */
} xl_player_state;

enum {
    XL_ENGINE = 1 << 0,
    XL_LIGHTS = 1 << 1,
    XL_HIGH_BEAMS = 1 << 2,
    XL_SIREN = 1 << 3,
    XL_SIREN_SOUND = 1 << 4,
    XL_HORN = 1 << 5,
    XL_BRAKE = 1 << 6,
    XL_HANDBRAKE = 1 << 7,
    XL_LEFT_BLINKER = 1 << 8,
    XL_RIGHT_BLINKER = 1 << 9,
    XL_WRECKED = 1 << 10,
    XL_ROOF_OPEN = 1 << 11,
};

typedef struct xl_vehicle_state {
    xl_vector position;
    xl_rotation rotation;
    xl_vector velocity;
    xl_vector spin; /* around the axes of the world, radians per second */
    float steering; /* -1 to 1 */
    float throttle; /* -1 to 1 */
    uint16_t flags;
    uint8_t health; /* in percent */
} xl_vehicle_state;

/* What somebody looks like. The numbers are those of the game, such as the hashes of the clothes. */
typedef struct xl_look {
    uint64_t model;
    uint16_t count;
    uint32_t numbers[XL_LOOK];
} xl_look;

/* What a vehicle looks like. */
typedef struct xl_build {
    uint64_t model;
    char plate[XL_PLATE];
    uint16_t count;
    uint32_t parts[XL_PARTS];
} xl_build;

typedef struct xl_world {
    uint32_t time;    /* in seconds since midnight, in the game */
    uint32_t weather; /* the hash of its name, or 0 */
} xl_world;

typedef struct xl_animation {
    uint32_t file; /* 0 to stop */
    uint32_t clip;
    uint8_t is_loop;
} xl_animation;

/* --- Joining --- */

typedef enum xl_status { XL_OFFLINE, XL_JOINING, XL_JOINED } xl_status;

typedef enum xl_reason {
    XL_NO_REASON,
    XL_LEFT,
    XL_NO_ANSWER,
    XL_LOST,
    XL_FULL,
    XL_WRONG_PASSWORD,
    XL_OTHER_VERSION,
    XL_KICKED,
    XL_CLOSED,
} xl_reason;

/* A game that somebody plays nearby. */
typedef struct xl_game {
    xl_address address;
    char name[XL_NAME];
    uint8_t players;
    uint8_t most_players;
    uint8_t has_password;
    uint8_t version; /* of the protocol */
} xl_game;

/* Asks every computer in the network, when it is sent to 255.255.255.255. Returns its size. */
size_t xl_find(uint8_t packet[XL_PACKET], uint32_t token);

/* Returns 1 when the packet is an answer to xl_find with this token. */
int xl_found(const xl_address *from, const uint8_t *packet, size_t size, uint32_t token, xl_game *game);

/* --- What happens --- */

typedef enum xl_event_kind {
    XL_EVENT_JOINED = 1, /* player, text: their name */
    XL_EVENT_LEFT,       /* player, text: their name, number: an xl_reason */
    XL_EVENT_CHAT,       /* player, or XL_NOBODY for the host itself; text */
    XL_EVENT_HIT,        /* player hit you; number: damage in percent of full health, other: the weapon */
    XL_EVENT_ANIMATION,  /* player; animation */
    XL_EVENT_CUSTOM,     /* player; number: the kind, bytes, size */
    XL_EVENT_WORLD,      /* the leader changed the time or weather; see xl_client.world */
    XL_EVENT_VOICE,      /* player; other: an xl_way, number: goes up by one with each piece; bytes, size */
    XL_EVENT_ORDER,      /* an admin wants something from you. player: that admin, or XL_NOBODY for the host itself;
                            number: an xl_order, other: its number; place, text */
    XL_EVENT_COMMAND,    /* only for the host: what an admin did. player; number: an xl_command, other: their number;
                            text: to whom */
} xl_event_kind;

/* How a voice comes. */
typedef enum xl_way { XL_NEAR, XL_RADIO } xl_way;

/* Who may change what. */
typedef enum xl_level {
    XL_GUEST,
    XL_ADMIN, /* knows the password for admins, or was made one by the owner */
    XL_OWNER, /* plays on the computer that hosts */
} xl_level;

/* What admins can do. The numbers stay the same forever. */
typedef enum xl_command {
    XL_COMMAND_LOGIN = 1, /* text: the password for admins. Anybody can try */
    XL_COMMAND_RULE,      /* player: an xl_rule, number: its value */
    XL_COMMAND_PVP,       /* number: 1 when players can hurt each other */
    XL_COMMAND_KICK,      /* player */
    XL_COMMAND_BAN,       /* player. They stay out until the host ends, or forgives them */
    XL_COMMAND_SILENCE,   /* player, number: 1 to take away their voice and messages */
    XL_COMMAND_BRING,     /* player, or XL_NOBODY for all: they come to you */
    XL_COMMAND_FREEZE,    /* player, or XL_NOBODY for all; number: 1 to hold them where they are */
    XL_COMMAND_HEAL,      /* player, or XL_NOBODY for all */
    XL_COMMAND_ANNOUNCE,  /* text: large on the screen of everybody */
    XL_COMMAND_ADMIN,     /* player, number: 1 to make them an admin. Only for the owner */
    XL_COMMAND_FORGIVE,   /* lets everybody back in who was banned */
} xl_command;

/* What a menu does for an admin. The numbers stay the same forever. */
typedef enum xl_order {
    XL_ORDER_GO = 1, /* to `place` */
    XL_ORDER_FREEZE, /* other: 1 to stay, 0 to be free again */
    XL_ORDER_HEAL,
    XL_ORDER_ANNOUNCE, /* shows `text` */
} xl_order;

typedef struct xl_event {
    xl_event_kind kind;
    uint8_t player;
    uint16_t size;
    uint32_t number;
    uint32_t other;
    xl_animation animation;
    xl_vector place;
    char text[XL_TEXT];
    uint8_t bytes[XL_CUSTOM];
} xl_event;

typedef void (*xl_on_event)(void *context, const xl_event *event);

/* --- Inside --- */

#define XL_STREAM 8192  /* bytes on their way to one player */
#define XL_MESSAGE 1600 /* the largest message that must arrive */
#define XL_HISTORY 24   /* states that are kept of each player and vehicle */

/* Messages that must arrive, one after the other. */
typedef struct xl_stream {
    uint32_t sent_from; /* the first byte that has not been confirmed */
    uint32_t sent_to;   /* after the last byte that was sent */
    uint32_t end;       /* after the last byte in the ring */
    uint32_t received;  /* bytes of the other side */
    uint32_t message_size;
    uint64_t sent_at;
    uint8_t has_news; /* something to confirm */
    uint8_t out[XL_STREAM];
    uint8_t message[XL_MESSAGE];
} xl_stream;

/* An encrypted way between two. */
typedef struct xl_channel {
    uint8_t send_key[XL_KEY];
    uint8_t receive_key[XL_KEY];
    uint64_t next_number;
    uint64_t newest; /* the highest number that came in */
    uint64_t seen;   /* one bit for each of the 64 before it */
    uint64_t heard_at;
    uint64_t sent_at;
    uint64_t pinged_at;
    uint32_t ping; /* in milliseconds, there and back */
    uint32_t echo; /* the time in the last ping of the other side */
    uint8_t has_echo;
    xl_stream stream;
} xl_channel;

typedef struct xl_moment {
    uint32_t time; /* in milliseconds, of the one who sent it */
    union {
        xl_player_state player;
        xl_vehicle_state vehicle;
    } state;
} xl_moment;

/* What came in about one player or vehicle. It is shown a little late, so that it can be smooth. */
typedef struct xl_track {
    int32_t count;
    int32_t newest; /* its place in `moments` */
    double ahead;   /* our clock minus theirs, by the fastest packets */
    double late;    /* how much later than the fastest the others are */
    double gap;     /* between two of them */
    double delay;   /* how much later than they were sent they are shown */
    double origin;  /* the time of the newest one, which does not start again at 0 */
    double way;     /* how long they take to get here, in milliseconds */
    xl_vector slip; /* what was shown minus what is known, which melts away */
    xl_vector slip_turn;
    uint64_t slipped_at;
    xl_moment moments[XL_HISTORY];
} xl_track;

/* --- The one who plays --- */

typedef struct xl_player {
    uint8_t is_here;
    uint8_t has_state;
    uint8_t look_version; /* goes up with every change of the look */
    uint8_t level;        /* an xl_level */
    uint16_t ping;
    char name[XL_NAME];
    char menu[XL_NAME]; /* the menu that they use */
    xl_look look;
    xl_track track;
} xl_player;

typedef struct xl_vehicle {
    uint8_t is_here;
    uint8_t has_state;
    uint8_t owner;
    uint8_t build_version;
    uint16_t id;
    xl_build build;
    xl_track track;
} xl_vehicle;

typedef struct xl_client {
    xl_status status;
    xl_reason reason; /* why it is over, while XL_OFFLINE */
    uint8_t me;
    uint8_t leader; /* the player whose time and weather count */
    uint8_t is_pvp;
    uint8_t most_players;
    uint8_t level;          /* your own xl_level */
    uint32_t rules_version; /* goes up with every change of the rules or of is_pvp */
    uint16_t rules[XL_RULES];
    char server_name[XL_NAME];
    xl_player players[XL_MOST_PLAYERS];
    xl_vehicle vehicles[XL_MOST_VEHICLES];
    xl_world world;
    uint8_t has_world;
    uint8_t cannot_lead; /* set it right after xl_client_join for one without a game of its own */

    /* Not for you. */
    xl_address server;
    xl_send send;
    xl_on_event on_event;
    void *context;
    uint64_t started_at;
    uint64_t asked_at;
    uint64_t stated_at;
    uint8_t secret[XL_KEY];
    uint8_t open_key[XL_KEY];
    uint8_t cookie[24];
    uint8_t has_cookie;
    uint8_t cookie_tries; /* how often it was shown to the host */
    char name[XL_NAME];
    char password[XL_PASSWORD];
    char menu[XL_NAME];
    xl_channel channel;
    xl_player_state state;
    uint32_t state_time;
    uint8_t has_news; /* a state that has not been sent */
    xl_player_state told; /* the last one that was */
    uint64_t told_at;
    uint8_t repeats; /* how often it went out again without a change */
    xl_look look;
    uint8_t has_look;
    uint8_t is_look_told;
    uint8_t next_vehicle;
    struct {
        uint16_t id; /* 0 when unused */
        uint8_t is_told;
        uint8_t is_leaving;
        uint8_t has_news;
        xl_build build;
        xl_vehicle_state state;
        uint32_t state_time;
        xl_vehicle_state told;
        uint64_t told_at;
        uint8_t repeats;
    } own[XL_OWN_VEHICLES];
    uint64_t built_at; /* when the last build was sent */
    uint8_t hears;     /* voices */
    uint8_t channel_of_radio;
    uint8_t is_hearing_told;
    uint64_t hearing_told_at;
    uint16_t voice_count;
    uint64_t updated_at;
} xl_client;

/* `random` must be random bytes, never used before. `menu` is the name of your menu. Times are in milliseconds, of any
 * clock that only goes forward. */
void xl_client_join(xl_client *client, const xl_address *server, const char *name, const char *password,
                    const char *menu, const uint8_t random[32], xl_send send, xl_on_event on_event, void *context,
                    uint64_t now);

/* Every packet that comes in from anywhere. */
void xl_client_receive(xl_client *client, const xl_address *from, uint8_t *packet, size_t size, uint64_t now);

/* About a hundred times a second. Sends what has to be sent. */
void xl_client_update(xl_client *client, uint64_t now);

void xl_client_leave(xl_client *client);

/* What your own player does. `time` tells when it was so, in milliseconds of any clock, as long as it is always the
 * same one. As often as you like: it is sent about 30 times a second. */
void xl_client_set_state(xl_client *client, const xl_player_state *state, uint32_t time);
void xl_client_set_look(xl_client *client, const xl_look *look);

/* A vehicle that the others should see. You move it until somebody else drives it. Returns its id, or XL_NO_VEHICLE
 * when there are too many. */
uint16_t xl_client_add_vehicle(xl_client *client, const xl_build *build);
void xl_client_set_build(xl_client *client, uint16_t vehicle, const xl_build *build);
void xl_client_set_vehicle(xl_client *client, uint16_t vehicle, const xl_vehicle_state *state, uint32_t time);
void xl_client_remove_vehicle(xl_client *client, uint16_t vehicle);

/* True while you are the one who moves it. */
int xl_client_owns(const xl_client *client, uint16_t vehicle);
const xl_vehicle *xl_client_vehicle(const xl_client *client, uint16_t vehicle);

/* These return 0 when there is no room at the moment. */
int xl_client_chat(xl_client *client, const char *text);
int xl_client_hit(xl_client *client, uint8_t player, uint32_t percent, uint32_t weapon);
int xl_client_animate(xl_client *client, const xl_animation *animation);
/* For one player, or XL_NOBODY for all. Pick any number for the kind, such as the hash of your menu's name. */
int xl_client_custom(xl_client *client, uint8_t player, uint32_t kind, const void *bytes, size_t size);
/* Only the leader's counts. */
int xl_client_set_world(xl_client *client, const xl_world *world);
/* See xl_command for what it needs. The host ignores what you may not do. */
int xl_client_command(xl_client *client, xl_command command, uint8_t player, uint32_t number, const char *text);

/* Whether you want to hear the others. `radio` is your channel from 1 on, or 0 for none. It stays like that. */
void xl_client_listen(xl_client *client, int is_on, uint8_t radio);
/* One piece of your voice, which goes out at once. The host gives it to those who listen and are near enough, or are on
 * the same radio channel. */
void xl_client_talk(xl_client *client, xl_way way, const void *bytes, size_t size);

/* Where somebody is now, between what came in. Return 0 when nothing is known. */
int xl_player_now(const xl_client *client, uint8_t player, uint64_t now, xl_player_state *out);
int xl_vehicle_now(const xl_client *client, const xl_vehicle *vehicle, uint64_t now, xl_vehicle_state *out);

/* --- The one who hosts --- */

typedef struct xl_member {
    uint8_t is_here;
    uint8_t has_state;
    uint8_t look_version; /* 0 before the first one */
    uint8_t cannot_lead;
    uint8_t turn;         /* from 1 on, another one for each who gets this place */
    uint8_t left_because; /* of the last one in this place */
    uint8_t knows_orders; /* their menu does what admins want */
    uint8_t level;
    uint8_t is_silent;
    uint8_t hears; /* voices */
    uint8_t radio; /* their channel, or 0 */
    uint64_t hears_at;
    struct {
        uint8_t player;
        uint64_t at;       /* when the last piece went to them */
    } talkers[XL_TALKERS]; /* whom they hear at the moment */
    int32_t voices_left;   /* pieces that one may send in a second */
    xl_address address;
    uint8_t open_key[XL_KEY];
    char name[XL_NAME];
    char menu[XL_NAME];
    xl_look look;
    xl_player_state state;
    uint32_t state_time;
    uint32_t state_number; /* goes up with every state */
    uint32_t number;       /* who came first has the lowest */
    uint64_t budget_at;
    uint64_t pings_at;
    int32_t packets_left; /* of what one may send in a second */
    int32_t messages_left;
    xl_channel channel;
    /* What this one has been told about the others. */
    uint8_t told_turn[XL_MOST_PLAYERS];
    uint8_t told_look[XL_MOST_PLAYERS];
    uint32_t told_state[XL_MOST_PLAYERS];
    uint64_t told_state_at[XL_MOST_PLAYERS];
    uint16_t told_vehicle[XL_MOST_VEHICLES]; /* the id, or 0 */
    uint8_t told_build[XL_MOST_VEHICLES];
    uint8_t told_owner[XL_MOST_VEHICLES];
    uint32_t told_move[XL_MOST_VEHICLES];
    uint64_t told_move_at[XL_MOST_VEHICLES];
    uint8_t told_level[XL_MOST_PLAYERS];
    uint8_t told_leader;
    uint8_t told_settings;
    uint8_t told_world;
    uint8_t is_welcome; /* was told who they are */
} xl_member;

typedef struct xl_shared_vehicle {
    uint16_t id; /* 0 when unused */
    uint8_t owner;
    uint8_t build_version;
    uint8_t has_state;
    xl_build build;
    xl_vehicle_state state;
    uint32_t state_time;
    uint32_t state_number;
} xl_shared_vehicle;

typedef struct xl_server {
    uint8_t is_running;
    char name[XL_NAME];
    uint8_t has_password;
    uint8_t most_players;
    uint8_t is_pvp;
    uint8_t leader;
    uint8_t settings_version;
    uint8_t world_version;
    uint8_t has_world;
    uint8_t is_crowded;
    uint8_t has_admin_password;
    uint16_t rules[XL_RULES];
    uint8_t bans[XL_BANS][4];
    int32_t ban_count;
    xl_world world;
    double clock;          /* in seconds since midnight, when the host has the time */
    uint64_t world_at;     /* when it was told the last time */
    uint64_t weather_at;   /* when it changes by itself */
    uint32_t weather_turn; /* goes up with every change */
    xl_send send;
    void *context;
    void (*on_event)(void *context, const xl_event *event); /* may be 0; joined, left, chat and command, for a log */
    uint64_t updated_at;
    uint8_t secret[XL_KEY];
    uint8_t open_key[XL_KEY];
    uint8_t cookie_key[XL_KEY];
    uint8_t password_hash[XL_HASH];
    uint8_t admin_hash[XL_HASH];
    uint32_t cookie_count;
    uint8_t used_cookies[64][8];
    uint32_t next_used;
    struct {
        uint8_t ip[4];
        uint32_t count;
        uint64_t at;         /* the last time */
    } guessers[XL_GUESSERS]; /* who sent a wrong password */
    uint32_t next_number;
    xl_member members[XL_MOST_PLAYERS];
    xl_shared_vehicle vehicles[XL_MOST_VEHICLES];
} xl_server;

/* `password` may be empty. `random` must be random bytes, never used before. */
void xl_server_start(xl_server *server, const char *name, const char *password, int most_players, int is_pvp,
                     const uint8_t random[64], xl_send send, void *context);
void xl_server_receive(xl_server *server, const xl_address *from, uint8_t *packet, size_t size, uint64_t now);
/* About a hundred times a second. */
void xl_server_update(xl_server *server, uint64_t now);
/* Tells everybody that it is over. */
void xl_server_stop(xl_server *server);

int xl_server_players(const xl_server *server);
void xl_server_set_pvp(xl_server *server, int is_on);
void xl_server_kick(xl_server *server, uint8_t player);
/* A chat line from the host itself. */
void xl_server_say(xl_server *server, const char *text);

/* What is out of range becomes the nearest that is not. */
void xl_server_set_rule(xl_server *server, int rule, uint32_t value);
/* Empty for none. Then only the owner makes admins. */
void xl_server_set_admin_password(xl_server *server, const char *password);
void xl_server_set_level(xl_server *server, uint8_t player, xl_level level);
/* The same as an admin would do, for the host itself. Bringing needs somebody who plays, so that does nothing. */
void xl_server_command(xl_server *server, xl_command command, uint8_t player, uint32_t number, const char *text);
/* Also for an address that is not here. */
void xl_server_ban_address(xl_server *server, const uint8_t ip[4]);

const char *xl_reason_text(xl_reason reason);

/* Reads "192.168.0.5" or "192.168.0.5:38600". Returns 0 when it is neither. */
int xl_read_address(const char *text, xl_address *out);
/* `out` needs 22 letters. */
void xl_write_address(const xl_address *address, char *out);

#ifdef __cplusplus
}
#endif

#endif
