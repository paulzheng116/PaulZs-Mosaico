// SPDX-License-Identifier: Apache-2.0
/* Potato's behaviour: chooses a mode from gestures, sound and motion, keeps a
 * mood value and drives the atlas animation. Single owner; no hardware. */
#include <stdlib.h>
#include "include/app_game.h"
#include "private/app_game_anim.h"
#include "private/app_game_sense.h"

/* Behaviour tuning: milliseconds, pixels per second and mood points. */
enum {
    DEFAULT_SEED = 0x5EED2026,
    MOOD_START = 60,
    MOOD_MAX = 100,
    FIDGET_MIN_MS = 6000,
    FIDGET_SPAN_MS = 8000,
    LONELY_AFTER_MS = 180000,
    LONELY_AFTER_SAD_MS = 90000,
    LONELY_REPEAT_MS = 120000,
    SAD_MOOD = 35,
    HAPPY_MOOD = 70,
    TAP_AWAY_LOOK_MS = 1000,
    PET_GRACE_MS = 400,
    HEART_EVERY_MS = 450,
    RUN_SPEED_PX_S = 300,
    TILT_SPEED_PX_S = 180,
    TILT_TARGET_PX = 60,
    RUN_EDGE_PX = 450,           /* Cat fully off screen at 2x. */
    DECAY_AFTER_MS = 60000,
};
#define MOOD_PET_PER_S (2.0f)
#define MOOD_TALK_PER_S (0.4f)
#define MOOD_DECAY_PER_MIN (1.0f)
#define MOOD_TAP (3.0f)
#define MOOD_CLAP (-2.0f)
#define MOOD_LOUD (-3.0f)
#define MOOD_SHAKE (-8.0f)

struct app_game {
    app_game_config_t config;
    uint32_t tick_us;
    uint32_t tick;
    bool paused;
    app_game_mode_t mode;
    uint16_t mode_loops;          /* One-shot modes end after this many passes. */
    app_game_anim_player_t player;
    float cat_x;
    int8_t run_dir;
    bool run_wrapped;
    float mood;
    uint32_t last_interaction;
    uint32_t next_fidget;
    uint32_t next_lonely;
    bool nudged;                  /* Vibrated once since the last interaction. */
    uint32_t look_until;
    int32_t look_x, look_y;
    uint32_t pet_until;
    uint32_t next_heart;
    uint32_t haptic_seq;
    app_game_haptic_t haptic;
    uint32_t heart_seq;
    uint32_t rng;
    app_game_touch_t touch;
    app_game_sound_t sound;
    app_game_motion_t motion;
    float level_db;
    app_game_chat_t chat;
    /* Events latched by input callbacks and consumed once by update. */
    bool ev_tap_cat, ev_shake, ev_clap, ev_too_loud;
    int8_t ev_swipe;
};

static const char *const MODE_NAMES[APP_GAME_MODE_COUNT] = {
    "idle", "fidget", "miss_you", "tilt", "listen", "upset",
    "chat", "greet", "look", "run", "petted", "startled", "dizzy",
};

const char *app_game_mode_name(app_game_mode_t mode)
{
    return (unsigned)mode < APP_GAME_MODE_COUNT ? MODE_NAMES[mode] : "unknown";
}

static uint32_t ticks(const app_game_handle_t game, uint32_t ms)
{
    return (ms * game->config.tick_hz + 999U) / 1000U;
}

static uint32_t next_random(app_game_handle_t game)
{
    uint32_t x = game->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    game->rng = x;
    return x;
}

static app_game_layout_t layout(const app_game_handle_t game)
{
    const int32_t center = game->config.width / 2 + (int32_t)game->cat_x;
    const int32_t cell_left = center - APP_GAME_CELL_PX * APP_GAME_SCALE / 2;
    return (app_game_layout_t) {
        .cat_center_x = center,
        .head_x = cell_left + APP_GAME_HEAD_CELL_X * APP_GAME_SCALE,
        .head_y = APP_GAME_CAT_TOP + APP_GAME_HEAD_CELL_Y * APP_GAME_SCALE,
    };
}

static void emit_haptic(app_game_handle_t game, app_game_haptic_t kind)
{
    game->haptic = kind;
    ++game->haptic_seq;
}

