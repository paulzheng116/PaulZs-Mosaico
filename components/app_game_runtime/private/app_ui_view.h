// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Renderer for Home and the launcher tools, plus the home-bar/fade overlay
 * drawn over every scene. Owned by the runtime loop; no hardware access. */
#include <stdbool.h>
#include <stdint.h>
#include "../../app_launcher/include/app_shell.h"
#include "../../app_launcher/include/app_token.h"
#include "../../app_launcher/include/app_weather.h"
#include "app_ui_scenes.h"
#include "app_ui_text.h"

enum { UI_VIEW_FLOATS = 6 };

/* Everything one frame needs, gathered by the runtime. */
typedef struct {
    app_shell_snapshot_t shell;
    const app_ui_scenes_t *tools;
    app_clock_t clock;
    app_weather_t weather;
    app_net_state_t net;
    bool refreshing;           /* A weather request is in flight. */
    app_bridge_state_t bridge; /* Mac bridge for token usage. */
    uint32_t bridge_wait_s;    /* Seconds spent searching for it. */
    app_token_t token;
    int64_t now_ms;
} app_ui_frame_t;

typedef struct {
    bool alive;
    int8_t side;
    uint16_t age;
} app_ui_float_t;

typedef struct {
    ui_text_t text;
    raylib_lite_atlas_t icons;
    raylib_lite_sprite_frame_t potato_icon;
    raylib_lite_atlas_t lock;
    raylib_lite_sprite_frame_t avatar;
    uint32_t scene_seq_seen;
    uint16_t fade_ticks;
    uint32_t fish_seq_seen;
    int8_t next_side;
    app_ui_float_t floats[UI_VIEW_FLOATS];
} app_ui_view_t;

/** Load glyph, icon and lock-avatar atlases; 0 on success. */
int app_ui_view_init(app_ui_view_t *view);
void app_ui_view_close(app_ui_view_t *view);
/** Advance fades and floating text one fixed tick. */
void app_ui_view_step(app_ui_view_t *view, const app_ui_frame_t *frame, uint16_t tick_hz);
/** Draw Home or the current tool scene (not the pet). */
void app_ui_view_draw(const app_ui_view_t *view, const app_ui_frame_t *frame);
/** Home bar, scene fade and the lock layer; call last, over any scene. */
void app_ui_view_draw_overlay(const app_ui_view_t *view, const app_ui_frame_t *frame);
