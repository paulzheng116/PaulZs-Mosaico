// SPDX-License-Identifier: Apache-2.0
#include "include/app_maze.h"

#include <math.h>
#include <stddef.h>

enum {
    MAX_DT_MS = 50,              /* Longer gaps (a hidden page) do not jump the ball. */
    BUMP_GAP_MS = 120,
    ROOM_CELLS = APP_MAZE_MAX_ROOMS * APP_MAZE_MAX_ROOMS,
};
#define GRAVITY_BLOCKS 30.0f     /* Acceleration per g of tilt, blocks/s^2. */
#define DRAG_PER_S 1.2f
#define MAX_SPEED 10.0f
#define DEAD_ZONE_G 0.04f        /* Lying flat keeps the ball still. */
#define TILT_SMOOTHING 0.35f
#define STEP_BLOCKS 0.2f         /* Longest move per collision step. */
#define BOUNCE 0.25f
#define BUMP_SPEED 2.5f
#define GOAL_RADIUS 0.35f
#define EDGE_EPS 0.001f

static uint32_t next_random(app_maze_t *maze)
{
    maze->rng ^= maze->rng << 13;
    maze->rng ^= maze->rng >> 17;
    maze->rng ^= maze->rng << 5;
    return maze->rng;
}

/* Depth-first carve: rooms sit on odd blocks; knocking out the block between
 * two rooms joins them. Every room is reached exactly once (a perfect maze). */
static void carve(app_maze_t *maze)
{
    const int n = maze->rooms;
    for (int r = 0; r < maze->grid; ++r) {
        for (int c = 0; c < maze->grid; ++c) {
            maze->wall[r][c] = 1;
        }
    }
    bool seen[ROOM_CELLS] = {false};
    uint8_t stack[ROOM_CELLS];
    int depth = 0;
    stack[depth++] = 0;
    seen[0] = true;
    maze->wall[1][1] = 0;
    static const int8_t STEP[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};   /* (dr, dc) */
    while (depth > 0) {
        const int room = stack[depth - 1];
        const int row = room / n;
        const int col = room % n;
        int open[4];
        int count = 0;
        for (int d = 0; d < 4; ++d) {
            const int nr = row + STEP[d][0];
            const int nc = col + STEP[d][1];
            if (nr >= 0 && nr < n && nc >= 0 && nc < n && !seen[nr * n + nc]) {
                open[count++] = d;
            }
        }
        if (!count) {
            --depth;
            continue;
        }
        const int d = open[next_random(maze) % (uint32_t)count];
        const int nr = row + STEP[d][0];
        const int nc = col + STEP[d][1];
        maze->wall[2 * row + 1 + STEP[d][0]][2 * col + 1 + STEP[d][1]] = 0;
        maze->wall[2 * nr + 1][2 * nc + 1] = 0;
        seen[nr * n + nc] = true;
        stack[depth++] = (uint8_t)(nr * n + nc);
    }
}

static void start_level(app_maze_t *maze, uint16_t level, int64_t now_ms)
{
    const int rooms = APP_MAZE_MIN_ROOMS + level - 1;
    maze->level = level;
    maze->rooms = (uint8_t)(rooms < APP_MAZE_MAX_ROOMS ? rooms : APP_MAZE_MAX_ROOMS);
    maze->grid = (uint8_t)(2 * maze->rooms + 1);
    carve(maze);
    maze->x = maze->y = 1.5f;
    maze->vx = maze->vy = 0.0f;
    maze->won = false;
    maze->level_ms = maze->last_ms = now_ms;
}

void app_maze_init(app_maze_t *maze, uint32_t seed, int64_t now_ms)
{
    if (!maze) {
        return;
    }
    *maze = (app_maze_t) {.rng = seed ? seed : 0x85EBCA6BU};
    start_level(maze, 1, now_ms);
}

static float dead_zone(float g)
{
    return fabsf(g) < DEAD_ZONE_G ? 0.0f : g;
}

void app_maze_tilt(app_maze_t *maze, float right_g, float down_g)
{
    if (!maze || !isfinite(right_g) || !isfinite(down_g)) {
        return;
    }
    maze->gx += (dead_zone(right_g) - maze->gx) * TILT_SMOOTHING;
    maze->gy += (dead_zone(down_g) - maze->gy) * TILT_SMOOTHING;
}

