// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Tilt maze: roll a ball from the top-left room to the hole in the
 * bottom-right one. Each level is a fresh random maze, one room wider than the
 * last up to APP_MAZE_MAX_ROOMS. Distances are in blocks (one wall or corridor
 * square), so the feel stays the same as the maze grows. */
#include <stdbool.h>
#include <stdint.h>

enum {
    APP_MAZE_MIN_ROOMS = 5,
    APP_MAZE_MAX_ROOMS = 9,
    APP_MAZE_MAX_GRID = 2 * APP_MAZE_MAX_ROOMS + 1,
    APP_MAZE_WIN_MS = 1400,      /* Celebration before the next level. */
};
#define APP_MAZE_BALL_HALF 0.32f /* Half the ball's side, in blocks. */

typedef enum {
    APP_MAZE_EV_NONE = 0,
    APP_MAZE_EV_BUMP,            /* Hit a wall hard enough to feel. */
    APP_MAZE_EV_GOAL,            /* Dropped into the hole. */
    APP_MAZE_EV_NEXT,            /* A new level started. */
} app_maze_event_t;

typedef struct {
    uint8_t rooms;               /* Rooms per side. */
    uint8_t grid;                /* Blocks per side: 2 * rooms + 1. */
    uint8_t wall[APP_MAZE_MAX_GRID][APP_MAZE_MAX_GRID];   /* [row][col], 1 = wall. */
    float x, y, vx, vy;          /* Ball centre and speed, blocks and blocks/s. */
    float gx, gy;                /* Smoothed tilt towards screen right / down, in g. */
    uint16_t level;              /* 1-based. */
    bool won;
    int64_t level_ms, won_ms, last_ms, bump_ms;
    uint32_t rng;
} app_maze_t;

void app_maze_init(app_maze_t *maze, uint32_t seed, int64_t now_ms);
/** Tilt in g: how strongly gravity pulls towards the screen's right and bottom. */
void app_maze_tilt(app_maze_t *maze, float right_g, float down_g);
/** Restart the timer when the page opens, so time spent elsewhere does not count. */
void app_maze_resume(app_maze_t *maze, int64_t now_ms);
app_maze_event_t app_maze_tick(app_maze_t *maze, int64_t now_ms);
/** Time on the current level (frozen once the ball is in the hole). */
uint32_t app_maze_elapsed_ms(const app_maze_t *maze, int64_t now_ms);
