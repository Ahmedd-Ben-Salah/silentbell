#include <math.h>
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "esp_timer.h"

#define HIST_N          32
#define FIRE_WIN        32
#define FIRE_MIN_HITS   8
#define FIRE_F_LO       2500.0f
#define FIRE_F_HI       4000.0f
#define FIRE_F_STD_MAX  10.0f
#define FIRE_JUMP       0.004f
#define FIRE_SMOOTH     0.8f
#define FIRE_TON_MIN    0.2f
#define BELL_F_LO       400.0f
#define BELL_F_HI       2500.0f
#define BELL_TON_MIN    0.6f
#define BELL_ATTACK     2.0f
#define BELL_SAME_F     0.01f
#define BELL_HOLD       6
#define BELL_DECAY      0.8f
#define BELL_MAX_DIPS   1
#define BELL_SPIKE_TON  0.85f
#define BELL_SPIKE_JUMP 0.15f
#define BELL_SPIKE_RMS  1.1f
#define BABY_F_LO       580.0f
#define BABY_F_HI       1600.0f
#define BABY_TON_MIN    0.45f
#define BABY_MIN_HITS   12
#define BABY_MIN_RUN    6
#define BABY_GLIDE      0.015f
#define COOLDOWN_US     5000000
#define BELL_NOTE_TOL   0.02f
#define BELL_NOTES_MAX  4

typedef struct {
    float f0;
    float rms;
    float ton;
    bool active;
    bool muted;
} slot_t;

static slot_t hist[HIST_N];
static int head;
static int count;
#define FLOOR_MIN_MV 15.0f
#define FLOOR_RISE 0.002f

static float floor_mv = 35.0f;
static float floor_start = 35.0f;
static float k_active = 2.1f;
static bool last_active;
static float bell_notes[BELL_NOTES_MAX];
static int bell_n;
static int64_t last_fire_us = -COOLDOWN_US;
static int64_t last_bell_us = -COOLDOWN_US;
static int64_t last_baby_us = -COOLDOWN_US;

static const slot_t *ago(int i)
{
    if (i >= count) {
        return NULL;
    }
    return &hist[(head - 1 - i + HIST_N) % HIST_N];
}

const char *audio_cls_name(audio_cls_t c)
{
    switch (c) {
    case AUDIO_CLS_FIRE:
        return "fire";
    case AUDIO_CLS_DOORBELL:
        return "doorbell";
    case AUDIO_CLS_BABY:
        return "baby";
    default:
        return "none";
    }
}

void audio_cls_set_sensitivity(int sensitivity)
{
    if (sensitivity < 0) {
        sensitivity = 0;
    }
    if (sensitivity > 100) {
        sensitivity = 100;
    }
    k_active = 3.0f - 1.5f * sensitivity / 100.0f;
}

void audio_cls_reset(int sensitivity)
{
    memset(hist, 0, sizeof(hist));
    head = 0;
    count = 0;
    floor_mv = floor_start;
    audio_cls_set_sensitivity(sensitivity);
}

void audio_cls_set_bell_notes(const float *notes_hz, int n)
{
    bell_n = 0;
    for (int i = 0; i < n && i < BELL_NOTES_MAX; i++) {
        if (notes_hz[i] > 0) {
            bell_notes[bell_n++] = notes_hz[i];
        }
    }
}

static bool bell_note_ok(float f)
{
    if (bell_n == 0) {
        return true;
    }
    for (int i = 0; i < bell_n; i++) {
        if (fabsf(f - bell_notes[i]) <= BELL_NOTE_TOL * bell_notes[i]) {
            return true;
        }
    }
    return false;
}

void audio_cls_set_floor_start(float mv)
{
    if (mv >= FLOOR_MIN_MV && mv < 500.0f) {
        floor_start = mv;
    }
}

float audio_cls_noise_floor(void)
{
    return floor_mv;
}

bool audio_cls_last_active(void)
{
    return last_active;
}

static bool fire_like(const slot_t *s)
{
    return s != NULL && !s->muted && s->ton >= FIRE_TON_MIN && s->f0 >= FIRE_F_LO && s->f0 <= FIRE_F_HI;
}

static bool check_fire(float *f_out)
{
    int hits = 0, pairs = 0, smooth = 0;
    float sum = 0, sum2 = 0;
    for (int i = 0; i < FIRE_WIN; i++) {
        const slot_t *s = ago(i);
        if (s == NULL) {
            break;
        }
        if (!fire_like(s)) {
            continue;
        }
        hits++;
        sum += s->f0;
        sum2 += s->f0 * s->f0;
        const slot_t *older = ago(i + 1);
        if (i + 1 < FIRE_WIN && fire_like(older)) {
            pairs++;
            if (fabsf(s->f0 - older->f0) <= FIRE_JUMP * older->f0) {
                smooth++;
            }
        }
    }
    if (hits < FIRE_MIN_HITS) {
        return false;
    }
    float mean = sum / hits;
    float var = sum2 / hits - mean * mean;
    float sd = var > 0 ? sqrtf(var) : 0;
    *f_out = mean;
    return sd <= FIRE_F_STD_MAX && (pairs == 0 || smooth >= FIRE_SMOOTH * pairs);
}