void app_maze_resume(app_maze_t *maze, int64_t now_ms)
{
    if (!maze || maze->won) {
        return;
    }
    maze->level_ms += now_ms - maze->last_ms;
    maze->last_ms = now_ms;
    maze->vx = maze->vy = 0.0f;
}

static bool solid(const app_maze_t *maze, int row, int col)
{
    return row < 0 || col < 0 || row >= maze->grid || col >= maze->grid || maze->wall[row][col];
}

/* Move along one axis by @p delta, stopping at walls; returns the impact speed. */
static float move_axis(app_maze_t *maze, float delta, bool horizontal)
{
    const float h = APP_MAZE_BALL_HALF;
    float *pos = horizontal ? &maze->x : &maze->y;
    float *speed = horizontal ? &maze->vx : &maze->vy;
    const float across = horizontal ? maze->y : maze->x;
    const float next = *pos + delta;
    const int lead = (int)floorf(delta > 0.0f ? next + h : next - h);
    const int first = (int)floorf(across - h);
    const int last = (int)floorf(across + h - EDGE_EPS);
    for (int k = first; k <= last; ++k) {
        if (horizontal ? solid(maze, k, lead) : solid(maze, lead, k)) {
            *pos = delta > 0.0f ? (float)lead - h - EDGE_EPS : (float)(lead + 1) + h + EDGE_EPS;
            const float impact = fabsf(*speed);
            *speed = -*speed * BOUNCE;
            return impact;
        }
    }
    *pos = next;
    return 0.0f;
}

app_maze_event_t app_maze_tick(app_maze_t *maze, int64_t now_ms)
{
    if (!maze) {
        return APP_MAZE_EV_NONE;
    }
    int64_t dt_ms = now_ms - maze->last_ms;
    maze->last_ms = now_ms;
    if (maze->won) {
        if (now_ms - maze->won_ms >= APP_MAZE_WIN_MS) {
            start_level(maze, (uint16_t)(maze->level + 1), now_ms);
            return APP_MAZE_EV_NEXT;
        }
        return APP_MAZE_EV_NONE;
    }
    dt_ms = dt_ms < 0 ? 0 : dt_ms > MAX_DT_MS ? MAX_DT_MS : dt_ms;
    const float dt = (float)dt_ms / 1000.0f;
    maze->vx += maze->gx * GRAVITY_BLOCKS * dt;
    maze->vy += maze->gy * GRAVITY_BLOCKS * dt;
    const float keep = 1.0f - DRAG_PER_S * dt;
    maze->vx *= keep;
    maze->vy *= keep;
    const float speed = sqrtf(maze->vx * maze->vx + maze->vy * maze->vy);
    if (speed > MAX_SPEED) {
        maze->vx *= MAX_SPEED / speed;
        maze->vy *= MAX_SPEED / speed;
    }
    const int steps = 1 + (int)(speed * dt / STEP_BLOCKS);
    float impact = 0.0f;
    for (int i = 0; i < steps; ++i) {
        impact = fmaxf(impact, move_axis(maze, maze->vx * dt / (float)steps, true));
        impact = fmaxf(impact, move_axis(maze, maze->vy * dt / (float)steps, false));
    }
    const float goal = (float)maze->grid - 1.5f;
    if (fabsf(maze->x - goal) < GOAL_RADIUS && fabsf(maze->y - goal) < GOAL_RADIUS) {
        maze->won = true;
        maze->won_ms = now_ms;
        maze->x = maze->y = goal;
        maze->vx = maze->vy = 0.0f;
        return APP_MAZE_EV_GOAL;
    }
    if (impact >= BUMP_SPEED && now_ms - maze->bump_ms >= BUMP_GAP_MS) {
        maze->bump_ms = now_ms;
        return APP_MAZE_EV_BUMP;
    }
    return APP_MAZE_EV_NONE;
}

uint32_t app_maze_elapsed_ms(const app_maze_t *maze, int64_t now_ms)
{
    if (!maze) {
        return 0;
    }
    const int64_t end = maze->won ? maze->won_ms : now_ms;
    return end > maze->level_ms ? (uint32_t)(end - maze->level_ms) : 0;
}
