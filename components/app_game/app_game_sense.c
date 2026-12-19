// SPDX-License-Identifier: Apache-2.0
#include "private/app_game_sense.h"

#include <math.h>
#include <stdlib.h>
#include "include/app_game.h"

/* Touch tuning (pixels, milliseconds). */
enum {
    HIT_HALF_WIDTH = 150,         /* Cat body half width at 2x. */
    HIT_TOP_OFFSET = 20 * APP_GAME_SCALE,
    TAP_MAX_MS = 300,
    TAP_MAX_TRAVEL = 24,
    SWIPE_MIN_DX = 100,
    SWIPE_MAX_MS = 500,
    STROKE_MIN_SEGMENT = 14,      /* A direction change counts after this run. */
    STROKE_REVERSALS = 2,
    STROKE_SHORT_REVERSALS = 1,
    STROKE_SHORT_PATH = 90,
    REST_TO_LOOK_MS = 500,        /* A finger resting on the cat becomes a look. */
    REST_TRAVEL = 24,
    STROKE_IDLE_MS = 1500,        /* Stroking stops after this long without motion. */
    LOOK_DEAD_ZONE = 46,
};

/* Sound tuning (dB). Field tuning happens on the device; see README. */
#define SOUND_FLOOR_MIN (-85.0f)
#define SOUND_FLOOR_MAX (-25.0f)
#define SOUND_TALK_ABOVE (9.0f)
#define SOUND_CLAP_ABOVE (26.0f)
#define SOUND_CLAP_RISE (18.0f)
#define SOUND_CLAP_MIN_DBFS (-24.0f)  /* Claps are much louder than nearby speech. */
#define SOUND_CLAP_DROP (12.0f)   /* A clap fades within CLAP_CONFIRM_TICKS; speech does not. */
#define SOUND_LOUD_DBFS (-14.0f)
enum {
    TALK_WINDOW_MASK = 0x0FFF,    /* Last 12 ticks. */
    TALK_MIN_BITS = 7,
    TALK_RELEASE_MS = 1000,
    CLAP_COOLDOWN_MS = 1500,
    CLAP_CONFIRM_TICKS = 2,
    LOUD_HOLD_MS = 1500,
};

/* Motion tuning (g). */
#define SHAKE_DEVIATION (0.9f)
#define SHAKE_RELEASE (0.5f)
#define TILT_ENTER (0.42f)
#define TILT_LEAVE (0.25f)
#define LATERAL_SMOOTHING (0.15f)
enum {
    SHAKE_SPIKES = 4,
    SHAKE_WINDOW_MS = 1000,
    SHAKE_COOLDOWN_MS = 2000,
    TILT_HOLD_MS = 500,
};

static uint32_t ms_to_ticks(uint32_t ms, uint16_t tick_hz)
{
    return (ms * tick_hz + 999U) / 1000U;
}

static bool on_cat(const app_game_layout_t *layout, int32_t x, int32_t y)
{
    const int32_t top = APP_GAME_CAT_TOP + HIT_TOP_OFFSET;
    const int32_t bottom = APP_GAME_CAT_TOP + APP_GAME_CELL_PX * APP_GAME_SCALE;
    return abs(x - layout->cat_center_x) <= HIT_HALF_WIDTH && y >= top && y <= bottom;
}

int app_game_look_direction(const app_game_layout_t *layout, int32_t x, int32_t y)
{
    const float dx = (float)(x - layout->head_x);
    const float dy = (float)(y - layout->head_y);
    if (dx * dx + dy * dy < (float)(LOOK_DEAD_ZONE * LOOK_DEAD_ZONE)) {
        return -1;
    }
    /* 0 degrees = up (12 o'clock), increasing clockwise as in the atlas. */
    float degrees = atan2f(dx, -dy) * (180.0f / 3.14159265f);
    if (degrees < 0.0f) {
        degrees += 360.0f;
    }
    return (int)((degrees + 11.25f) / 22.5f) % 16;
}

static void track_stroke(app_game_touch_t *touch, int32_t dx)
{
    if (dx == 0) {
        return;
    }
    const int8_t sign = dx > 0 ? 1 : -1;
    const uint16_t length = (uint16_t)abs(dx);
    if (touch->dir == 0 || touch->dir == sign) {
        touch->dir = sign;
        touch->segment = (uint16_t)(touch->segment + length);
        return;
    }
    if (touch->segment >= STROKE_MIN_SEGMENT && touch->reversals < UINT8_MAX) {
        ++touch->reversals;
    }
    touch->dir = sign;
    touch->segment = length;
}

