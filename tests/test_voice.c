/* The sound of voices: how good it is, where it comes from, and a bad network. */
#include <math.h>

#include "xl_test.h"

#include "../link/xl_voice.h"

static const float pi = 3.14159265F;
static uint32_t noise_state = 99;

static float noise(float size) {
    noise_state = (noise_state * 1664525U) + 1013904223U;
    return ((float)(noise_state >> 16) / 32768.0F - 1.0F) * size;
}

/* Something like a voice: a few tones that come and go. */
static void speak(int16_t *out, int piece, float size) {
    for (int i = 0; i < XL_MIC_FRAME; i++) {
        const float t = (float)((piece * XL_MIC_FRAME) + i) / (float)XL_MIC_RATE;
        const float value = sinf(2 * pi * 180.0F * t) + (0.6F * sinf(2 * pi * 540.0F * t)) +
                            (0.3F * sinf(2 * pi * 1500.0F * t));
        out[i] = (int16_t)((value * size) + noise(20.0F));
    }
}

static void hush(int16_t *out, float size) {
    for (int i = 0; i < XL_MIC_FRAME; i++) {
        out[i] = (int16_t)(noise(size) + 300.0F); /* with a wrong middle */
    }
}

static void goes_out_only_when_loud(void) {
    xl_mic mic;
    int16_t samples[XL_MIC_FRAME];
    uint8_t out[XL_VOICE_BYTES];
    int quiet = 0;
    int loud = 0;
    int after = 0;
    xl_mic_start(&mic);
    for (int i = 0; i < 300; i++) {
        hush(samples, 60.0F);
        quiet += i > 60 && xl_mic_hear(&mic, samples, XL_TALK_LOUD, 0.0F, out) != 0;
    }
    CHECK(quiet == 0);
    for (int i = 0; i < 50; i++) {
        speak(samples, i, 2500.0F);
        loud += xl_mic_hear(&mic, samples, XL_TALK_LOUD, 0.0F, out) == XL_VOICE_BYTES;
    }
    CHECK(loud == 50); /* also the piece before the first word */
    for (int i = 0; i < 50; i++) {
        hush(samples, 60.0F);
        after += xl_mic_hear(&mic, samples, XL_TALK_LOUD, 0.0F, out) != 0;
    }
    CHECK(after >= 10 && after <= 20);
    hush(samples, 60.0F);
    CHECK(xl_mic_hear(&mic, samples, XL_TALK_ALL, 0.0F, out) != 0 && xl_mic_hear(&mic, samples, XL_TALK_NOT, 0.0F, out) == 0);
    speak(samples, 0, 2500.0F);
    CHECK(xl_mic_hear(&mic, samples, XL_TALK_NOT, 0.0F, out) == 0);
    /* A TV that plays loud voices does not speak itself. */
    xl_mic_start(&mic);
    loud = 0;
    for (int i = 0; i < 50; i++) {
        speak(samples, i, 900.0F);
        loud += xl_mic_hear(&mic, samples, XL_TALK_LOUD, 0.3F, out) != 0;
    }
    CHECK(loud == 0);
}

typedef struct heard {
    float left;
    float right;
} heard;

/* Somebody at `place` speaks for a second. Each tenth piece or so is lost, when wanted. */
static heard listen(xl_mixer *mixer, const xl_vector *place, xl_way way, int is_same, int loss, int *holes) {
    xl_mic mic;
    int16_t samples[XL_MIC_FRAME];
    int16_t out[2 * 960];
    uint8_t bytes[XL_VOICE_BYTES];
    heard sum = {0, 0};
    xl_mic_start(&mic);
    xl_mixer_silence(mixer, 3);
    xl_mixer_place(mixer, 3, place, is_same);
    for (int i = 0; i < 60; i++) {
        speak(samples, i, 2500.0F);
        if (xl_mic_hear(&mic, samples, XL_TALK_ALL, 0.0F, bytes) && !(loss && i % loss == loss - 1)) {
            xl_mixer_take(mixer, 3, way, (uint16_t)(65500 + i), bytes, sizeof bytes);
        }
        float left = 0;
        float right = 0;
        xl_mixer_fill(mixer, out, 960);
        for (int s = 0; s < 960; s++) {
            left += fabsf((float)out[2 * s]) / 960.0F;
            right += fabsf((float)out[(2 * s) + 1]) / 960.0F;
        }
        if (i >= 20) {
            sum.left += left / 40.0F;
            sum.right += right / 40.0F;
            if (holes) {
                *holes += left < 100.0F;
            }
        }
    }
    return sum;
}