static bool check_bell(float *f_out)
{
    for (int start = BELL_HOLD; start < HIST_N - 2; start++) {
        const slot_t *on = ago(start);
        const slot_t *b1 = ago(start + 1);
        const slot_t *b2 = ago(start + 2);
        if (on == NULL || b1 == NULL || b2 == NULL) {
            return false;
        }
        if (!on->active || on->ton < BELL_TON_MIN || on->f0 < BELL_F_LO || on->f0 > BELL_F_HI) {
            continue;
        }
        if (!bell_note_ok(on->f0)) {
            continue;
        }
        float base = b1->rms < b2->rms ? b1->rms : b2->rms;
        bool attack = on->rms >= BELL_ATTACK * base;
        bool spike = on->ton >= BELL_SPIKE_TON && on->ton - b1->ton >= BELL_SPIKE_JUMP && on->rms >= BELL_SPIKE_RMS * base;
        if (!attack && !spike) {
            continue;
        }
        bool ok = true;
        int dips = 0;
        float peak = on->rms;
        for (int j = start - 1; j >= start - BELL_HOLD; j--) {
            const slot_t *s = ago(j);
            if (s->muted || fabsf(s->f0 - on->f0) > BELL_SAME_F * on->f0) {
                ok = false;
                break;
            }
            if (s->ton < BELL_TON_MIN * 0.8f && ++dips > BELL_MAX_DIPS) {
                ok = false;
                break;
            }
            if (j == start - 1 && s->rms > peak) {
                peak = s->rms;
            }
        }
        const slot_t *tail = ago(start - BELL_HOLD);
        if (ok && (spike || tail->rms <= BELL_DECAY * peak)) {
            *f_out = on->f0;
            return true;
        }
    }
    return false;
}

static bool check_baby(float *f_out)
{
    int hits = 0, glides = 0, steps = 0, run = 0, best_run = 0;
    float sum = 0;
    const slot_t *prev = NULL;
    for (int i = HIST_N - 1; i >= 0; i--) {
        const slot_t *s = ago(i);
        if (s == NULL) {
            continue;
        }
        bool baby_like = s->active && s->ton >= BABY_TON_MIN && s->f0 >= BABY_F_LO && s->f0 <= BABY_F_HI;
        if (baby_like) {
            hits++;
            sum += s->f0;
            run++;
            if (run > best_run) {
                best_run = run;
            }
            if (prev != NULL) {
                steps++;
                if (fabsf(s->f0 - prev->f0) > BABY_GLIDE * prev->f0) {
                    glides++;
                }
            }
            prev = s;
        } else {
            prev = NULL;
            run = 0;
        }
    }
    if (hits < BABY_MIN_HITS || steps == 0 || best_run < BABY_MIN_RUN) {
        return false;
    }
    *f_out = sum / hits;
    return glides * 2 >= steps;
}

bool audio_cls_feed(const audio_feat_t *f, audio_event_t *ev)
{
    slot_t s = {
        .f0 = f->f0_hz,
        .rms = f->rms_mv,
        .ton = f->tonality,
        .muted = f->muted,
    };
    if (f->muted) {
        s.active = false;
        s.ton = 0;
    } else {
        s.active = f->rms_mv > k_active * floor_mv;
        if (!s.active && f->tonality < 0.15f) {
            floor_mv = 0.95f * floor_mv + 0.05f * f->rms_mv;
        } else if (f->rms_mv > floor_mv) {
            floor_mv += FLOOR_RISE * (f->rms_mv - floor_mv);
        }
        if (floor_mv < FLOOR_MIN_MV) {
            floor_mv = FLOOR_MIN_MV;
        }
    }
    last_active = s.active;
    hist[head] = s;
    head = (head + 1) % HIST_N;
    if (count < HIST_N) {
        count++;
    }

    int64_t now = esp_timer_get_time();
    float fx = 0;
    audio_cls_t found = AUDIO_CLS_NONE;
    if (now - last_fire_us >= COOLDOWN_US && check_fire(&fx)) {
        found = AUDIO_CLS_FIRE;
        last_fire_us = now;
    } else if (now - last_bell_us >= COOLDOWN_US && check_bell(&fx)) {
        found = AUDIO_CLS_DOORBELL;
        last_bell_us = now;
    } else if (now - last_baby_us >= COOLDOWN_US && check_baby(&fx)) {
        found = AUDIO_CLS_BABY;
        last_baby_us = now;
    }
    if (found == AUDIO_CLS_NONE) {
        return false;
    }
    ev->cls = found;
    ev->f0_hz = fx;
    ev->score = 1.0f;
    snprintf(ev->detail, sizeof(ev->detail), "%.0fHz", fx);
    return true;
}
