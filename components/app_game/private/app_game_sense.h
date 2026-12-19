// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Gesture, sound and motion detectors. Private to app_game; pure C.
 * Time is measured in model ticks so behaviour is replay-deterministic. */
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int32_t cat_center_x;  /**< Screen x of the cat centre. */
    int32_t head_x;        /**< Screen position of the head (look origin). */
    int32_t head_y;
} app_game_layout_t;

/* ---- Touch ---------------------------------------------------------------- */
typedef struct {
    bool down;
    bool on_cat;
    bool petting;
    bool looking;
    int32_t x0, y0, x, y;
    uint32_t t0;
    uint32_t last_move;
    uint32_t path;          /**< Travelled distance in pixels. */
    int8_t dir;             /**< Sign of the current horizontal stroke segment. */
    uint16_t segment;       /**< Length of the current segment. */
    uint8_t reversals;
} app_game_touch_t;

typedef enum {
    APP_GAME_TOUCH_NONE = 0,
    APP_GAME_TOUCH_TAP_CAT,
    APP_GAME_TOUCH_TAP_AWAY,
    APP_GAME_TOUCH_SWIPE_LEFT,
    APP_GAME_TOUCH_SWIPE_RIGHT,
} app_game_touch_event_t;

/** Feed one pointer sample; returns a discrete gesture finished by this sample. */
app_game_touch_event_t app_game_touch_feed(app_game_touch_t *touch, const app_game_layout_t *layout,
                                           int32_t x, int32_t y, bool pressed, uint32_t now,
                                           uint16_t tick_hz);
/** Per-tick housekeeping (stroke timeout, resting finger becomes a look). */
void app_game_touch_tick(app_game_touch_t *touch, uint32_t now, uint16_t tick_hz);
/** Look direction 0..15 from head to (x, y), or -1 inside the dead zone. */
int app_game_look_direction(const app_game_layout_t *layout, int32_t x, int32_t y);

/* ---- Sound ---------------------------------------------------------------- */
typedef struct {
    bool primed;
    bool talking;
    float floor_db;
    float previous_db;
    float above_db;
    uint16_t window;        /**< One bit per tick: above the talk threshold. */
    uint16_t quiet_ticks;
    uint16_t loud_ticks;
    bool clap_pending;      /**< Sharp rise seen; waiting for the fast decay. */
    float clap_peak_db;
    uint32_t clap_deadline;
    uint32_t clap_ready_at;
} app_game_sound_t;

typedef enum {
    APP_GAME_SOUND_NONE = 0,
    APP_GAME_SOUND_CLAP,
    APP_GAME_SOUND_TOO_LOUD,
} app_game_sound_event_t;

app_game_sound_event_t app_game_sound_feed(app_game_sound_t *sound, float level_db,
                                           uint32_t now, uint16_t tick_hz);

/* ---- Motion --------------------------------------------------------------- */
typedef struct {
    bool primed;
    bool spiking;
    float lateral;          /**< Low-passed x acceleration, g. */
    int8_t tilt;            /**< -1 left, 0 level, +1 right (debounced). */
    int8_t tilt_candidate;
    uint32_t candidate_since;
    uint32_t spikes[4];     /**< Ring of recent spike ticks. */
    uint8_t spike_head;
    uint32_t shake_ready_at;
} app_game_motion_t;

/** Feed one accelerometer sample; returns true when a shake was detected. */
bool app_game_motion_feed(app_game_motion_t *motion, float ax, float ay, float az,
                          uint32_t now, uint16_t tick_hz);