static void comes_from_where_it_is(void) {
    static xl_mixer mixer;
    const xl_vector me = {100.0F, 200.0F, 5.0F};
    xl_vector place = me;
    xl_mixer_start(&mixer);
    xl_mixer_set_ears(&mixer, &me, 0.0F, 2.0F); /* to the north */
    place.y += 2.0F;
    const heard front = listen(&mixer, &place, XL_NEAR, 0, 0, NULL);
    CHECK(front.left > 1500.0F && fabsf(front.left - front.right) < front.left * 0.02F);
    place.x += 20.0F; /* the east is to the right */
    const heard right = listen(&mixer, &place, XL_NEAR, 0, 0, NULL);
    CHECK(right.right > right.left * 1.8F && right.right < front.right * 0.5F);
    xl_mixer_set_ears(&mixer, &me, 0.0F, -1.0F);
    const heard turned = listen(&mixer, &place, XL_NEAR, 0, 0, NULL);
    CHECK(turned.left > turned.right * 1.8F);
    const heard car = listen(&mixer, &place, XL_NEAR, 1, 0, NULL);
    CHECK(car.left > front.left * 0.9F && fabsf(car.left - car.right) < 1.0F);
    place.x += 30.0F;
    const heard far = listen(&mixer, &place, XL_NEAR, 0, 0, NULL);
    CHECK(far.left < 1.0F && far.right < 1.0F);
    const heard radio = listen(&mixer, &place, XL_RADIO, 0, 0, NULL);
    CHECK(radio.left > 400.0F && fabsf(radio.left - radio.right) < 1.0F);
    mixer.reach = XL_EVERYBODY;
    place.x += 5000.0F;
    const heard all = listen(&mixer, &place, XL_NEAR, 0, 0, NULL);
    CHECK(all.left > front.left * 0.4F);
    const heard nowhere = listen(&mixer, NULL, XL_NEAR, 0, 0, NULL);
    CHECK(nowhere.left < 1.0F);
    mixer.volume = 0.0F;
    CHECK(listen(&mixer, &me, XL_NEAR, 0, 0, NULL).left < 1.0F);
}

/* What comes out has to be what went in, apart from the time it takes. */
static void sounds_the_same(void) {
    static xl_mixer mixer;
    static int16_t in[60 * XL_MIC_FRAME];
    static int16_t out[60 * 2 * 960];
    const xl_vector me = {0, 0, 0};
    uint8_t bytes[XL_VOICE_BYTES];
    xl_mic mic;
    xl_mixer_start(&mixer);
    xl_mixer_set_ears(&mixer, &me, 0.0F, 1.0F);
    xl_mixer_place(&mixer, 1, &me, 0);
    xl_mic_start(&mic);
    for (int i = 0; i < 60; i++) {
        speak(&in[(size_t)i * XL_MIC_FRAME], i, 2500.0F);
        if (xl_mic_hear(&mic, &in[(size_t)i * XL_MIC_FRAME], XL_TALK_ALL, 0.0F, bytes)) {
            xl_mixer_take(&mixer, 1, XL_NEAR, (uint16_t)i, bytes, sizeof bytes);
        }
        xl_mixer_fill(&mixer, &out[(size_t)i * 2 * 960], 960);
    }
    /* Looks for the delay with the best match in the second half. */
    float best = 0;
    for (int delay = 0; delay < 8 * XL_MIC_FRAME; delay++) {
        double both = 0;
        double a = 0;
        double b = 0;
        for (int i = 30 * XL_MIC_FRAME; i < 50 * XL_MIC_FRAME; i++) {
            const double x = in[i];
            const double y = out[2 * ((i + delay) * 3)];
            both += x * y;
            a += x * x;
            b += y * y;
        }
        const float match = (float)(both / sqrt((a * b) + 1));
        best = match > best ? match : best;
    }
    CHECK(best > 0.995F);
    if (best <= 0.995F) {
        printf("match %f\n", (double)best);
    }
}

