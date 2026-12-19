// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Frame timing for the Codex v2 pet rows. Private to app_game. */
#include <stdbool.h>
#include <stdint.h>
#include "../include/app_game.h"

enum { APP_GAME_LOOK_DIRECTIONS = 16 };

typedef struct {
    app_game_anim_t anim;
    uint8_t frame;
    uint32_t elapsed_us;
    uint16_t loops;     /**< Completed passes over the whole row. */
    bool hold;          /**< Freeze on the current frame (look poses). */
} app_game_anim_player_t;

/** Start anim from frame 0 (always restarts, even when already playing). */
void app_game_anim_start(app_game_anim_player_t *player, app_game_anim_t anim);
/** Start anim only when a different row is playing. */
void app_game_anim_ensure(app_game_anim_player_t *player, app_game_anim_t anim);
/** Show one fixed look pose (direction 0..15). */
void app_game_anim_hold_look(app_game_anim_player_t *player, uint8_t direction);
/** Advance by one tick; returns true when a full row pass just completed. */
bool app_game_anim_step(app_game_anim_player_t *player, uint32_t tick_us);
