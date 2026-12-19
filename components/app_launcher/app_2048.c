// SPDX-License-Identifier: Apache-2.0
#include "include/app_2048.h"

#include <stddef.h>

enum { FOUR_ONE_IN = 10 };   /* A new tile is a 4 one time in ten. */

static uint32_t next_random(app_2048_t *game)
{
    game->rng ^= game->rng << 13;
    game->rng ^= game->rng >> 17;
    game->rng ^= game->rng << 5;
    return game->rng;
}

static int spawn(app_2048_t *game)
{
    int empty[APP_2048_CELLS];
    int count = 0;
    for (int i = 0; i < APP_2048_CELLS; ++i) {
        if (!game->cell[i]) {
            empty[count++] = i;
        }
    }
    if (!count) {
        return -1;
    }
    const int cell = empty[next_random(game) % (uint32_t)count];
    game->cell[cell] = next_random(game) % FOUR_ONE_IN == 0 ? 2 : 1;
    return cell;
}

void app_2048_new_game(app_2048_t *game, int64_t now_ms)
{
    if (!game) {
        return;
    }
    for (int i = 0; i < APP_2048_CELLS; ++i) {
        game->cell[i] = 0;
    }
    game->score = 0;
    game->over = game->won = false;
    game->slide_count = 0;
    game->merged = 0;
    (void)spawn(game);
    game->spawned = (int8_t)spawn(game);
    game->move_ms = now_ms;
}

void app_2048_init(app_2048_t *game, uint32_t seed, int64_t now_ms)
{
    if (!game) {
        return;
    }
    *game = (app_2048_t) {.rng = seed ? seed : 0x1B873593U};
    app_2048_new_game(game, now_ms);
}

/* Cell index of position @p k (0 = the edge tiles slide towards) on line @p line. */
static int line_cell(app_2048_dir_t dir, int line, int k)
{
    const int last = APP_2048_SIDE - 1;
    switch (dir) {
    case APP_2048_LEFT: return line * APP_2048_SIDE + k;
    case APP_2048_RIGHT: return line * APP_2048_SIDE + (last - k);
    case APP_2048_UP: return k * APP_2048_SIDE + line;
    default: return (last - k) * APP_2048_SIDE + line;
    }
}

static bool can_move(const app_2048_t *game)
{
    for (int i = 0; i < APP_2048_CELLS; ++i) {
        const int col = i % APP_2048_SIDE;
        if (!game->cell[i] ||
                (col + 1 < APP_2048_SIDE && game->cell[i] == game->cell[i + 1]) ||
                (i + APP_2048_SIDE < APP_2048_CELLS && game->cell[i] == game->cell[i + APP_2048_SIDE])) {
            return true;
        }
    }
    return false;
}

/* Slide and merge one line; returns true if anything moved. */
static bool slide_line(app_2048_t *game, app_2048_dir_t dir, int line, uint8_t *out)
{
    bool moved = false;
    int dest = -1;              /* Position of the last placed tile. */
    bool dest_merged = true;    /* It may take one more equal tile only once. */
    for (int k = 0; k < APP_2048_SIDE; ++k) {
        const int from = line_cell(dir, line, k);
        const uint8_t exp = game->cell[from];
        if (!exp) {
            continue;
        }
        int to_k;
        if (dest >= 0 && !dest_merged && out[line_cell(dir, line, dest)] == exp) {
            to_k = dest;
            const int to = line_cell(dir, line, to_k);
            out[to] = (uint8_t)(exp + 1);
            game->score += 1U << out[to];
            game->merged |= (uint16_t)(1U << to);
            dest_merged = true;
        } else {
            to_k = ++dest;
            out[line_cell(dir, line, to_k)] = exp;
            dest_merged = false;
        }
        const int to = line_cell(dir, line, to_k);
        game->slides[game->slide_count++] = (app_2048_slide_t) {(int8_t)from, (int8_t)to, exp};
        moved = moved || to != from;
    }
    return moved;
}

app_2048_event_t app_2048_move(app_2048_t *game, app_2048_dir_t dir, int64_t now_ms)
{
    if (!game || game->over) {
        return APP_2048_EV_NONE;
    }
    uint8_t out[APP_2048_CELLS] = {0};
    const app_2048_t before = *game;
    game->slide_count = 0;
    game->merged = 0;
    bool moved = false;
    for (int line = 0; line < APP_2048_SIDE; ++line) {
        moved = slide_line(game, dir, line, out) || moved;
    }
    if (!moved) {
        *game = before;   /* Keep the previous animation record too. */
        return APP_2048_EV_NONE;
    }
    for (int i = 0; i < APP_2048_CELLS; ++i) {
        game->cell[i] = out[i];
    }
    if (game->score > game->best) {
        game->best = game->score;
    }
    game->spawned = (int8_t)spawn(game);
    game->move_ms = now_ms;
    bool reached = false;
    for (int i = 0; i < APP_2048_CELLS; ++i) {
        reached = reached || game->cell[i] >= APP_2048_WIN_EXP;
    }
    game->over = !can_move(game);
    if (reached && !game->won) {
        game->won = true;
        return APP_2048_EV_WIN;
    }
    if (game->over) {
        return APP_2048_EV_OVER;
    }
    return game->merged ? APP_2048_EV_MERGE : APP_2048_EV_MOVE;
}