static void survives_a_bad_network(void) {
    static xl_mixer mixer;
    const xl_vector me = {0, 0, 0};
    int holes = 0;
    xl_mixer_start(&mixer);
    xl_mixer_set_ears(&mixer, &me, 1.0F, 0.0F);
    const heard lossy = listen(&mixer, &me, XL_NEAR, 0, 10, &holes);
    CHECK(holes == 0 && lossy.left > 1000.0F);
    CHECK(xl_mixer_hears(&mixer, 3));
    int16_t out[2 * 960];
    for (int i = 0; i < 12; i++) { /* it ends by itself */
        xl_mixer_fill(&mixer, out, 960);
    }
    CHECK(!xl_mixer_hears(&mixer, 3) && out[0] == 0 && out[1919] == 0);

    /* Anything may come in. */
    uint8_t bytes[XL_VOICE_BYTES];
    for (int i = 0; i < 20000; i++) {
        for (size_t b = 0; b < sizeof bytes; b++) {
            bytes[b] = (uint8_t)(int)noise(300.0F);
        }
        bytes[0] = i % 50 == 0 ? 7 : 1;
        const int step = i % 97 == 0 ? (int)noise(40000.0F) : (int)noise(6.0F);
        xl_mixer_take(&mixer, (i * 7) % 40 - 2, i % 3 == 0 ? XL_RADIO : XL_NEAR, (uint16_t)(i + step), bytes,
                      i % 11 == 0 ? 10 : sizeof bytes);
        xl_mixer_place(&mixer, i % 34, i % 5 == 0 ? NULL : &me, i % 2);
        if (i % 4 == 0) {
            xl_mixer_fill(&mixer, out, 1 + (i % 960));
        }
    }
    CHECK(mixer.level >= 0.0F && mixer.level <= 1.0F);
}

/* Somebody whose pieces come in heaps is heard later, but without holes. */
static void waits_for_late_ones(void) {
    static xl_mixer mixer;
    const xl_vector me = {0, 0, 0};
    xl_mic mic;
    int16_t samples[XL_MIC_FRAME];
    int16_t out[2 * 960];
    uint8_t pieces[5][XL_VOICE_BYTES];
    int holes = 0;
    xl_mixer_start(&mixer);
    xl_mixer_set_ears(&mixer, &me, 1.0F, 0.0F);
    xl_mixer_place(&mixer, 3, &me, 0);
    xl_mic_start(&mic);
    for (int i = 0; i < 400; i++) {
        speak(samples, i, 2500.0F);
        if (!xl_mic_hear(&mic, samples, XL_TALK_ALL, 0.0F, pieces[i % 5])) {
            memset(pieces[i % 5], 0, XL_VOICE_BYTES);
        }
        for (int p = 0; i % 5 == 4 && p < 5; p++) {
            xl_mixer_take(&mixer, 3, XL_NEAR, (uint16_t)(i - 4 + p), pieces[p], XL_VOICE_BYTES);
        }
        xl_mixer_fill(&mixer, out, 960);
        float loud = 0;
        for (int s = 0; s < 960; s++) {
            loud += fabsf((float)out[2 * s]) / 960.0F;
        }
        holes += i > 200 && loud < 300.0F;
    }
    CHECK(holes == 0);
    if (holes) {
        printf("holes %d, waits for %d\n", holes, mixer.talkers[3].wanted);
    }
}

void test_voice(void) {
    goes_out_only_when_loud();
    comes_from_where_it_is();
    sounds_the_same();
    survives_a_bad_network();
    waits_for_late_ones();
}
