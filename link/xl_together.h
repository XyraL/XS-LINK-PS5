/* XyraLink: what players do with each other, such as a job over the head or handcuffs. It goes through the custom
 * messages, so hosts need to know nothing about it, and menus without it ignore it. MIT license, see LICENSE. */
#ifndef XL_TOGETHER_H
#define XL_TOGETHER_H

#include <stdint.h>

#include "xyralink.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XL_TOGETHER 0x474c5458u /* the kind of these messages: XTLG */
#define XL_TOGETHER_SIZE 20     /* bytes, and maybe more in a newer version */
#define XL_TOGETHER_REACH 8     /* metres, from which on a player ignores what another one does to them */

/* The numbers stay the same forever. CUFF and GIVE are for admins: a menu does them to its own player only when the
 * level of the one who wants it is XL_ADMIN or higher. The host sends the levels, so nobody can make one up. */
typedef enum xl_deed {
    XL_DEED_JOB = 1,   /* number: an xl_job */
    XL_DEED_MEET = 2,  /* is_on, place: where they want to meet everybody */
    XL_DEED_HANDS = 3, /* is_on: they hold their hands up */
    XL_DEED_CUFF = 4,  /* player, is_on: whom they put in handcuffs */
    XL_DEED_GIVE = 6,  /* player, number: a weapon */
    XL_DEED_CUFFED = 7 /* is_on: whether they are in handcuffs themselves, for those who came later */
} xl_deed;

typedef enum xl_job {
    XL_JOB_NONE,
    XL_JOB_POLICE,
    XL_JOB_MEDIC,
    XL_JOB_FIREFIGHTER,
    XL_JOB_MECHANIC,
    XL_JOB_TAXI,
    XL_JOB_TRUCKER,
    XL_JOB_TOW,
    XL_JOB_REPORTER,
    XL_JOB_LAWYER,
    XL_JOB_SECURITY,
    XL_JOBS
} xl_job;

typedef struct xl_together {
    uint8_t deed;   /* an xl_deed */
    uint8_t player; /* to whom, or XL_NOBODY */
    uint8_t is_on;
    uint32_t number;
    xl_vector place;
} xl_together;

/* By hand, because menus without a C library use this file too. */
static inline void xl_together_put(uint8_t *out, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        out[i] = (uint8_t)(value >> (8 * i));
    }
}

static inline uint32_t xl_together_get(const uint8_t *in) {
    return (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
}

typedef union xl_together_bits {
    float number;
    uint32_t bits;
} xl_together_bits;

static inline void xl_write_together(const xl_together *from, uint8_t out[XL_TOGETHER_SIZE]) {
    const float place[3] = {from->place.x, from->place.y, from->place.z};
    out[0] = from->deed;
    out[1] = from->player;
    out[2] = from->is_on;
    out[3] = 0;
    xl_together_put(out + 4, from->number);
    for (int i = 0; i < 3; i++) {
        xl_together_bits value;
        value.number = place[i];
        xl_together_put(out + 8 + (4 * i), value.bits);
    }
}

/* Returns 0 when it is none of these, or nonsense. */
static inline int xl_read_together(const xl_event *event, xl_together *out) {
    if (event->kind != XL_EVENT_CUSTOM || event->number != XL_TOGETHER || event->size < XL_TOGETHER_SIZE) {
        return 0;
    }
    out->deed = event->bytes[0];
    out->player = event->bytes[1];
    out->is_on = event->bytes[2] != 0;
    out->number = xl_together_get(event->bytes + 4);
    float place[3];
    for (int i = 0; i < 3; i++) {
        xl_together_bits value;
        value.bits = xl_together_get(event->bytes + 8 + (4 * i));
        place[i] = value.number;
    }
    out->place.x = place[0];
    out->place.y = place[1];
    out->place.z = place[2];
    const float most = 20000.0F;
    return out->place.x > -most && out->place.x < most && out->place.y > -most && out->place.y < most &&
           out->place.z > -most && out->place.z < most;
}

#ifdef __cplusplus
}
#endif

#endif
