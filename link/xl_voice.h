/* Voices for XyraLink: small pieces out of what a microphone hears, and all voices together for the speakers, each from
 * where it is. Plain C without any sound hardware. Only for menus with voices. MIT license, see LICENSE. */
#ifndef XL_VOICE_H
#define XL_VOICE_H

#include "xyralink.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XL_MIC_RATE 16000
#define XL_MIC_FRAME 320 /* samples in a piece: 20 milliseconds */
#define XL_VOICE_BYTES 164
#define XL_SPEAKER_RATE 48000
#define XL_VOICE_SLOTS 16

/* --- Your own voice --- */

typedef enum xl_talk {
    XL_TALK_NOT,
    XL_TALK_LOUD, /* only when you speak */
    XL_TALK_ALL,  /* as long as you hold a button */
} xl_talk;

typedef struct xl_mic {
    int16_t held[XL_MIC_FRAME]; /* one piece later it is known whether a word starts */
    uint8_t has_held;
    uint8_t is_loud;
    int32_t hangs; /* pieces that still go out after the last loud one */
    float middle;
    float quiet; /* how loud it is when nobody speaks */
    float gain;
    float level; /* of the last piece, for a meter: 0 to 1 */
    int32_t predicted;
    int32_t step;
} xl_mic;

void xl_mic_start(xl_mic *mic);
/* `played` is the level of the mixer, so that a TV does not start to speak. `out` needs XL_VOICE_BYTES. Returns how
 * many bytes are to be sent, or 0. */
size_t xl_mic_hear(xl_mic *mic, const int16_t samples[XL_MIC_FRAME], xl_talk talk, float played, uint8_t *out);

/* --- The voices of all --- */

typedef struct xl_talker {
    uint8_t is_playing;
    uint8_t is_waiting; /* for some pieces, so that a late one leaves no hole */
    uint8_t is_radio;
    uint8_t is_same_place; /* they sit in the same vehicle */
    uint8_t has_position;
    uint8_t has[XL_VOICE_SLOTS];
    uint16_t next;
    uint16_t newest;
    int32_t wanted;  /* pieces to wait for */
    int32_t good;    /* pieces in a row that were there in time */
    int32_t missing; /* in a row that were not */
    int32_t at;      /* in the piece that plays, in samples of the speakers */
    int32_t waited;  /* the same */
    float left;      /* how loud it is at the moment */
    float right;
    float low; /* for the sound of a radio */
    float high;
    float level;
    xl_vector position;
    int16_t samples[XL_MIC_FRAME + 1]; /* with the last one of the piece before */
    uint8_t pieces[XL_VOICE_SLOTS][XL_VOICE_BYTES];
} xl_talker;

typedef struct xl_mixer {
    float reach;  /* in metres, or XL_EVERYBODY */
    float volume; /* 1 is normal */
    float level;  /* of what came out the last time: 0 to 1 */
    float heading_x;
    float heading_y;
    xl_vector ears;
    xl_talker talkers[XL_MOST_PLAYERS + 1]; /* the last one is for hearing yourself */
} xl_mixer;

#define XL_YOURSELF XL_MOST_PLAYERS

void xl_mixer_start(xl_mixer *mixer);
void xl_mixer_take(xl_mixer *mixer, int player, xl_way way, uint16_t number, const void *bytes, size_t size);
/* Where you are, and where you look on the map. */
void xl_mixer_set_ears(xl_mixer *mixer, const xl_vector *position, float look_x, float look_y);
/* `position` is 0 when it is not known. */
void xl_mixer_place(xl_mixer *mixer, int player, const xl_vector *position, int is_same_place);
void xl_mixer_silence(xl_mixer *mixer, int player);
int xl_mixer_hears(const xl_mixer *mixer, int player);
/* The next samples for the speakers: `count` times left and right. */
void xl_mixer_fill(xl_mixer *mixer, int16_t *out, int count);

#ifdef __cplusplus
}
#endif

#endif