static void add_mood(app_game_handle_t game, float delta)
{
    game->mood += delta;
    if (game->mood < 0.0f) {
        game->mood = 0.0f;
    } else if (game->mood > (float)MOOD_MAX) {
        game->mood = (float)MOOD_MAX;
    }
}

static void touched(app_game_handle_t game)
{
    game->last_interaction = game->tick;
    game->nudged = false;
}

static void schedule_fidget(app_game_handle_t game)
{
    uint32_t ms = FIDGET_MIN_MS + next_random(game) % FIDGET_SPAN_MS;
    if (game->mood >= HAPPY_MOOD) {
        ms = ms * 7U / 10U;
    }
    game->next_fidget = game->tick + ticks(game, ms);
}

static void start_one_shot(app_game_handle_t game, app_game_anim_t anim, uint16_t loops)
{
    app_game_anim_start(&game->player, anim);
    game->mode_loops = loops;
}

static void start_fidget(app_game_handle_t game)
{
    const uint32_t roll = next_random(game) % 100U;
    if (game->mood >= HAPPY_MOOD) {
        if (roll < 30) {
            start_one_shot(game, APP_GAME_ANIM_BUSY, 1);
        } else if (roll < 55) {
            start_one_shot(game, APP_GAME_ANIM_REVIEW, 2);
        } else if (roll < 80) {
            start_one_shot(game, APP_GAME_ANIM_LOOK, 1);
        } else {
            start_one_shot(game, APP_GAME_ANIM_JUMPING, 1);
        }
    } else if (game->mood >= SAD_MOOD) {
        if (roll < 35) {
            start_one_shot(game, APP_GAME_ANIM_REVIEW, 2);
        } else if (roll < 70) {
            start_one_shot(game, APP_GAME_ANIM_LOOK, 1);
        } else {
            start_one_shot(game, APP_GAME_ANIM_BUSY, 1);
        }
    } else if (roll < 40) {
        start_one_shot(game, APP_GAME_ANIM_FAILED, 1);
    } else if (roll < 70) {
        start_one_shot(game, APP_GAME_ANIM_REVIEW, 2);
    } else {
        start_one_shot(game, APP_GAME_ANIM_LOOK, 1);
    }
}

static app_game_anim_t chat_anim(app_game_chat_t chat)
{
    switch (chat) {
    case APP_GAME_CHAT_THINK: return APP_GAME_ANIM_REVIEW;
    case APP_GAME_CHAT_SPEAK: return APP_GAME_ANIM_WAVING;
    default: return APP_GAME_ANIM_WAITING;
    }
}

static void enter_mode(app_game_handle_t game, app_game_mode_t mode)
{
    game->mode = mode;
    game->mode_loops = 0;
    switch (mode) {
    case APP_GAME_MODE_IDLE:
        app_game_anim_ensure(&game->player, APP_GAME_ANIM_IDLE);
        schedule_fidget(game);
        break;
    case APP_GAME_MODE_FIDGET:
        start_fidget(game);
        break;
    case APP_GAME_MODE_MISS_YOU:
        start_one_shot(game, APP_GAME_ANIM_WAITING, 3);
        if (!game->nudged) {
            emit_haptic(game, APP_GAME_HAPTIC_NUDGE);
            game->nudged = true;
        }
        game->next_lonely = game->tick + ticks(game, LONELY_REPEAT_MS);
        break;
    case APP_GAME_MODE_LISTEN:
        app_game_anim_ensure(&game->player, APP_GAME_ANIM_WAITING);
        break;
    case APP_GAME_MODE_CHAT:
        app_game_anim_ensure(&game->player, chat_anim(game->chat));
        break;
    case APP_GAME_MODE_UPSET:
        start_one_shot(game, APP_GAME_ANIM_FAILED, 1);
        add_mood(game, MOOD_LOUD);
        break;
    case APP_GAME_MODE_GREET:
        start_one_shot(game, APP_GAME_ANIM_WAVING, 2);
        emit_haptic(game, APP_GAME_HAPTIC_TAP);
        add_mood(game, MOOD_TAP);
        ++game->heart_seq;
        break;
    case APP_GAME_MODE_RUN:
        game->run_dir = game->ev_swipe;
        game->run_wrapped = false;
        app_game_anim_start(&game->player, game->run_dir > 0 ? APP_GAME_ANIM_RUN_RIGHT
                            : APP_GAME_ANIM_RUN_LEFT);
        break;
    case APP_GAME_MODE_PETTED:
        app_game_anim_start(&game->player, APP_GAME_ANIM_BUSY);
        game->next_heart = game->tick;
        break;
    case APP_GAME_MODE_STARTLED:
        start_one_shot(game, APP_GAME_ANIM_JUMPING, 1);
        emit_haptic(game, APP_GAME_HAPTIC_STARTLE);
        add_mood(game, MOOD_CLAP);
        break;
    case APP_GAME_MODE_DIZZY:
        start_one_shot(game, APP_GAME_ANIM_FAILED, 1);
        emit_haptic(game, APP_GAME_HAPTIC_DIZZY);
        add_mood(game, MOOD_SHAKE);
        break;
    case APP_GAME_MODE_TILT:
    case APP_GAME_MODE_LOOK:
    case APP_GAME_MODE_COUNT:
        break;
    }
}

