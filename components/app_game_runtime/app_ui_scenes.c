// SPDX-License-Identifier: Apache-2.0
#include "private/app_ui_scenes.h"

#include <math.h>
#include <stdlib.h>
#include "private/app_ui_layout.h"

/* Dice shake (g). */
#define DICE_SHAKE_G 0.6f          /* |g| deviation that rolls the dice. */
#define DICE_REARM_G 0.25f
/* The accelerometer reports the push against gravity (+1 g out of the screen
 * when lying flat), so the ball rolls opposite to it. Flip a sign if the board
 * mounts the sensor differently. */
#define MAZE_RIGHT_SIGN (-1.0f)
#define MAZE_DOWN_SIGN 1.0f

static void haptic(app_ui_scenes_t *ui, ui_haptic_t kind)
{
    ui->haptic = kind;
    ++ui->haptic_seq;
}

static void sound(app_ui_scenes_t *ui, ui_sound_t cue)
{
    ui->sound = cue;
    ++ui->sound_seq;
}

static bool in_circle(int x, int y, int cx, int cy, int r)
{
    const int dx = x - cx;
    const int dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

static bool in_rect(int x, int y, int left, int top, int w, int h)
{
    return x >= left && x < left + w && y >= top && y < top + h;
}

/* Index of the chip under (x, y) in a centred chip row, -1 if none. */
static int chip_at(int x, int y, int top, int count, int width)
{
    for (int i = 0; i < count; ++i) {
        if (in_rect(x, y, ui_chip_left(count, width, i), top, width, UI_CHIP_H)) {
            return i;
        }
    }
    return -1;
}

void app_ui_scenes_init(app_ui_scenes_t *ui, uint32_t seed, int hour, int64_t now_ms)
{
    if (!ui) {
        return;
    }
    *ui = (app_ui_scenes_t) {.shake_armed = true};
    app_pomo_init(&ui->pomo);
    app_fish_init(&ui->fish);
    app_eat_init(&ui->eat, seed, hour);
    app_dice_init(&ui->dice, seed * 2654435761U);
    app_schulte_init(&ui->schulte, seed ^ 0x5bd1e995U);
    app_timer_init(&ui->timer);
    app_water_init(&ui->water, now_ms);
    app_mole_init(&ui->mole, seed ^ 0x27d4eb2fU);
    app_2048_init(&ui->g2048, seed ^ 0x165667b1U, now_ms);
    app_maze_init(&ui->maze, seed ^ 0x9e3779b9U, now_ms);
}

void app_ui_scenes_enter(app_ui_scenes_t *ui, app_scene_t scene, int64_t now_ms)
{
    if (!ui) {
        return;
    }
    if (scene == APP_SCENE_MAZE) {
        app_maze_resume(&ui->maze, now_ms);   /* Time away does not count. */
    } else if (scene == APP_SCENE_MOLE) {
        app_mole_cancel(&ui->mole);           /* A round left half-way starts over. */
    }
}

bool app_ui_scenes_banner_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    if (!ui || !ui->water.banner || !in_rect(x, y, UI_BANNER_X, UI_BANNER_Y, UI_BANNER_W, UI_BANNER_H)) {
        return false;
    }
    app_water_drink(&ui->water, now_ms);
    haptic(ui, UI_HAPTIC_BUTTON);
    return true;
}

