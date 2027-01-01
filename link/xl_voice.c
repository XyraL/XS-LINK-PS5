#include "xl_voice.h"

#include <string.h>

enum {
    codec_adpcm = 1,
    header_bytes = 4,
    hang_pieces = 18,
    most_steps = 88,
    times = XL_SPEAKER_RATE / XL_MIC_RATE,
    piece_out = XL_MIC_FRAME * times,
    least_wanted = 3,
    most_wanted = 8,
    most_missing = 3,
};

static const float full = 32767.0F;

static float held_between(float value, float least, float most) {
    return value < least ? least : value > most ? most : value;
}

static float square_root(float value) {
    float guess = value > 1.0F ? value : 1.0F;
    if (value <= 0.0F) {
        return 0.0F;
    }
    for (int i = 0; i < 24; i++) {
        const float next = 0.5F * (guess + (value / guess));
        if (next >= guess) {
            break;
        }
        guess = next;
    }
    return guess;
}

/* Bends what is too loud, which sounds better than cutting it off. */
static int16_t to_sample(float value) {
    const float knee = 24000.0F;
    const float rest = full - knee;
    const float size = value < 0.0F ? -value : value;
    if (size > knee) {
        const float over = (size - knee) / rest;
        const float bent = knee + (rest * (over / (1.0F + over)));
        value = value < 0.0F ? -bent : bent;
    }
    return (int16_t)value;
}

/* --- IMA ADPCM: four bits for each sample --- */

static const int16_t steps[most_steps + 1] = {
    7,    8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,   34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,  143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,  598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272, 2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};
