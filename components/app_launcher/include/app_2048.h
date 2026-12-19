// SPDX-License-Identifier: Apache-2.0
#pragma once
/* 2048 on a 4 x 4 board. Tiles hold exponents (1 = 2, 11 = 2048). Each move
 * records where every tile slid so the renderer can animate it. Reaching 2048
 * is announced once; play goes on. The best score lasts until power-off. */
#include <stdbool.h>
#include <stdint.h>

enum {
    APP_2048_SIDE = 4,
    APP_2048_CELLS = APP_2048_SIDE * APP_2048_SIDE,
    APP_2048_WIN_EXP = 11,
};

typedef enum {
    APP_2048_LEFT = 0,
    APP_2048_RIGHT,
    APP_2048_UP,
    APP_2048_DOWN,
} app_2048_dir_t;

typedef enum {
    APP_2048_EV_NONE = 0,    /* Nothing could move that way. */
    APP_2048_EV_MOVE,
    APP_2048_EV_MERGE,       /* At least one pair merged. */
    APP_2048_EV_WIN,         /* First 2048 tile. */
    APP_2048_EV_OVER,        /* The move filled the board with no merge left. */
} app_2048_event_t;

typedef struct {
    int8_t from, to;         /* Cell indexes, row-major. */
    uint8_t exp;             /* Exponent before any merge. */
} app_2048_slide_t;

typedef struct {
    uint8_t cell[APP_2048_CELLS];         /* Exponent, 0 = empty. */
    uint32_t score, best;
    bool over, won;
    app_2048_slide_t slides[APP_2048_CELLS];   /* Last move, for the animation. */
    uint8_t slide_count;
    uint16_t merged;                      /* Bit per cell that merged on the last move. */
    int8_t spawned;                       /* Cell of the new tile, -1 none. */
    int64_t move_ms;                      /* When the last move (or new game) happened. */
    uint32_t rng;
} app_2048_t;

void app_2048_init(app_2048_t *game, uint32_t seed, int64_t now_ms);
/** Clear the board and deal two tiles; the best score stays. */
void app_2048_new_game(app_2048_t *game, int64_t now_ms);
app_2048_event_t app_2048_move(app_2048_t *game, app_2048_dir_t dir, int64_t now_ms);