static void pomo_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    app_pomo_event_t event = APP_POMO_EV_NONE;
    /* Buttons get a slightly larger target than they draw. */
    const int target = UI_POMO_BTN_R + 12;
    if (in_circle(x, y, UI_POMO_MINUS_X, UI_POMO_CY, target)) {
        event = app_pomo_step_length(&ui->pomo, -1, now_ms);
    } else if (in_circle(x, y, UI_POMO_PLUS_X, UI_POMO_CY, target)) {
        event = app_pomo_step_length(&ui->pomo, +1, now_ms);
    } else if (in_rect(x, y, UI_POMO_GIVEUP_X, UI_POMO_GIVEUP_Y, UI_POMO_GIVEUP_W, UI_POMO_GIVEUP_H)) {
        event = app_pomo_give_up(&ui->pomo, now_ms);
    } else if (in_circle(x, y, UI_POMO_CX, UI_POMO_CY, UI_POMO_DIAL_R)) {
        event = app_pomo_toggle(&ui->pomo, now_ms);
    }
    if (event != APP_POMO_EV_NONE) {
        haptic(ui, UI_HAPTIC_BUTTON);
    }
}

static void eat_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    const int meal = chip_at(x, y, UI_CHIP_Y, APP_EAT_MEALS, UI_EAT_CHIP_W);
    if (meal >= 0) {
        if (!ui->eat.spinning && ui->eat.meal != (app_eat_meal_t)meal) {
            app_eat_set_meal(&ui->eat, (app_eat_meal_t)meal);
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        return;
    }
    /* The reel and the lever both start a spin. */
    if (y > UI_CHIP_Y + UI_CHIP_H && app_eat_spin(&ui->eat, now_ms)) {
        ui->eat_pull_ms = now_ms;
        haptic(ui, UI_HAPTIC_BUTTON);
    }
}

static void dice_roll(app_ui_scenes_t *ui, int64_t now_ms)
{
    if (app_dice_roll(&ui->dice, now_ms)) {
        haptic(ui, UI_HAPTIC_BUTTON);
        sound(ui, UI_SOUND_DICE_SHAKE);
    }
}

static void dice_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    const int chip = chip_at(x, y, UI_CHIP_Y, APP_DICE_MAX, UI_DICE_CHIP_W);
    if (chip >= 0) {
        if (app_dice_set_count(&ui->dice, (uint8_t)(chip + 1))) {
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        return;
    }
    if (y > UI_CHIP_Y + UI_CHIP_H) {
        dice_roll(ui, now_ms);
    }
}

static void drum_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    for (int pad = 0; pad < UI_DRUM_PADS; ++pad) {
        const int left = UI_DRUM_X + (pad % UI_DRUM_COLS) * (UI_DRUM_W + UI_DRUM_GAP);
        const int top = UI_DRUM_Y + (pad / UI_DRUM_COLS) * (UI_DRUM_H + UI_DRUM_GAP);
        if (in_rect(x, y, left, top, UI_DRUM_W, UI_DRUM_H)) {
            ui->drum_hit_ms[pad] = now_ms;
            haptic(ui, UI_HAPTIC_DRUM);
            sound(ui, (ui_sound_t)(UI_SOUND_DRUM_KICK + pad));
            return;
        }
    }
}

static void schulte_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    int cell = -1;
    const int step = UI_SCHULTE_CELL + UI_SCHULTE_GAP;
    const int col = (x - UI_SCHULTE_X) / step;
    const int row = (y - UI_SCHULTE_Y) / step;
    if (x >= UI_SCHULTE_X && y >= UI_SCHULTE_Y && col < APP_SCHULTE_SIDE && row < APP_SCHULTE_SIDE) {
        cell = row * APP_SCHULTE_SIDE + col;   /* Gaps count as the cell before them. */
    }
    switch (app_schulte_tap(&ui->schulte, cell, now_ms)) {
    case APP_SCHULTE_EV_HIT: haptic(ui, UI_HAPTIC_REEL); break;
    case APP_SCHULTE_EV_MISS: haptic(ui, UI_HAPTIC_MISS); break;
    case APP_SCHULTE_EV_DONE: haptic(ui, UI_HAPTIC_LAND); break;
    case APP_SCHULTE_EV_NEW: haptic(ui, UI_HAPTIC_BUTTON); break;
    default: break;
    }
}

