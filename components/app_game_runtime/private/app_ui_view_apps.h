// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Scene renderers for the dice, drum pads, Schulte grid, timer, Grok and the
 * lock screen, plus the chip shared with the eat page (app_ui_view_apps.c); the
 * games (app_ui_view_games.c); water, token usage and the drink-water banner
 * (app_ui_view_info.c). Called from app_ui_view.c only; no state of their own. */
#include "app_ui_view.h"

/** Rounded chip with a centred small label; @p on fills it with @p accent. */
void ui_draw_chip(const app_ui_view_t *view, int left, int top, int width, const char *label, bool on,
                  Color accent);
void ui_draw_dice(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_drum(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_schulte(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_timer(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_grok(const app_ui_view_t *view, const app_ui_frame_t *frame);
/** Pet page: Grok status pill while an AI key conversation runs (from the overlay). */
void ui_draw_pet_chat(const app_ui_view_t *view, const app_ui_frame_t *frame);
/** Lock layer raised by frame->shell.lock_px (drawn from the overlay). */
void ui_draw_lock(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_mole(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_2048(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_maze(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_water(const app_ui_view_t *view, const app_ui_frame_t *frame);
void ui_draw_token(const app_ui_view_t *view, const app_ui_frame_t *frame);
/** Drink-water banner over any scene, the lock screen included (overlay). */
void ui_draw_water_banner(const app_ui_view_t *view, const app_ui_frame_t *frame);