static const int8_t step_changes[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static void move_on(int32_t *predicted, int32_t *step, int code) {
    const int32_t size = steps[*step];
    int32_t change = size >> 3;
    change += code & 4 ? size : 0;
    change += code & 2 ? size >> 1 : 0;
    change += code & 1 ? size >> 2 : 0;
    const int32_t next = *predicted + (code & 8 ? -change : change);
    *predicted = next < -32768 ? -32768 : next > 32767 ? 32767 : next;
    *step += step_changes[code & 7];
    *step = *step < 0 ? 0 : *step > most_steps ? most_steps : *step;
}

static int encode(int32_t *predicted, int32_t *step, int16_t sample) {
    int32_t size = steps[*step];
    int32_t away = sample - *predicted;
    int code = away < 0 ? 8 : 0;
    away = away < 0 ? -away : away;
    for (int bit = 4; bit != 0; bit >>= 1) {
        if (away >= size) {
            code |= bit;
            away -= size;
        }
        size >>= 1;
    }
    move_on(predicted, step, code);
    return code;
}

/* Each piece says how it starts, so a lost one does no harm to the next. */
static void encode_piece(xl_mic *mic, const int16_t *samples, uint8_t *out) {
    const uint16_t first = (uint16_t)(int16_t)mic->predicted;
    out[0] = codec_adpcm;
    out[1] = (uint8_t)first;
    out[2] = (uint8_t)(first >> 8);
    out[3] = (uint8_t)mic->step;
    for (int i = 0; i < XL_MIC_FRAME; i += 2) {
        const int low = encode(&mic->predicted, &mic->step, samples[i]);
        const int high = encode(&mic->predicted, &mic->step, samples[i + 1]);
        out[header_bytes + (i / 2)] = (uint8_t)(low | (high << 4));
    }
}

static void decode_piece(const uint8_t *in, int16_t *samples) {
    int32_t predicted = (int16_t)(uint16_t)(in[1] | (in[2] << 8));
    int32_t step = in[3] > most_steps ? most_steps : in[3];
    for (int i = 0; i < XL_MIC_FRAME; i++) {
        const int both = in[header_bytes + (i / 2)];
        move_on(&predicted, &step, i % 2 == 0 ? both & 15 : both >> 4);
        samples[i] = (int16_t)predicted;
    }
}

/* --- Your own voice --- */

void xl_mic_start(xl_mic *mic) {
    memset(mic, 0, sizeof *mic);
    mic->quiet = 120.0F;
    mic->gain = 2.0F;
}

size_t xl_mic_hear(xl_mic *mic, const int16_t samples[XL_MIC_FRAME], xl_talk talk, float played, uint8_t *out) {
    const float least_loud = 160.0F;
    const float wanted = 4200.0F;
    const float most_gain = 10.0F;
    int16_t clean[XL_MIC_FRAME];
    float sum = 0.0F;
    for (int i = 0; i < XL_MIC_FRAME; i++) { /* some microphones have a wrong middle */
        mic->middle += ((float)samples[i] - mic->middle) * 0.004F;
        const float value = (float)samples[i] - mic->middle;
        clean[i] = (int16_t)held_between(value, -full, full);
        sum += value * value;
    }
    const float loud = square_root(sum / (float)XL_MIC_FRAME);
    mic->quiet = loud < mic->quiet ? mic->quiet + ((loud - mic->quiet) * 0.2F) : (mic->quiet * 1.004F) + 0.02F;
    mic->quiet = held_between(mic->quiet, 10.0F, 900.0F);
    const float echo = played * full * 0.35F;
    float starts = mic->quiet * 3.2F > least_loud ? mic->quiet * 3.2F : least_loud;
    starts = starts > echo ? starts : echo;
    mic->is_loud = loud > (mic->is_loud ? starts * 0.6F : starts);
    mic->hangs = mic->is_loud ? hang_pieces : mic->hangs > 0 ? mic->hangs - 1 : 0;
    mic->level = held_between(loud * mic->gain / 9000.0F, 0.0F, 1.0F);

    const int goes_out = mic->has_held && (talk == XL_TALK_ALL || (talk == XL_TALK_LOUD && mic->hangs > 0));
    if (goes_out) {
        const float before = mic->gain;
        if (mic->is_loud) {
            const float right = held_between(wanted / (loud + 1.0F), 1.0F, most_gain);
            mic->gain += (right - mic->gain) * (right < mic->gain ? 0.25F : 0.03F);
        }
        for (int i = 0; i < XL_MIC_FRAME; i++) {
            const float gain = before + ((mic->gain - before) * ((float)i / (float)XL_MIC_FRAME));
            mic->held[i] = to_sample((float)mic->held[i] * gain);
        }
        encode_piece(mic, mic->held, out);
    } else {
        mic->predicted = 0;
        mic->step = 0;
    }
    memcpy(mic->held, clean, sizeof mic->held);
    mic->has_held = 1;
    return goes_out ? XL_VOICE_BYTES : 0;
}

/* --- The voices of all --- */

void xl_mixer_start(xl_mixer *mixer) {
    memset(mixer, 0, sizeof *mixer);
    mixer->reach = 40.0F;
    mixer->volume = 1.0F;
    mixer->heading_y = 1.0F;
    for (int i = 0; i <= XL_MOST_PLAYERS; i++) {
        mixer->talkers[i].wanted = least_wanted;
    }
}

static int is_talker(int player) {
    return player >= 0 && player <= XL_MOST_PLAYERS;
}

void xl_mixer_silence(xl_mixer *mixer, int player) {
    if (is_talker(player)) {
        xl_talker *const talker = &mixer->talkers[player];
        talker->is_playing = talker->is_waiting = 0;
        memset(talker->has, 0, sizeof talker->has);
    }
}

int xl_mixer_hears(const xl_mixer *mixer, int player) {
    return is_talker(player) && mixer->talkers[player].is_playing && !mixer->talkers[player].is_waiting;
}

static void begin(xl_talker *talker, uint16_t number) {
    memset(talker->has, 0, sizeof talker->has);
    memset(talker->samples, 0, sizeof talker->samples);
    talker->is_playing = talker->is_waiting = 1;
    talker->next = talker->newest = number;
    talker->missing = talker->at = talker->waited = 0;
    talker->left = talker->right = 0.0F;
    talker->low = talker->high = 0.0F;
}

void xl_mixer_take(xl_mixer *mixer, int player, xl_way way, uint16_t number, const void *bytes, size_t size) {
    if (!is_talker(player) || size != XL_VOICE_BYTES || ((const uint8_t *)bytes)[0] != codec_adpcm) {
        return;
    }
    xl_talker *const talker = &mixer->talkers[player];
    const int ahead = (int16_t)(uint16_t)(number - talker->next);
    if (!talker->is_playing || ahead >= XL_VOICE_SLOTS || ahead < -XL_VOICE_SLOTS) {
        begin(talker, number);
    } else if (ahead < 0) {
        if (talker->is_waiting) { /* the first ones came the wrong way round */
            talker->next = number;
        } else {
            talker->wanted += talker->wanted < most_wanted ? 1 : 0;
            talker->good = 0;
            return;
        }
    }
    talker->is_radio = way == XL_RADIO;
    talker->newest = (int16_t)(uint16_t)(number - talker->newest) > 0 ? number : talker->newest;
    talker->has[number % XL_VOICE_SLOTS] = 1;
    memcpy(talker->pieces[number % XL_VOICE_SLOTS], bytes, XL_VOICE_BYTES);
}

void xl_mixer_set_ears(xl_mixer *mixer, const xl_vector *position, float look_x, float look_y) {
    const float length = square_root((look_x * look_x) + (look_y * look_y));
    mixer->ears = *position;
    if (length > 0.01F) {
        mixer->heading_x = look_x / length;
        mixer->heading_y = look_y / length;
    }
}

void xl_mixer_place(xl_mixer *mixer, int player, const xl_vector *position, int is_same_place) {
    if (is_talker(player)) {
        xl_talker *const talker = &mixer->talkers[player];
        talker->has_position = position != NULL;
        talker->is_same_place = is_same_place != 0;
        if (position) {
            talker->position = *position;
        }
    }
}

/* How loud it is at a distance: everything up to three metres, and nothing any more at the reach. */
static float loudness(const xl_mixer *mixer, float distance) {
    const float near = 3.0F;
    const float far = 0.55F;
    if (distance <= near) {
        return 1.0F;
    }
    if (mixer->reach >= (float)XL_EVERYBODY) {
        const float share = held_between(1.0F - ((distance - near) / 60.0F), 0.0F, 1.0F);
        return far + ((1.0F - far) * share * share);
    }
    if (mixer->reach <= near || distance >= mixer->reach) {
        return 0.0F;
    }
    const float share = 1.0F - ((distance - near) / (mixer->reach - near));
    return share * share;
}

static void find_loudness(const xl_mixer *mixer, const xl_talker *talker, int is_yourself, float *left, float *right) {
    const float side = 0.7F; /* how much less the other ear hears */
    *left = *right = mixer->volume;
    if (is_yourself || talker->is_same_place || talker->is_radio) {
        return;
    }
    if (!talker->has_position) {
        *left = *right = 0.0F;
        return;
    }
    const float x = talker->position.x - mixer->ears.x;
    const float y = talker->position.y - mixer->ears.y;
    const float z = talker->position.z - mixer->ears.z;
    const float distance = square_root((x * x) + (y * y) + (z * z));
    const float loud = loudness(mixer, distance) * mixer->volume;
    /* To the right of where you look is positive. Somebody right next to you is on both sides. */
    const float across = ((x * mixer->heading_y) - (y * mixer->heading_x)) / (distance + 1.5F);
    *left = loud * (1.0F - (across > 0.0F ? across * side : 0.0F));
    *right = loud * (1.0F + (across < 0.0F ? across * side : 0.0F));
}

static void sound_like_a_radio(xl_talker *talker) {
    for (int i = 1; i <= XL_MIC_FRAME; i++) {
        const float value = (float)talker->samples[i];
        talker->low += (value - talker->low) * 0.62F;         /* nothing above 2.5 kHz */
        talker->high += (talker->low - talker->high) * 0.17F; /* nothing below 450 Hz */
        talker->samples[i] = (int16_t)held_between((talker->low - talker->high) * 2.4F, -9000.0F, 9000.0F);
    }
}

/* Returns 0 when the voice is over. */
static int next_piece(xl_talker *talker) {
    const int slot = talker->next % XL_VOICE_SLOTS;
    talker->samples[0] = talker->samples[XL_MIC_FRAME];
    if (talker->has[slot]) {
        decode_piece(talker->pieces[slot], &talker->samples[1]);
        talker->has[slot] = 0;
        talker->missing = 0;
        if (++talker->good >= 1000 && talker->wanted > least_wanted) { /* twenty seconds without a late one */
            talker->wanted--;
            talker->good = 0;
        }
        if (talker->is_radio) {
            sound_like_a_radio(talker);
        }
    } else { /* the last one again, and more quiet each time */
        if (++talker->missing > most_missing) {
            return 0;
        }
        for (int i = 1; i <= XL_MIC_FRAME; i++) {
            const float fade = 1.0F - ((float)i / (float)XL_MIC_FRAME * 0.5F);
            talker->samples[i] = (int16_t)((float)talker->samples[i] * fade);
        }
    }
    talker->next++;
    talker->at = 0;
    /* Too many wait, so what is said comes later and later. */
    if ((int16_t)(uint16_t)(talker->newest - talker->next) > talker->wanted + 3) {
        talker->has[talker->next % XL_VOICE_SLOTS] = 0;
        talker->next++;
    }
    return 1;
}

static void add_voice(xl_mixer *mixer, int player, float *out, int count) {
    xl_talker *const talker = &mixer->talkers[player];
    float left = 0.0F;
    float right = 0.0F;
    int done = 0;
    if (talker->is_waiting) {
        const int waiting = (int16_t)(uint16_t)(talker->newest - talker->next) + 1;
        talker->waited += count;
        if (waiting < talker->wanted && talker->waited < talker->wanted * piece_out) {
            return;
        }
        talker->is_waiting = 0;
        talker->at = piece_out;
    }
    find_loudness(mixer, talker, player == XL_YOURSELF, &left, &right);
    const float left_step = (left - talker->left) / (float)count;
    const float right_step = (right - talker->right) / (float)count;
    for (; done < count; done++) {
        if (talker->at >= piece_out && !next_piece(talker)) {
            xl_mixer_silence(mixer, player);
            return;
        }
        const int place = talker->at / times;
        const float share = (float)((talker->at % times) + 1) / (float)times;
        const float value =
            (float)talker->samples[place] + ((float)(talker->samples[place + 1] - talker->samples[place]) * share);
        talker->left += left_step;
        talker->right += right_step;
        out[2 * done] += value * talker->left;
        out[(2 * done) + 1] += value * talker->right;
        talker->at++;
    }
}

void xl_mixer_fill(xl_mixer *mixer, int16_t *out, int count) {
    enum { at_once = 240 };
    float sum = 0.0F;
    for (int start = 0; start < count; start += at_once) {
        const int part = count - start < at_once ? count - start : at_once;
        float mixed[2 * at_once];
        memset(mixed, 0, sizeof mixed);
        for (int i = 0; i <= XL_MOST_PLAYERS; i++) {
            if (mixer->talkers[i].is_playing) {
                add_voice(mixer, i, mixed, part);
            }
        }
        for (int i = 0; i < 2 * part; i++) {
            out[(2 * start) + i] = to_sample(mixed[i]);
            sum += mixed[i] * mixed[i] / (2.0F * (float)count);
        }
    }
    const float now = held_between(square_root(sum) / full, 0.0F, 1.0F);
    mixer->level = now > mixer->level ? now : mixer->level + ((now - mixer->level) * 0.15F);
}
