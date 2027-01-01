/* XyraLink: what a host and its admins can set for everybody. The host tells them to all players, and the menus do what
 * they say. MIT license, see LICENSE. */
#ifndef XL_RULES_H
#define XL_RULES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XL_EVERYBODY 1000 /* for how far voices and messages go */

/* The numbers stay the same forever. */
typedef enum xl_rule {
    XL_RULE_DAMAGE,  /* between players, in percent */
    XL_RULE_VOICE,   /* how far voices go, in metres. 0 for none */
    XL_RULE_RADIO,   /* whether voices can go over radio channels too */
    XL_RULE_CHAT,    /* how far messages go, in metres. 0 for none */
    XL_RULE_NAMES,   /* above heads. 0: as everybody likes, 1: only near, 2: none */
    XL_RULE_MARKS,   /* players on the map. 0: as everybody likes, 1: none */
    XL_RULE_POLICE,  /* 0: as in the game, 1: none */
    XL_RULE_GUNS,    /* 0: allowed, 1: not */
    XL_RULE_STREETS, /* 0: as everybody likes, 1: empty, 2: a few, 3: as usual */
    XL_RULE_TIME,    /* 0: as for the player who came first, 1: runs on the host, 2: stands still */
    XL_RULE_CLOCK, /* the time, in minutes since midnight. Counts when it is set, and only when the host has the time */
    XL_RULE_DAY,   /* how long a day is, in real minutes */
    XL_RULE_WEATHER, /* 0: changes by itself, or one of xl_weather. Only when the host has the time */
    XL_RULE_LIMIT,   /* for cars, in km/h. 0 for none */
    XL_RULE_JUMP,    /* how high everybody jumps, in metres. 0: as usual */
    XL_RULE_RUN,     /* how many times as fast everybody runs */
    XL_RULE_CARS,    /* 0: as usual, 1: fast, 2: very fast */
    XL_RULE_AMMO,    /* 0: as usual, 1: never runs out */
    XL_RULE_DEATH,   /* 0: as usual, 1: nobody can die */
    XL_RULE_SPEED,   /* of the game, in percent */
    XL_RULES,
} xl_rule;

typedef struct xl_rule_info {
    const char *key; /* in files and commands */
    uint16_t least;
    uint16_t most;
    uint16_t normal;
    const char *const *words; /* for the values from 0 on, or 0 when it is a number */
} xl_rule_info;

/* The key is empty for a rule that does not exist. */
const xl_rule_info *xl_rule_about(int rule);

/* Returns -1 when there is none with this key. */
int xl_rule_named(const char *key);

/* Reads a word of this rule, a number, or a time like 21:30. Returns 0 when it is none of them, or out of range. */
int xl_read_rule(int rule, const char *text, uint16_t *value);

/* `out` needs 16 letters. */
void xl_write_rule(int rule, uint16_t value, char *out);

/* The hashes that the game has for its weathers, for the values of XL_RULE_WEATHER from 1 on. 0 for any other. */
uint32_t xl_weather(int number);

#define XL_WEATHERS 14

#ifdef __cplusplus
}
#endif

#endif
