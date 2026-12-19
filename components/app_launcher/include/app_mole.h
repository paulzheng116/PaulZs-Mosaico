// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Whack-a-mole: a 45 s round on a 3 x 3 field. Moles pop up faster and stay
 * shorter as the round goes on; a rare gold mole is worth three. The best score
 * lasts until power-off. */
#include <stdbool.h>
#include <stdint.h>

enum {
    APP_MOLE_SIDE = 3,
    APP_MOLE_HOLES = APP_MOLE_SIDE * APP_MOLE_SIDE,
    APP_MOLE_ROUND_MS = 45000,
    APP_MOLE_RISE_MS = 120,      /* Pop-up animation. */
    APP_MOLE_SINK_MS = 160,      /* Duck-down animation at the end of its stay. */
    APP_MOLE_HIT_MS = 380,       /* Dizzy, then gone. */
    APP_MOLE_GOLD_POINTS = 3,
};

typedef enum {
    APP_MOLE_READY = 0,
    APP_MOLE_RUN,
    APP_MOLE_DONE,
} app_mole_phase_t;

typedef enum {
    APP_MOLE_EMPTY = 0,
    APP_MOLE_UP,
    APP_MOLE_HIT,
} app_mole_hole_state_t;

typedef enum {
    APP_MOLE_EV_NONE = 0,
    APP_MOLE_EV_START,       /* A round began. */
    APP_MOLE_EV_HIT,
    APP_MOLE_EV_GOLD,        /* Hit a gold mole. */
    APP_MOLE_EV_MISS,        /* Tapped a hole with nothing to hit. */
    APP_MOLE_EV_END,         /* Time is up. */
} app_mole_event_t;

typedef struct {
    uint8_t state;           /* app_mole_hole_state_t */
    bool gold;
    uint16_t stay_ms;        /* How long an UP mole stays. */
    int64_t since_ms;        /* When the current state began. */
} app_mole_hole_t;

typedef struct {
    app_mole_hole_t holes[APP_MOLE_HOLES];
    app_mole_phase_t phase;
    uint16_t score, best;
    uint16_t combo, max_combo;
    bool new_best;
    int64_t start_ms, end_ms, next_spawn_ms;
    int64_t hit_ms;          /* Last hit, for the score bump. */
    uint32_t rng;
} app_mole_t;

void app_mole_init(app_mole_t *mole, uint32_t seed);
/** Tap hole @p hole (0..8, row-major) or -1 outside the field. */
app_mole_event_t app_mole_tap(app_mole_t *mole, int hole, int64_t now_ms);
/** Drop a round in progress (the page was left); the best score stays. */
void app_mole_cancel(app_mole_t *mole);
/** Spawn, expire and end the round; call once per tick while the page is shown. */
app_mole_event_t app_mole_tick(app_mole_t *mole, int64_t now_ms);
/** Time left in the round (full before it starts, 0 when done). */
uint32_t app_mole_left_ms(const app_mole_t *mole, int64_t now_ms);
/** Visible height of the mole in @p hole, 0 (in the hole) .. 1 (fully up). */
float app_mole_height(const app_mole_t *mole, int hole, int64_t now_ms);
