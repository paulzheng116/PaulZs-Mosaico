// SPDX-License-Identifier: Apache-2.0
#include "include/app_schulte.h"

#include <stddef.h>

static uint32_t next_random(app_schulte_t *grid)
{
    grid->rng ^= grid->rng << 13;
    grid->rng ^= grid->rng >> 17;
    grid->rng ^= grid->rng << 5;
    return grid->rng;
}

/* Fisher-Yates over 1..25. */
static void shuffle(app_schulte_t *grid)
{
    for (int i = 0; i < APP_SCHULTE_CELLS; ++i) {
        grid->cells[i] = (uint8_t)(i + 1);
    }
    for (int i = APP_SCHULTE_CELLS - 1; i > 0; --i) {
        const int j = (int)(next_random(grid) % (uint32_t)(i + 1));
        const uint8_t swap = grid->cells[i];
        grid->cells[i] = grid->cells[j];
        grid->cells[j] = swap;
    }
    grid->next = 1;
    grid->phase = APP_SCHULTE_READY;
    grid->new_best = false;
    grid->miss_cell = -1;
}

void app_schulte_init(app_schulte_t *grid, uint32_t seed)
{
    if (!grid) {
        return;
    }
    *grid = (app_schulte_t) {.rng = seed ? seed : 0x2545F491U};
    shuffle(grid);
}

app_schulte_event_t app_schulte_tap(app_schulte_t *grid, int cell, int64_t now_ms)
{
    if (!grid) {
        return APP_SCHULTE_EV_NONE;
    }
    if (grid->phase == APP_SCHULTE_DONE) {
        shuffle(grid);
        return APP_SCHULTE_EV_NEW;
    }
    if (cell < 0 || cell >= APP_SCHULTE_CELLS) {
        return APP_SCHULTE_EV_NONE;
    }
    if (grid->cells[cell] < grid->next) {
        return APP_SCHULTE_EV_NONE;   /* Already found: tapping it again is harmless. */
    }
    if (grid->cells[cell] != grid->next) {
        grid->miss_cell = (int8_t)cell;
        grid->miss_ms = now_ms;
        return APP_SCHULTE_EV_MISS;
    }
    if (grid->phase == APP_SCHULTE_READY) {
        grid->phase = APP_SCHULTE_RUN;
        grid->start_ms = now_ms;
    }
    grid->miss_cell = -1;
    if (++grid->next <= APP_SCHULTE_CELLS) {
        return APP_SCHULTE_EV_HIT;
    }
    grid->phase = APP_SCHULTE_DONE;
    grid->end_ms = now_ms;
    const uint32_t spent = (uint32_t)(now_ms - grid->start_ms);
    grid->new_best = !grid->best_ms || spent < grid->best_ms;
    if (grid->new_best) {
        grid->best_ms = spent;
    }
    return APP_SCHULTE_EV_DONE;
}

uint32_t app_schulte_elapsed_ms(const app_schulte_t *grid, int64_t now_ms)
{
    if (!grid || grid->phase == APP_SCHULTE_READY) {
        return 0;
    }
    const int64_t end = grid->phase == APP_SCHULTE_DONE ? grid->end_ms : now_ms;
    return (uint32_t)(end - grid->start_ms);
}
