// SPDX-License-Identifier: Apache-2.0
/* Original Codex v2 durations (hatch-pet references/animation-rows.md). */
#include "private/app_game_anim.h"

#include <stddef.h>

/* The look rows have no authored timing; a sweep uses one even step. */
enum { LOOK_SWEEP_MS = 90 };

static const uint16_t IDLE_MS[] = {280, 110, 110, 140, 140, 320};
static const uint16_t RUN_MS[] = {120, 120, 120, 120, 120, 120, 120, 220};
static const uint16_t WAVE_MS[] = {140, 140, 140, 280};
static const uint16_t JUMP_MS[] = {140, 140, 140, 140, 280};
static const uint16_t FAILED_MS[] = {140, 140, 140, 140, 140, 140, 140, 240};
static const uint16_t WAITING_MS[] = {150, 150, 150, 150, 150, 260};
static const uint16_t BUSY_MS[] = {120, 120, 120, 120, 120, 220};
static const uint16_t REVIEW_MS[] = {150, 150, 150, 150, 150, 280};

typedef struct {
    const char *name;
    const uint16_t *durations_ms;  /**< NULL: uniform LOOK_SWEEP_MS. */
    uint8_t frames;
} anim_row_t;

#define ROW(name, table) {name, table, (uint8_t)(sizeof(table) / sizeof((table)[0]))}

static const anim_row_t ROWS[APP_GAME_ANIM_COUNT] = {
    [APP_GAME_ANIM_IDLE] = ROW("idle", IDLE_MS),
    [APP_GAME_ANIM_RUN_RIGHT] = ROW("running-right", RUN_MS),
    [APP_GAME_ANIM_RUN_LEFT] = ROW("running-left", RUN_MS),
    [APP_GAME_ANIM_WAVING] = ROW("waving", WAVE_MS),
    [APP_GAME_ANIM_JUMPING] = ROW("jumping", JUMP_MS),
    [APP_GAME_ANIM_FAILED] = ROW("failed", FAILED_MS),
    [APP_GAME_ANIM_WAITING] = ROW("waiting", WAITING_MS),
    [APP_GAME_ANIM_BUSY] = ROW("running", BUSY_MS),
    [APP_GAME_ANIM_REVIEW] = ROW("review", REVIEW_MS),
    [APP_GAME_ANIM_LOOK] = {"look", NULL, APP_GAME_LOOK_DIRECTIONS},
};

const char *app_game_anim_name(app_game_anim_t anim)
{
    return (unsigned)anim < APP_GAME_ANIM_COUNT ? ROWS[anim].name : "unknown";
}

uint8_t app_game_anim_frames(app_game_anim_t anim)
{
    return (unsigned)anim < APP_GAME_ANIM_COUNT ? ROWS[anim].frames : 0;
}

static uint32_t frame_us(app_game_anim_t anim, uint8_t frame)
{
    const anim_row_t *row = &ROWS[anim];
    uint32_t ms = row->durations_ms ? row->durations_ms[frame] : LOOK_SWEEP_MS;
    return ms * 1000U;
}

void app_game_anim_start(app_game_anim_player_t *player, app_game_anim_t anim)
{
    if (!player || (unsigned)anim >= APP_GAME_ANIM_COUNT) {
        return;
    }
    *player = (app_game_anim_player_t) {
        .anim = anim
    };
}

void app_game_anim_ensure(app_game_anim_player_t *player, app_game_anim_t anim)
{
    if (player && (player->anim != anim || player->hold)) {
        app_game_anim_start(player, anim);
    }
}

void app_game_anim_hold_look(app_game_anim_player_t *player, uint8_t direction)
{
    if (!player) {
        return;
    }
    player->anim = APP_GAME_ANIM_LOOK;
    player->frame = (uint8_t)(direction % APP_GAME_LOOK_DIRECTIONS);
    player->elapsed_us = 0;
    player->loops = 0;
    player->hold = true;
}

bool app_game_anim_step(app_game_anim_player_t *player, uint32_t tick_us)
{
    if (!player || player->hold) {
        return false;
    }
    bool wrapped = false;
    player->elapsed_us += tick_us;
    uint32_t duration = frame_us(player->anim, player->frame);
    while (player->elapsed_us >= duration) {
        player->elapsed_us -= duration;
        if (++player->frame >= ROWS[player->anim].frames) {
            player->frame = 0;
            ++player->loops;
            wrapped = true;
        }
        duration = frame_us(player->anim, player->frame);
    }
    return wrapped;
}
