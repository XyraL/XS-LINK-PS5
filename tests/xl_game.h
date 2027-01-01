/* Players and a host in one program, with a network between them that can be as bad as we like. */
#ifndef XL_GAME_H
#define XL_GAME_H

#include "xl_test.h"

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
    int voices;
    int orders;
    int commands;
    char last[XL_TEXT];
    xl_event event;
} person;

typedef struct game {
    network net;
    xl_server *server;
    person people[XL_MOST_PLAYERS + 4];
    int count;
    void (*every_step)(struct game *game);
} game;

extern const xl_address host_address;

uint32_t dice(uint32_t sides);
void random_bytes(uint8_t *out, size_t size);
game *new_game(int count, const char *password);
void end_game(game *g);
void join(game *g, int i, const char *password);
void run(game *g, int milliseconds);
int joined_count(const game *g);
int known_to(const game *g, int i);
void sine(float angle, float *s, float *c);
xl_player_state walker(int i, uint64_t now);
void all_walk(game *g);
float away(xl_vector a, xl_vector b);
void post(network *net, const xl_address *from, const xl_address *to, const uint8_t *bytes, size_t size);
void deliver(game *g);

#endif