static bool looking(const app_game_handle_t game)
{
    return (game->touch.down && game->touch.looking) || game->tick < game->look_until;
}

static bool petting(const app_game_handle_t game)
{
    return game->touch.petting || (game->mode == APP_GAME_MODE_PETTED &&
                                   game->tick < game->pet_until);
}

static bool mode_active(const app_game_handle_t game)
{
    switch (game->mode) {
    case APP_GAME_MODE_UPSET:
        /* Stay grumpy for as long as it is still noisy. */
        return game->player.loops < game->mode_loops || game->sound.loud_ticks > 0;
    case APP_GAME_MODE_FIDGET:
    case APP_GAME_MODE_MISS_YOU:
    case APP_GAME_MODE_GREET:
    case APP_GAME_MODE_STARTLED:
    case APP_GAME_MODE_DIZZY:
        return game->player.loops < game->mode_loops;
    case APP_GAME_MODE_RUN:
        return game->run_dir != 0;
    case APP_GAME_MODE_PETTED:
        return petting(game);
    case APP_GAME_MODE_LOOK:
        return looking(game);
    case APP_GAME_MODE_LISTEN:
        return game->sound.talking;
    case APP_GAME_MODE_CHAT:
        return game->chat != APP_GAME_CHAT_NONE;
    case APP_GAME_MODE_TILT:
        return game->motion.tilt != 0 || (int32_t)game->cat_x != 0;
    default:
        return false;
    }
}

static app_game_mode_t requested_mode(const app_game_handle_t game)
{
    app_game_mode_t want = APP_GAME_MODE_IDLE;
#define CONSIDER(condition, mode) do { if ((condition) && (mode) > want) want = (mode); } while (0)
    const uint32_t lonely_after = game->mood < SAD_MOOD ? LONELY_AFTER_SAD_MS : LONELY_AFTER_MS;
    const bool calm = game->mode <= APP_GAME_MODE_FIDGET;
    CONSIDER(game->ev_shake, APP_GAME_MODE_DIZZY);
    CONSIDER(game->ev_clap, APP_GAME_MODE_STARTLED);
    CONSIDER(petting(game), APP_GAME_MODE_PETTED);
    CONSIDER(game->ev_swipe != 0, APP_GAME_MODE_RUN);
    CONSIDER(looking(game), APP_GAME_MODE_LOOK);
    CONSIDER(game->ev_tap_cat, APP_GAME_MODE_GREET);
    CONSIDER(game->chat != APP_GAME_CHAT_NONE, APP_GAME_MODE_CHAT);
    CONSIDER(game->ev_too_loud, APP_GAME_MODE_UPSET);
    CONSIDER(game->sound.talking, APP_GAME_MODE_LISTEN);
    CONSIDER(game->motion.tilt != 0 || (int32_t)game->cat_x != 0, APP_GAME_MODE_TILT);
    CONSIDER(calm && game->tick - game->last_interaction >= ticks(game, lonely_after) &&
             game->tick >= game->next_lonely, APP_GAME_MODE_MISS_YOU);
    CONSIDER(game->mode == APP_GAME_MODE_IDLE && game->tick >= game->next_fidget,
             APP_GAME_MODE_FIDGET);
#undef CONSIDER
    return want;
}

