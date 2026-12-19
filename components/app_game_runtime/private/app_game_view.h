// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Potato renderer: atlas sprite, mood hearts and floating hearts.
 * Owned by the runtime loop; no hardware access. */
#include <stdbool.h>
#include <stdint.h>
#include "../../app_game/include/app_game.h"
#include "raylib_lite_raylib.h"
#include "raylib_lite_2d.h"

enum { APP_GAME_VIEW_MAX_FRAMES = 16, APP_GAME_VIEW_MAX_HEARTS = 10 };

typedef struct {
    bool alive;
    float x, y;
    float drift;
    uint16_t age;
} app_game_view_heart_t;

typedef struct {
    raylib_lite_atlas_t atlas;
    /* Copies: the engine's frame pointer is scratch storage reused per lookup. */
    raylib_lite_sprite_frame_t frames[APP_GAME_ANIM_COUNT][APP_GAME_VIEW_MAX_FRAMES];
    app_game_view_heart_t hearts[APP_GAME_VIEW_MAX_HEARTS];
    uint32_t heart_seq_seen;
    uint32_t rng;
} app_game_view_t;

/** Load the atlas and resolve every frame; 0 on success, -1 on a missing asset. */
int app_game_view_init(app_game_view_t *view);
void app_game_view_close(app_game_view_t *view);
/** Advance particles one fixed tick from the model snapshot. */
void app_game_view_step(app_game_view_t *view, const app_game_snapshot_t *state, uint16_t tick_hz);
/** Draw one frame inside BeginDrawing/EndDrawing. */
void app_game_view_draw(const app_game_view_t *view, const app_game_snapshot_t *state);