static void water_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    const int chip = chip_at(x, y, UI_CHIP_Y, APP_WATER_INTERVALS, UI_WATER_CHIP_W);
    if (chip >= 0) {
        if (app_water_set_interval(&ui->water, (uint8_t)chip, now_ms)) {
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        return;
    }
    if (in_rect(x, y, UI_WATER_UNDO_X, UI_WATER_UNDO_Y, UI_WATER_UNDO_W, UI_WATER_UNDO_H)) {
        if (app_water_undo(&ui->water, now_ms)) {
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        return;
    }
    if (in_rect(x, y, UI_WATER_GLASS_X, UI_WATER_GLASS_Y, UI_WATER_GLASS_W, UI_WATER_GLASS_H)) {
        app_water_drink(&ui->water, now_ms);
        haptic(ui, UI_HAPTIC_KNOCK);
    }
}

static void token_press(app_ui_scenes_t *ui, int x, int y)
{
    const int tab = chip_at(x, y, UI_CHIP_Y, APP_TOKEN_VIEWS, UI_TOKEN_CHIP_W);
    if (tab >= 0) {
        if (ui->token_view != tab) {
            ui->token_view = (uint8_t)tab;
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        return;
    }
    ++ui->token_refresh_seq;
    haptic(ui, UI_HAPTIC_BUTTON);
}

static void mole_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    int hole = -1;
    for (int i = 0; i < APP_MOLE_HOLES && hole < 0; ++i) {
        const int cx = UI_MOLE_X0 + (i % APP_MOLE_SIDE) * UI_MOLE_DX;
        const int rim = UI_MOLE_RIM0 + (i / APP_MOLE_SIDE) * UI_MOLE_DY;
        if (in_rect(x, y, cx - UI_MOLE_HIT_HALF_W, rim - UI_MOLE_HIT_ABOVE, 2 * UI_MOLE_HIT_HALF_W,
                    UI_MOLE_HIT_ABOVE + UI_MOLE_HIT_BELOW)) {
            hole = i;
        }
    }
    switch (app_mole_tap(&ui->mole, hole, now_ms)) {
    case APP_MOLE_EV_START: haptic(ui, UI_HAPTIC_BUTTON); break;
    case APP_MOLE_EV_HIT: haptic(ui, UI_HAPTIC_KNOCK); sound(ui, UI_SOUND_MOLE_HIT); break;
    case APP_MOLE_EV_GOLD: haptic(ui, UI_HAPTIC_LAND); sound(ui, UI_SOUND_MOLE_GOLD); break;
    default: break;
    }
}

static void g2048_move(app_ui_scenes_t *ui, app_2048_dir_t dir, int64_t now_ms)
{
    switch (app_2048_move(&ui->g2048, dir, now_ms)) {
    case APP_2048_EV_MOVE: haptic(ui, UI_HAPTIC_REEL); break;
    case APP_2048_EV_MERGE: haptic(ui, UI_HAPTIC_BUTTON); sound(ui, UI_SOUND_2048_MERGE); break;
    case APP_2048_EV_WIN: haptic(ui, UI_HAPTIC_LAND); sound(ui, UI_SOUND_2048_WIN); break;
    case APP_2048_EV_OVER: haptic(ui, UI_HAPTIC_MISS); break;
    default: break;
    }
}

/* Swipes move the board as soon as they pass UI_SWIPE_PX; a tap on the pill,
 * or anywhere once the game is over, starts a new game. */
static void g2048_pointer(app_ui_scenes_t *ui, int x, int y, bool press, bool pressed, int64_t now_ms)
{
    if (press) {
        ui->swipe_x = (int16_t)x;
        ui->swipe_y = (int16_t)y;
        ui->swipe_used = false;
        if (ui->g2048.over ||
                in_rect(x, y, UI_2048_NEW_X, UI_2048_NEW_Y, UI_2048_NEW_W, UI_2048_NEW_H)) {
            app_2048_new_game(&ui->g2048, now_ms);
            ui->swipe_used = true;
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        return;
    }
    if (!pressed || ui->swipe_used) {
        return;
    }
    const int dx = x - ui->swipe_x;
    const int dy = y - ui->swipe_y;
    if (dx * dx + dy * dy < UI_SWIPE_PX * UI_SWIPE_PX) {
        return;
    }
    ui->swipe_used = true;
    if (abs(dx) > abs(dy)) {
        g2048_move(ui, dx > 0 ? APP_2048_RIGHT : APP_2048_LEFT, now_ms);
    } else {
        g2048_move(ui, dy > 0 ? APP_2048_DOWN : APP_2048_UP, now_ms);
    }
}

static void timer_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms)
{
    app_timer_t *timer = &ui->timer;
    const int tab = chip_at(x, y, UI_CHIP_Y, APP_TIMER_MODES, UI_TIMER_TAB_W);
    if (tab >= 0) {
        if (timer->mode != (app_timer_mode_t)tab) {
            app_timer_set_mode(timer, (app_timer_mode_t)tab);
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        return;
    }
    const bool fresh = app_timer_fresh(timer, now_ms);
    if (timer->mode == APP_TIMER_COUNTDOWN && fresh) {
        const int preset = chip_at(x, y, UI_TIMER_PRESET_Y, APP_TIMER_PRESETS, UI_TIMER_PRESET_W);
        if (preset >= 0) {
            if (app_timer_set_preset(timer, (uint8_t)preset)) {
                haptic(ui, UI_HAPTIC_BUTTON);
            }
            return;
        }
    }
    if (!fresh && !app_timer_running(timer) &&
            in_rect(x, y, UI_TIMER_RESET_X, UI_TIMER_RESET_Y, UI_TIMER_RESET_W, UI_TIMER_RESET_H)) {
        app_timer_reset(timer);
        haptic(ui, UI_HAPTIC_BUTTON);
        return;
    }
    if (y >= UI_TIMER_TAP_TOP && y < UI_TIMER_TAP_BOTTOM) {
        app_timer_toggle(timer, now_ms);
        haptic(ui, UI_HAPTIC_BUTTON);
    }
}

void app_ui_scenes_pointer(app_ui_scenes_t *ui, app_scene_t scene, int x, int y,
                           bool pressed, int64_t now_ms)
{
    if (!ui) {
        return;
    }
    const bool press = pressed && !ui->was_down;
    ui->was_down = pressed;
    if (scene == APP_SCENE_GROK) {
        /* Push-to-talk: the whole page is the button, held until release. */
        if (press) {
            haptic(ui, UI_HAPTIC_BUTTON);
        }
        ui->grok_hold = pressed;
        return;
    }
    if (scene == APP_SCENE_2048) {
        g2048_pointer(ui, x, y, press, pressed, now_ms);
        return;
    }
    if (!press) {
        return;   /* The other tools act on touch-down for an immediate response. */
    }
    switch (scene) {
    case APP_SCENE_CLOCK:
        ++ui->refresh_seq;
        haptic(ui, UI_HAPTIC_BUTTON);
        break;
    case APP_SCENE_POMO:
        pomo_press(ui, x, y, now_ms);
        break;
    case APP_SCENE_FISH:
        app_fish_tap(&ui->fish, now_ms);
        ui->fish_hit_ms = now_ms;
        ++ui->fish_hit_seq;
        haptic(ui, UI_HAPTIC_KNOCK);
        sound(ui, UI_SOUND_KNOCK);
        break;
    case APP_SCENE_EAT:
        eat_press(ui, x, y, now_ms);
        break;
    case APP_SCENE_DICE:
        dice_press(ui, x, y, now_ms);
        break;
    case APP_SCENE_DRUM:
        drum_press(ui, x, y, now_ms);
        break;
    case APP_SCENE_SCHULTE:
        schulte_press(ui, x, y, now_ms);
        break;
    case APP_SCENE_TIMER:
        timer_press(ui, x, y, now_ms);
        break;
    case APP_SCENE_WATER:
        water_press(ui, x, y, now_ms);
        break;
    case APP_SCENE_TOKEN:
        token_press(ui, x, y);
        break;
    case APP_SCENE_MOLE:
        mole_press(ui, x, y, now_ms);
        break;
    default:
        break;
    }
}

void app_ui_scenes_motion(app_ui_scenes_t *ui, app_scene_t scene, float ax, float ay, float az,
                          int64_t now_ms)
{
    if (!ui) {
        return;
    }
    if (scene == APP_SCENE_MAZE) {
        app_maze_tilt(&ui->maze, MAZE_RIGHT_SIGN * ax, MAZE_DOWN_SIGN * ay);
    }
    /* One firm jolt rolls the dice; it re-arms once the device settles. */
    const float deviation = fabsf(sqrtf(ax * ax + ay * ay + az * az) - 1.0f);
    if (ui->shake_armed && deviation >= DICE_SHAKE_G) {
        ui->shake_armed = false;
        if (scene == APP_SCENE_DICE) {
            dice_roll(ui, now_ms);
        }
    } else if (deviation < DICE_REARM_G) {
        ui->shake_armed = true;
    }
}

static void games_tick(app_ui_scenes_t *ui, app_scene_t scene, int64_t now_ms)
{
    /* Games only run while someone can see them. */
    if (scene == APP_SCENE_MOLE && app_mole_tick(&ui->mole, now_ms) == APP_MOLE_EV_END) {
        haptic(ui, UI_HAPTIC_ALARM);
        sound(ui, UI_SOUND_MOLE_END);
    }
    if (scene != APP_SCENE_MAZE) {
        return;
    }
    switch (app_maze_tick(&ui->maze, now_ms)) {
    case APP_MAZE_EV_BUMP: haptic(ui, UI_HAPTIC_BUMP); break;
    case APP_MAZE_EV_GOAL: haptic(ui, UI_HAPTIC_LAND); sound(ui, UI_SOUND_MAZE_GOAL); break;
    default: break;
    }
}

void app_ui_scenes_tick(app_ui_scenes_t *ui, app_scene_t scene, const app_clock_t *clock, int64_t now_ms)
{
    if (!ui) {
        return;
    }
    if (app_water_tick(&ui->water, clock, now_ms) == APP_WATER_EV_REMIND) {
        haptic(ui, UI_HAPTIC_NUDGE);
    }
    games_tick(ui, scene, now_ms);
    const app_pomo_event_t pomo = app_pomo_tick(&ui->pomo, now_ms);
    if (pomo == APP_POMO_EV_FOCUS_DONE || pomo == APP_POMO_EV_BREAK_DONE) {
        haptic(ui, UI_HAPTIC_ALARM);
    }
    if (app_timer_tick(&ui->timer, now_ms) == APP_TIMER_EV_RING) {
        haptic(ui, UI_HAPTIC_ALARM);
        sound(ui, UI_SOUND_TIMER_RING);
    }
    const app_eat_event_t eat = app_eat_tick(&ui->eat, now_ms);
    if (eat == APP_EAT_EV_STEP) {
        haptic(ui, UI_HAPTIC_REEL);
        sound(ui, UI_SOUND_REEL_TICK);
    } else if (eat == APP_EAT_EV_LAND) {
        haptic(ui, UI_HAPTIC_LAND);
        sound(ui, UI_SOUND_REEL_LAND);
    }
    const app_dice_event_t dice = app_dice_tick(&ui->dice, now_ms);
    if (dice == APP_DICE_EV_STEP) {
        haptic(ui, UI_HAPTIC_REEL);
    } else if (dice == APP_DICE_EV_LAND) {
        haptic(ui, UI_HAPTIC_LAND);
        sound(ui, UI_SOUND_DICE_LAND);
    }
}