static void move_toward(app_game_handle_t game, float target, uint32_t speed_px_s)
{
    const float step = (float)speed_px_s / (float)game->config.tick_hz;
    const float delta = target - game->cat_x;
    if (delta > step) {
        game->cat_x += step;
        app_game_anim_ensure(&game->player, APP_GAME_ANIM_RUN_RIGHT);
    } else if (delta < -step) {
        game->cat_x -= step;
        app_game_anim_ensure(&game->player, APP_GAME_ANIM_RUN_LEFT);
    } else {
        game->cat_x = target;
        app_game_anim_ensure(&game->player, APP_GAME_ANIM_IDLE);
    }
}

static void run_step(app_game_handle_t game)
{
    const float step = (float)RUN_SPEED_PX_S / (float)game->config.tick_hz;
    game->cat_x += step * game->run_dir;
    if (!game->run_wrapped && game->cat_x * game->run_dir >= RUN_EDGE_PX) {
        game->cat_x = (float)(-RUN_EDGE_PX * game->run_dir);
        game->run_wrapped = true;
    } else if (game->run_wrapped && game->cat_x * game->run_dir >= 0.0f) {
        game->cat_x = 0.0f;
        game->run_dir = 0;
    }
}

static void behave(app_game_handle_t game)
{
    switch (game->mode) {
    case APP_GAME_MODE_LOOK: {
        const app_game_layout_t where = layout(game);
        const bool live = game->touch.down && game->touch.looking;
        const int direction = app_game_look_direction(&where, live ? game->touch.x : game->look_x,
                                                      live ? game->touch.y : game->look_y);
        if (direction < 0) {
            app_game_anim_ensure(&game->player, APP_GAME_ANIM_IDLE);
        } else {
            app_game_anim_hold_look(&game->player, (uint8_t)direction);
        }
        break;
    }
    case APP_GAME_MODE_PETTED:
        if (game->touch.petting) {
            game->pet_until = game->tick + ticks(game, PET_GRACE_MS);
        }
        if (game->tick >= game->next_heart) {
            ++game->heart_seq;
            game->next_heart = game->tick + ticks(game, HEART_EVERY_MS);
        }
        add_mood(game, MOOD_PET_PER_S / (float)game->config.tick_hz);
        break;
    case APP_GAME_MODE_LISTEN:
        add_mood(game, MOOD_TALK_PER_S / (float)game->config.tick_hz);
        break;
    case APP_GAME_MODE_CHAT:
        app_game_anim_ensure(&game->player, chat_anim(game->chat));
        add_mood(game, MOOD_TALK_PER_S / (float)game->config.tick_hz);
        break;
    case APP_GAME_MODE_RUN:
        run_step(game);
        break;
    case APP_GAME_MODE_TILT:
        move_toward(game, (float)(game->motion.tilt * TILT_TARGET_PX), TILT_SPEED_PX_S);
        break;
    default:
        break;
    }
}

static void initialize_state(app_game_handle_t game)
{
    const app_game_config_t config = game->config;
    *game = (struct app_game) {
        .config = config,
        .tick_us = 1000000U / config.tick_hz,
        .mood = (float)MOOD_START,
        .rng = config.seed ? config.seed : DEFAULT_SEED,
    };
    enter_mode(game, APP_GAME_MODE_IDLE);
}

app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *out_handle)
{
    if (!out_handle) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    *out_handle = NULL;
    if (!config || !config->width || !config->height || !config->tick_hz || config->tick_hz > 1000) {
        return APP_GAME_INVALID_ARGUMENT;
    }
    app_game_handle_t game = calloc(1, sizeof(*game));
    if (!game) {
        return APP_GAME_NO_MEMORY;
    }
    game->config = *config;
    initialize_state(game);
    *out_handle = game;
    return APP_GAME_OK;
}

void app_game_destroy(app_game_handle_t *handle)
{
    if (handle) {
        free(*handle);
        *handle = NULL;
    }
}

void app_game_reset(app_game_handle_t game)
{
    if (game) {
        initialize_state(game);
    }
}

