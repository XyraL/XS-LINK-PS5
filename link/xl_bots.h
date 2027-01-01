/* Practice players for XyraLink: they join the game of a host in the same program and do what the first real player did
 * some seconds ago. So a menu can be tried with many players and one console. MIT license, see LICENSE. */
#ifndef XL_BOTS_H
#define XL_BOTS_H

#include "xyralink.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XL_MOST_BOTS 16
#define XL_RECORD 1200 /* states of the player who is followed: one minute */

typedef struct xl_recorded {
    uint32_t time; /* of the one who sent it */
    uint8_t is_driving;
    xl_player_state player;
    xl_vehicle_state vehicle;
} xl_recorded;

struct xl_bots;

typedef struct xl_bot {
    struct xl_bots *all;
    uint8_t is_here;
    uint8_t has_look;
    uint8_t is_riding;   /* in the vehicle of the one who is followed */
    uint8_t health;
    double at;           /* in the time of the record */
    uint64_t holds_since;
    uint64_t dead_until;
    uint64_t says_at;
    uint64_t parked_at;
    uint16_t vehicle;    /* of its own */
    xl_player_state state;
    xl_vehicle_state vehicle_state;
    char says[XL_TEXT];
    xl_client client;
} xl_bot;

typedef struct xl_bots {
    xl_server *server;
    char password[XL_PASSWORD];
    int count;
    int wanted;
    uint8_t followed; /* or XL_NOBODY */
    uint8_t followed_turn;
    uint32_t last_number;
    uint32_t first;
    uint32_t end;     /* both go up forever */
    uint64_t now;
    uint64_t newest_at; /* when the last state came in */
    uint64_t added_at;
    xl_recorded record[XL_RECORD];
    xl_bot bots[XL_MOST_BOTS];
} xl_bots;

/* `password` is that of the host. */
void xl_bots_start(xl_bots *bots, xl_server *server, const char *password);
/* They come and go one after the other. */
void xl_bots_set_count(xl_bots *bots, int count);
/* Right after each xl_server_update. */
void xl_bots_update(xl_bots *bots, uint64_t now);
/* To be called first by whatever sends for the host. Returns 1 when it was for one of them. */
int xl_bots_take(xl_bots *bots, const xl_address *to, const uint8_t *bytes, size_t size);
/* Whether it stands for one of them. */
int xl_bots_has(const xl_address *address);

#ifdef __cplusplus
}
#endif

#endif
