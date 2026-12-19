// SPDX-License-Identifier: Apache-2.0
#include "private/app_game_view.h"

#include <stdio.h>
#include <string.h>
#include "private/game_config.h"

/* Atlas frame names follow assets_src/potato_atlas.json: "<prefix>_<index>". */
static const char *const FRAME_PREFIX[APP_GAME_ANIM_COUNT] = {
    [APP_GAME_ANIM_IDLE] = "idle",
    [APP_GAME_ANIM_RUN_RIGHT] = "run_right",
    [APP_GAME_ANIM_RUN_LEFT] = "run_left",
    [APP_GAME_ANIM_WAVING] = "wave",
    [APP_GAME_ANIM_JUMPING] = "jump",
    [APP_GAME_ANIM_FAILED] = "failed",
    [APP_GAME_ANIM_WAITING] = "waiting",
    [APP_GAME_ANIM_BUSY] = "busy",
    [APP_GAME_ANIM_REVIEW] = "review",
    [APP_GAME_ANIM_LOOK] = "look",
};

enum {
    CAT_DRAW_PX = APP_GAME_CELL_PX * APP_GAME_SCALE,
    /* potato.atlas cells drop a black border from the 208 px game cell
     * (assets_src/prepare_potato_cells.py); draw them inset by it. */
    CAT_ATLAS_PX = 198,
    CAT_INSET_PX = (APP_GAME_CELL_PX - CAT_ATLAS_PX) / 2 * APP_GAME_SCALE,
    MOOD_HEARTS = 5,
    MOOD_POINTS_PER_HEART = 20,
    MOOD_Y = 34,
    MOOD_SPACING = 30,
    MOOD_RADIUS = 6,
    FLOAT_RADIUS = 9,
    FLOAT_LIFE_MS = 1300,
    FLOAT_RISE_PX_S = 70,
    FLOAT_SPREAD_PX = 90,
};

static const Color HEART_ON = {255, 92, 122, 255};
static const Color HEART_OFF = {70, 52, 58, 255};

static uint32_t fnv1a(const char *text)
{
    uint32_t hash = 2166136261U;
    for (; *text; ++text) {
        hash = (hash ^ (uint8_t)*text) * 16777619U;
    }
    return hash;
}

int app_game_view_init(app_game_view_t *view)
{
    if (!view) {
        return -1;
    }
    memset(view, 0, sizeof(*view));
    view->rng = 0xC0FFEEU;
    view->atlas = raylib_lite_atlas_load("potato.atlas");
    if (!view->atlas.texture.id) {
        return -1;
    }
    char name[24];
    for (int anim = 0; anim < APP_GAME_ANIM_COUNT; ++anim) {
        const uint8_t count = app_game_anim_frames((app_game_anim_t)anim);
        for (uint8_t i = 0; i < count && i < APP_GAME_VIEW_MAX_FRAMES; ++i) {
            snprintf(name, sizeof(name), "%s_%u", FRAME_PREFIX[anim], (unsigned)i);
            if (raylib_lite_atlas_get_frame_copy(view->atlas, fnv1a(name),
                                                 &view->frames[anim][i]) != RAYLIB_LITE_OK) {
                return -1;
            }
        }
    }
    return 0;
}

void app_game_view_close(app_game_view_t *view)
{
    if (view && view->atlas.texture.id) {
        raylib_lite_atlas_unload(view->atlas);
        memset(view, 0, sizeof(*view));
    }
}

static uint32_t next_random(app_game_view_t *view)
{
    view->rng ^= view->rng << 13;
    view->rng ^= view->rng >> 17;
    view->rng ^= view->rng << 5;
    return view->rng;
}