void app_game_chat(app_game_handle_t game, app_game_chat_t chat)
{
    if (game) {
        game->chat = (unsigned)chat < APP_GAME_CHAT_COUNT ? chat : APP_GAME_CHAT_NONE;
    }
}

void app_game_set_paused(app_game_handle_t game, bool paused)
{
    if (game) {
        game->paused = paused;
    }
}

void app_game_pointer(app_game_handle_t game, int32_t x, int32_t y, bool pressed)
{
    if (!game || game->paused) {
        return;
    }
    if (pressed) {
        touched(game);
    }
    const app_game_layout_t where = layout(game);
    switch (app_game_touch_feed(&game->touch, &where, x, y, pressed, game->tick,
                                game->config.tick_hz)) {
    case APP_GAME_TOUCH_TAP_CAT:
        game->ev_tap_cat = true;
        break;
    case APP_GAME_TOUCH_TAP_AWAY:
        game->look_x = x;
        game->look_y = y;
        game->look_until = game->tick + ticks(game, TAP_AWAY_LOOK_MS);
        break;
    case APP_GAME_TOUCH_SWIPE_LEFT:
        game->ev_swipe = -1;
        break;
    case APP_GAME_TOUCH_SWIPE_RIGHT:
        game->ev_swipe = 1;
        break;
    default:
        break;
    }
}

void app_game_motion(app_game_handle_t game, float ax, float ay, float az)
{
    if (!game || game->paused) {
        return;
    }
    if (app_game_motion_feed(&game->motion, ax, ay, az, game->tick, game->config.tick_hz)) {
        game->ev_shake = true;
        touched(game);
    }
}

void app_game_sound(app_game_handle_t game, float level_dbfs)
{
    if (game) {
        game->level_db = level_dbfs;
    }
}

void app_game_update(app_game_handle_t game)
{
    if (!game || game->paused) {
        return;
    }
    ++game->tick;
    app_game_touch_tick(&game->touch, game->tick, game->config.tick_hz);
    switch (app_game_sound_feed(&game->sound, game->level_db, game->tick, game->config.tick_hz)) {
    case APP_GAME_SOUND_CLAP:
        game->ev_clap = true;
        break;
    case APP_GAME_SOUND_TOO_LOUD:
        game->ev_too_loud = true;
        break;
    default:
        break;
    }
    if (game->sound.talking || game->motion.tilt != 0 || game->ev_clap || game->touch.down ||
            game->chat != APP_GAME_CHAT_NONE) {
        touched(game);
    }
    if (game->tick - game->last_interaction >= ticks(game, DECAY_AFTER_MS)) {
        add_mood(game, -MOOD_DECAY_PER_MIN / 60.0f / (float)game->config.tick_hz);
    }

    /* Higher priority interrupts; a finished mode hands over (or restarts a
     * repeated one-shot). Idle never re-enters itself, keeping its fidget timer. */
    const app_game_mode_t want = requested_mode(game);
    const bool active = mode_active(game);
    if (want > game->mode ||
            (!active && (want != game->mode || want != APP_GAME_MODE_IDLE))) {
        enter_mode(game, want);
    }
    game->ev_tap_cat = game->ev_shake = game->ev_clap = game->ev_too_loud = false;
    game->ev_swipe = 0;

    behave(game);
    (void)app_game_anim_step(&game->player, game->tick_us);
}

app_game_snapshot_t app_game_read(app_game_handle_t game)
{
    if (!game) {
        return (app_game_snapshot_t) {
            0
        };
    }
    return (app_game_snapshot_t) {
        .tick = game->tick,
        .paused = game->paused,
        .mode = game->mode,
        .anim = game->player.anim,
        .frame = game->player.frame,
        .cat_x = (int16_t)game->cat_x,
        .mood = (uint8_t)(game->mood + 0.5f),
        .purring = game->mode == APP_GAME_MODE_PETTED,
        .haptic_seq = game->haptic_seq,
        .haptic = game->haptic,
        .heart_seq = game->heart_seq,
        .sound_floor_db = (int16_t)game->sound.floor_db,
        .sound_above_db = (int16_t)game->sound.above_db,
    };
}
