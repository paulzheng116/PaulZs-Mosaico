// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Schulte grid: 1..25 shuffled on a 5x5 board, found in order against the
 * clock. Timing starts on the tap that finds 1; the best time lasts until
 * power-off. */
#include <stdbool.h>
#include <stdint.h>

enum { APP_SCHULTE_SIDE = 5, APP_SCHULTE_CELLS = APP_SCHULTE_SIDE * APP_SCHULTE_SIDE };

typedef enum {
    APP_SCHULTE_READY = 0,
    APP_SCHULTE_RUN,
    APP_SCHULTE_DONE,
} app_schulte_phase_t;

typedef enum {
    APP_SCHULTE_EV_NONE = 0,
    APP_SCHULTE_EV_HIT,      /* Found the next number. */
    APP_SCHULTE_EV_MISS,     /* Tapped a number out of order. */
    APP_SCHULTE_EV_DONE,     /* Found 25. */
    APP_SCHULTE_EV_NEW,      /* A finished board was reshuffled. */
} app_schulte_event_t;

typedef struct {
    uint8_t cells[APP_SCHULTE_CELLS];   /* Number in each cell, row-major. */
    uint8_t next;                       /* Number to find, 1..25 (26 when done). */
    app_schulte_phase_t phase;
    bool new_best;                      /* The finished run beat the best. */
    int8_t miss_cell;                   /* Last wrong cell, -1 none. */
    int64_t miss_ms;
    int64_t start_ms;
    int64_t end_ms;
    uint32_t best_ms;                   /* 0 until a run finishes. */
    uint32_t rng;
} app_schulte_t;

void app_schulte_init(app_schulte_t *grid, uint32_t seed);
/** Tap cell @p cell (0..24, row-major) or -1 for outside the board. */
app_schulte_event_t app_schulte_tap(app_schulte_t *grid, int cell, int64_t now_ms);
/** Time of the current or finished run, 0 before it starts. */
uint32_t app_schulte_elapsed_ms(const app_schulte_t *grid, int64_t now_ms);