app_game_touch_event_t app_game_touch_feed(app_game_touch_t *touch, const app_game_layout_t *layout,
                                           int32_t x, int32_t y, bool pressed, uint32_t now,
                                           uint16_t tick_hz)
{
    if (!touch || !layout) {
        return APP_GAME_TOUCH_NONE;
    }
    if (pressed && !touch->down) {
        *touch = (app_game_touch_t) {
            .down = true, .x0 = x, .y0 = y, .x = x, .y = y, .t0 = now, .last_move = now,
        };
        touch->on_cat = on_cat(layout, x, y);
        touch->looking = !touch->on_cat;
        return APP_GAME_TOUCH_NONE;
    }
    if (pressed) {
        const int32_t dx = x - touch->x;
        const int32_t dy = y - touch->y;
        const uint32_t step = (uint32_t)(abs(dx) + abs(dy));
        touch->path += step;
        if (step > 2) {
            touch->last_move = now;
        }
        track_stroke(touch, dx);
        touch->x = x;
        touch->y = y;
        if (touch->on_cat && !touch->petting &&
                (touch->reversals >= STROKE_REVERSALS ||
                 (touch->reversals >= STROKE_SHORT_REVERSALS && touch->path >= STROKE_SHORT_PATH))) {
            touch->petting = true;
            touch->looking = false;
        }
        return APP_GAME_TOUCH_NONE;
    }
    if (!touch->down) {
        return APP_GAME_TOUCH_NONE;
    }
    /* Release: classify the finished contact. */
    touch->x = x;
    touch->y = y;
    const bool was_petting = touch->petting;
    const uint32_t held = now - touch->t0;
    const int32_t dx = x - touch->x0;
    const int32_t dy = y - touch->y0;
    const uint32_t travel = touch->path;
    const bool tapped_cat = touch->on_cat;
    touch->down = false;
    touch->petting = false;
    touch->looking = false;
    if (was_petting) {
        return APP_GAME_TOUCH_NONE;
    }
    if (abs(dx) >= SWIPE_MIN_DX && abs(dx) > 2 * abs(dy) &&
            held <= ms_to_ticks(SWIPE_MAX_MS, tick_hz)) {
        return dx > 0 ? APP_GAME_TOUCH_SWIPE_RIGHT : APP_GAME_TOUCH_SWIPE_LEFT;
    }
    if (travel <= TAP_MAX_TRAVEL && held <= ms_to_ticks(TAP_MAX_MS, tick_hz)) {
        return tapped_cat ? APP_GAME_TOUCH_TAP_CAT : APP_GAME_TOUCH_TAP_AWAY;
    }
    return APP_GAME_TOUCH_NONE;
}

void app_game_touch_tick(app_game_touch_t *touch, uint32_t now, uint16_t tick_hz)
{
    if (!touch || !touch->down) {
        return;
    }
    if (touch->petting && now - touch->last_move >= ms_to_ticks(STROKE_IDLE_MS, tick_hz)) {
        touch->petting = false;
        touch->looking = true;
    }
    if (touch->on_cat && !touch->petting && !touch->looking &&
            now - touch->t0 >= ms_to_ticks(REST_TO_LOOK_MS, tick_hz) && touch->path <= REST_TRAVEL) {
        touch->looking = true;
    }
}

