// SPDX-License-Identifier: Apache-2.0
#include "include/app_mole.h"

#include <stddef.h>

enum {
    FIRST_SPAWN_MS = 500,
    SPAWN_START_MS = 950, SPAWN_END_MS = 420,     /* Gap between pop-ups... */
    STAY_START_MS = 1300, STAY_END_MS = 650,      /* ...and how long one stays. */
    GOLD_ONE_IN = 10,
    GOLD_STAY_PERCENT = 75,
    RESTART_LOCK_MS = 900,   /* Taps right after the end only show the result. */
};

static uint32_t next_random(app_mole_t *mole)
{
    mole->rng ^= mole->rng << 13;
    mole->rng ^= mole->rng >> 17;
    mole->rng ^= mole->rng << 5;
    return mole->rng;
}

static void clear_holes(app_mole_t *mole)
{
    for (int i = 0; i < APP_MOLE_HOLES; ++i) {
        mole->holes[i] = (app_mole_hole_t) {0};
    }
}

void app_mole_init(app_mole_t *mole, uint32_t seed)
{
    if (!mole) {
        return;
    }
    *mole = (app_mole_t) {.rng = seed ? seed : 0x3C6EF372U};
}

static void start(app_mole_t *mole, int64_t now_ms)
{
    clear_holes(mole);
    mole->phase = APP_MOLE_RUN;
    mole->score = 0;
    mole->combo = 0;
    mole->max_combo = 0;
    mole->new_best = false;
    mole->hit_ms = 0;
    mole->start_ms = now_ms;
    mole->next_spawn_ms = now_ms + FIRST_SPAWN_MS;
}

/* 0 at the start of the round, 1 at its end. */
static float progress(const app_mole_t *mole, int64_t now_ms)
{
    const float t = (float)(now_ms - mole->start_ms) / APP_MOLE_ROUND_MS;
    return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}

static int lerp_ms(int from, int to, float t)
{
    return from + (int)((float)(to - from) * t);
}

app_mole_event_t app_mole_tap(app_mole_t *mole, int hole, int64_t now_ms)
{
    if (!mole) {
        return APP_MOLE_EV_NONE;
    }
    if (mole->phase != APP_MOLE_RUN) {
        if (mole->phase == APP_MOLE_DONE && now_ms - mole->end_ms < RESTART_LOCK_MS) {
            return APP_MOLE_EV_NONE;
        }
        start(mole, now_ms);
        return APP_MOLE_EV_START;
    }
    if (hole < 0 || hole >= APP_MOLE_HOLES) {
        return APP_MOLE_EV_NONE;
    }
    app_mole_hole_t *h = &mole->holes[hole];
    if (h->state != APP_MOLE_UP) {
        mole->combo = 0;
        return APP_MOLE_EV_MISS;
    }
    h->state = APP_MOLE_HIT;
    h->since_ms = now_ms;
    mole->score = (uint16_t)(mole->score + (h->gold ? APP_MOLE_GOLD_POINTS : 1));
    if (++mole->combo > mole->max_combo) {
        mole->max_combo = mole->combo;
    }
    mole->hit_ms = now_ms;
    return h->gold ? APP_MOLE_EV_GOLD : APP_MOLE_EV_HIT;
}

static void spawn(app_mole_t *mole, int64_t now_ms)
{
    const float t = progress(mole, now_ms);
    const int busy_limit = 1 + (t > 0.3f) + (t > 0.65f);
    int empty[APP_MOLE_HOLES];
    int empties = 0;
    int busy = 0;
    for (int i = 0; i < APP_MOLE_HOLES; ++i) {
        if (mole->holes[i].state == APP_MOLE_EMPTY) {
            empty[empties++] = i;
        } else {
            ++busy;
        }
    }
    mole->next_spawn_ms = now_ms + lerp_ms(SPAWN_START_MS, SPAWN_END_MS, t);
    if (busy >= busy_limit || empties == 0) {
        return;
    }
    app_mole_hole_t *h = &mole->holes[empty[next_random(mole) % (uint32_t)empties]];
    h->state = APP_MOLE_UP;
    h->gold = next_random(mole) % GOLD_ONE_IN == 0;
    int stay = lerp_ms(STAY_START_MS, STAY_END_MS, t);
    if (h->gold) {
        stay = stay * GOLD_STAY_PERCENT / 100;
    }
    h->stay_ms = (uint16_t)stay;
    h->since_ms = now_ms;
}

void app_mole_cancel(app_mole_t *mole)
{
    if (mole && mole->phase == APP_MOLE_RUN) {
        clear_holes(mole);
        mole->phase = APP_MOLE_READY;
    }
}

app_mole_event_t app_mole_tick(app_mole_t *mole, int64_t now_ms)
{
    if (!mole || mole->phase != APP_MOLE_RUN) {
        return APP_MOLE_EV_NONE;
    }
    if (now_ms - mole->start_ms >= APP_MOLE_ROUND_MS) {
        clear_holes(mole);
        mole->phase = APP_MOLE_DONE;
        mole->end_ms = now_ms;
        mole->new_best = mole->score > mole->best;
        if (mole->new_best) {
            mole->best = mole->score;
        }
        return APP_MOLE_EV_END;
    }
    for (int i = 0; i < APP_MOLE_HOLES; ++i) {
        app_mole_hole_t *h = &mole->holes[i];
        const int64_t age = now_ms - h->since_ms;
        if ((h->state == APP_MOLE_UP && age >= h->stay_ms) ||
                (h->state == APP_MOLE_HIT && age >= APP_MOLE_HIT_MS)) {
            if (h->state == APP_MOLE_UP) {
                mole->combo = 0;   /* One got away. */
            }
            h->state = APP_MOLE_EMPTY;
        }
    }
    if (now_ms >= mole->next_spawn_ms) {
        spawn(mole, now_ms);
    }
    return APP_MOLE_EV_NONE;
}

uint32_t app_mole_left_ms(const app_mole_t *mole, int64_t now_ms)
{
    if (!mole || mole->phase == APP_MOLE_READY) {
        return APP_MOLE_ROUND_MS;
    }
    if (mole->phase == APP_MOLE_DONE) {
        return 0;
    }
    const int64_t left = APP_MOLE_ROUND_MS - (now_ms - mole->start_ms);
    return left > 0 ? (uint32_t)left : 0;
}

float app_mole_height(const app_mole_t *mole, int hole, int64_t now_ms)
{
    if (!mole || hole < 0 || hole >= APP_MOLE_HOLES) {
        return 0.0f;
    }
    const app_mole_hole_t *h = &mole->holes[hole];
    const float age = (float)(now_ms - h->since_ms);
    if (h->state == APP_MOLE_HIT) {
        const float t = age / APP_MOLE_HIT_MS;
        return t >= 1.0f ? 0.0f : 1.0f - t * t;   /* Hangs dizzy, then drops. */
    }
    if (h->state != APP_MOLE_UP) {
        return 0.0f;
    }
    float rise = age / APP_MOLE_RISE_MS;
    const float sink = ((float)h->stay_ms - age) / APP_MOLE_SINK_MS;
    rise = rise < sink ? rise : sink;
    return rise < 0.0f ? 0.0f : rise > 1.0f ? 1.0f : rise;
}