static void spawn_heart(app_game_view_t *view, const app_game_snapshot_t *state)
{
    for (int i = 0; i < APP_GAME_VIEW_MAX_HEARTS; ++i) {
        app_game_view_heart_t *heart = &view->hearts[i];
        if (heart->alive) {
            continue;
        }
        const float spread = (float)(next_random(view) % (2 * FLOAT_SPREAD_PX)) - FLOAT_SPREAD_PX;
        *heart = (app_game_view_heart_t) {
            .alive = true,
            .x = GAME_WIDTH / 2.0f + state->cat_x + spread,
            .y = APP_GAME_CAT_TOP + 70.0f + (float)(next_random(view) % 40U),
            .drift = (float)((int)(next_random(view) % 21U) - 10) / 10.0f,
        };
        return;
    }
}

void app_game_view_step(app_game_view_t *view, const app_game_snapshot_t *state, uint16_t tick_hz)
{
    if (!view || !state || !tick_hz) {
        return;
    }
    /* Spawn at most a few per tick so a long gap cannot flood the screen. */
    for (int spawned = 0; view->heart_seq_seen != state->heart_seq && spawned < 3; ++spawned) {
        ++view->heart_seq_seen;
        spawn_heart(view, state);
    }
    view->heart_seq_seen = state->heart_seq;
    const uint16_t life = (uint16_t)(FLOAT_LIFE_MS * tick_hz / 1000U);
    for (int i = 0; i < APP_GAME_VIEW_MAX_HEARTS; ++i) {
        app_game_view_heart_t *heart = &view->hearts[i];
        if (!heart->alive) {
            continue;
        }
        heart->y -= (float)FLOAT_RISE_PX_S / tick_hz;
        heart->x += heart->drift;
        if (++heart->age >= life) {
            heart->alive = false;
        }
    }
}

static void draw_heart(float cx, float cy, float r, Color color)
{
    DrawCircle((int)(cx - r * 0.55f), (int)(cy - r * 0.2f), r * 0.62f, color);
    DrawCircle((int)(cx + r * 0.55f), (int)(cy - r * 0.2f), r * 0.62f, color);
    DrawTriangle((Vector2) {cx - r * 1.12f, cy}, (Vector2) {cx, cy + r * 1.15f},
                 (Vector2) {cx + r * 1.12f, cy}, color);
}

static void draw_mood(uint8_t mood)
{
    const int lit = (mood + MOOD_POINTS_PER_HEART / 2) / MOOD_POINTS_PER_HEART;
    const float left = GAME_WIDTH / 2.0f - (MOOD_HEARTS - 1) * MOOD_SPACING / 2.0f;
    for (int i = 0; i < MOOD_HEARTS; ++i) {
        draw_heart(left + i * MOOD_SPACING, MOOD_Y, MOOD_RADIUS, i < lit ? HEART_ON : HEART_OFF);
    }
}

void app_game_view_draw(const app_game_view_t *view, const app_game_snapshot_t *state)
{
    ClearBackground(BLACK);
    if (!view || !state || (unsigned)state->anim >= APP_GAME_ANIM_COUNT) {
        return;
    }
    if (state->frame < app_game_anim_frames(state->anim)) {
        const raylib_lite_sprite_frame_t *frame = &view->frames[state->anim][state->frame];
        const float left = GAME_WIDTH / 2.0f + state->cat_x - CAT_DRAW_PX / 2.0f;
        const Rectangle dest = {left + CAT_INSET_PX, (float)(APP_GAME_CAT_TOP + CAT_INSET_PX),
                                (float)(CAT_ATLAS_PX * APP_GAME_SCALE), (float)(CAT_ATLAS_PX * APP_GAME_SCALE)};
        DrawTexturePro(view->atlas.texture, frame->source, dest, (Vector2) {0.0f, 0.0f}, 0.0f, WHITE);
    }
    draw_mood(state->mood);
    const float life = (float)FLOAT_LIFE_MS * GAME_TICK_HZ / 1000.0f;
    for (int i = 0; i < APP_GAME_VIEW_MAX_HEARTS; ++i) {
        const app_game_view_heart_t *heart = &view->hearts[i];
        if (!heart->alive) {
            continue;
        }
        Color color = HEART_ON;
        color.a = (uint8_t)(255.0f * (1.0f - heart->age / life));
        draw_heart(heart->x, heart->y, FLOAT_RADIUS, color);
    }
}