app_game_sound_event_t app_game_sound_feed(app_game_sound_t *sound, float level_db,
                                           uint32_t now, uint16_t tick_hz)
{
    if (!sound) {
        return APP_GAME_SOUND_NONE;
    }
    if (level_db < -100.0f) {
        level_db = -100.0f;
    } else if (level_db > 0.0f) {
        level_db = 0.0f;
    }
    if (!sound->primed) {
        sound->primed = true;
        sound->floor_db = level_db < SOUND_FLOOR_MIN ? SOUND_FLOOR_MIN : level_db;
        sound->previous_db = level_db;
    }
    float above = level_db - sound->floor_db;
    /* Follow quiet rooms quickly, rising noise slowly, speech almost never. */
    const float rate = above < 0.0f ? 0.08f : (above < 6.0f ? 0.01f : 0.0015f);
    sound->floor_db += (level_db - sound->floor_db) * rate;
    if (sound->floor_db < SOUND_FLOOR_MIN) {
        sound->floor_db = SOUND_FLOOR_MIN;
    } else if (sound->floor_db > SOUND_FLOOR_MAX) {
        sound->floor_db = SOUND_FLOOR_MAX;
    }
    above = level_db - sound->floor_db;
    sound->above_db = above;
    const float rise = level_db - sound->previous_db;
    sound->previous_db = level_db;

    sound->window = (uint16_t)((sound->window << 1) | (above >= SOUND_TALK_ABOVE ? 1U : 0U));
    unsigned bits = 0;
    for (uint16_t v = sound->window & TALK_WINDOW_MASK; v; v &= (uint16_t)(v - 1U)) {
        ++bits;
    }
    if (bits >= TALK_MIN_BITS) {
        sound->talking = true;
        sound->quiet_ticks = 0;
    } else if (sound->talking && ++sound->quiet_ticks >= ms_to_ticks(TALK_RELEASE_MS, tick_hz)) {
        sound->talking = false;
    }

    /* Count loud ticks up to the hold time (fires once on reaching it) and
     * drain twice as fast, so the pet recovers soon after the noise stops. */
    const uint32_t loud_hold = ms_to_ticks(LOUD_HOLD_MS, tick_hz);
    if (level_db >= SOUND_LOUD_DBFS) {
        if (sound->loud_ticks < loud_hold && ++sound->loud_ticks == loud_hold) {
            return APP_GAME_SOUND_TOO_LOUD;
        }
    } else {
        sound->loud_ticks = sound->loud_ticks > 2 ? (uint16_t)(sound->loud_ticks - 2) : 0;
    }
    if (sound->clap_pending) {
        if (sound->clap_peak_db - level_db >= SOUND_CLAP_DROP) {
            sound->clap_pending = false;
            sound->clap_ready_at = now + ms_to_ticks(CLAP_COOLDOWN_MS, tick_hz);
            return APP_GAME_SOUND_CLAP;
        }
        if (now >= sound->clap_deadline) {
            sound->clap_pending = false;
        } else if (level_db > sound->clap_peak_db) {
            sound->clap_peak_db = level_db;
        }
    } else if (above >= SOUND_CLAP_ABOVE && rise >= SOUND_CLAP_RISE &&
               level_db >= SOUND_CLAP_MIN_DBFS && now >= sound->clap_ready_at) {
        sound->clap_pending = true;
        sound->clap_peak_db = level_db;
        sound->clap_deadline = now + CLAP_CONFIRM_TICKS;
    }
    return APP_GAME_SOUND_NONE;
}

bool app_game_motion_feed(app_game_motion_t *motion, float ax, float ay, float az,
                          uint32_t now, uint16_t tick_hz)
{
    if (!motion) {
        return false;
    }
    if (!motion->primed) {
        motion->primed = true;
        motion->lateral = ax;
    }
    const float magnitude = sqrtf(ax * ax + ay * ay + az * az);
    const float deviation = fabsf(magnitude - 1.0f);
    bool shaken = false;
    if (!motion->spiking && deviation >= SHAKE_DEVIATION) {
        motion->spiking = true;
        motion->spikes[motion->spike_head] = now;
        motion->spike_head = (uint8_t)((motion->spike_head + 1U) % SHAKE_SPIKES);
        const uint32_t oldest = motion->spikes[motion->spike_head];
        if (oldest && now - oldest <= ms_to_ticks(SHAKE_WINDOW_MS, tick_hz) &&
                now >= motion->shake_ready_at) {
            shaken = true;
            motion->shake_ready_at = now + ms_to_ticks(SHAKE_COOLDOWN_MS, tick_hz);
            for (unsigned i = 0; i < SHAKE_SPIKES; ++i) {
                motion->spikes[i] = 0;
            }
        }
    } else if (motion->spiking && deviation <= SHAKE_RELEASE) {
        motion->spiking = false;
    }

    /* Tilt only from calm samples so shaking does not walk the cat around. */
    if (deviation < SHAKE_RELEASE) {
        motion->lateral += (ax - motion->lateral) * LATERAL_SMOOTHING;
    }
    int8_t wanted = motion->tilt;
    if (motion->lateral >= TILT_ENTER) {
        wanted = 1;
    } else if (motion->lateral <= -TILT_ENTER) {
        wanted = -1;
    } else if (fabsf(motion->lateral) <= TILT_LEAVE) {
        wanted = 0;
    }
    if (wanted != motion->tilt_candidate) {
        motion->tilt_candidate = wanted;
        motion->candidate_since = now;
    }
    if (motion->tilt_candidate != motion->tilt &&
            now - motion->candidate_since >= ms_to_ticks(TILT_HOLD_MS, tick_hz)) {
        motion->tilt = motion->tilt_candidate;
    }
    return shaken;
}
