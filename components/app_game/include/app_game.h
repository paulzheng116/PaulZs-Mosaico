// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Potato pet model: behaviour, mood, gestures and sound/motion reactions.
 * Pure C with no graphics or hardware dependency. One owning loop; no
 * concurrent or ISR access. Contracts: ../README.md. */
typedef struct app_game *app_game_handle_t;

typedef enum {
    APP_GAME_OK = 0,
    APP_GAME_INVALID_ARGUMENT,
    APP_GAME_NO_MEMORY,
} app_game_err_t;

/** Codex v2 pet atlas rows, kept in their original order and timing. */
typedef enum {
    APP_GAME_ANIM_IDLE = 0,
    APP_GAME_ANIM_RUN_RIGHT,
    APP_GAME_ANIM_RUN_LEFT,
    APP_GAME_ANIM_WAVING,
    APP_GAME_ANIM_JUMPING,
    APP_GAME_ANIM_FAILED,
    APP_GAME_ANIM_WAITING,
    APP_GAME_ANIM_BUSY,     /**< Codex "running": licking a paw, crouching, lying down. */
    APP_GAME_ANIM_REVIEW,
    APP_GAME_ANIM_LOOK,     /**< 16 look poses; frame 0 = up, clockwise in 22.5 degree steps. */
    APP_GAME_ANIM_COUNT
} app_game_anim_t;

/** What the pet is doing; also the priority order for interruptions. */
typedef enum {
    APP_GAME_MODE_IDLE = 0,
    APP_GAME_MODE_FIDGET,    /**< Self-play while nobody interacts. */
    APP_GAME_MODE_MISS_YOU,  /**< Lonely: asks for attention. */
    APP_GAME_MODE_TILT,      /**< Walks toward the low side of a tilted board. */
    APP_GAME_MODE_LISTEN,    /**< Somebody is talking. */
    APP_GAME_MODE_UPSET,     /**< Sustained loud noise. */
    APP_GAME_MODE_CHAT,      /**< Voice chat through the AI key (app_game_chat). */
    APP_GAME_MODE_GREET,     /**< Tapped: waves back. */
    APP_GAME_MODE_LOOK,      /**< Watches the finger. */
    APP_GAME_MODE_RUN,       /**< Swiped: runs across the screen. */
    APP_GAME_MODE_PETTED,    /**< Being stroked: purrs. */
    APP_GAME_MODE_STARTLED,  /**< Clap or sudden noise. */
    APP_GAME_MODE_DIZZY,     /**< Board was shaken. */
    APP_GAME_MODE_COUNT
} app_game_mode_t;

/** Voice chat the cat acts out; set by the adapter from the chat state. */
typedef enum {
    APP_GAME_CHAT_NONE = 0,
    APP_GAME_CHAT_LISTEN,    /**< Hearing you (`waiting`). */
    APP_GAME_CHAT_THINK,     /**< Waiting for the answer (`review`). */
    APP_GAME_CHAT_SPEAK,     /**< Answering (`waving`). */
    APP_GAME_CHAT_COUNT
} app_game_chat_t;

typedef enum {
    APP_GAME_HAPTIC_NONE = 0,
    APP_GAME_HAPTIC_TAP,
    APP_GAME_HAPTIC_STARTLE,
    APP_GAME_HAPTIC_DIZZY,
    APP_GAME_HAPTIC_NUDGE,
} app_game_haptic_t;

/** Screen layout shared by hit testing (model) and drawing (view).
 * Atlas cells are 208x208 and drawn at 2x; HEAD is measured in cell pixels. */
enum {
    APP_GAME_CELL_PX = 208,
    APP_GAME_SCALE = 2,
    APP_GAME_CAT_TOP = 56,
    APP_GAME_HEAD_CELL_X = 88,
    APP_GAME_HEAD_CELL_Y = 80,
};

typedef struct {
    uint16_t width;    /**< Viewport width in pixels, 1..65535. */
    uint16_t height;   /**< Viewport height in pixels, 1..65535. */
    uint16_t tick_hz;  /**< Fixed update rate, 1..1000. */
    uint32_t seed;     /**< Non-zero seed for idle behaviour; 0 selects a default. */
} app_game_config_t;

typedef struct {
    uint32_t tick;             /**< Update count, wraps modulo 2^32. */
    bool paused;
    app_game_mode_t mode;
    app_game_anim_t anim;
    uint8_t frame;             /**< Frame inside anim; LOOK uses the direction 0..15. */
    int16_t cat_x;             /**< Cat centre offset from screen centre, pixels. */
    uint8_t mood;              /**< 0..100. */
    bool purring;              /**< Continuous purr haptic requested. */
    uint32_t haptic_seq;       /**< Increments once per haptic event. */
    app_game_haptic_t haptic;  /**< Kind of the latest haptic event. */
    uint32_t heart_seq;        /**< Increments once per heart to spawn. */
    int16_t sound_floor_db;    /**< Adaptive ambient level, dBFS. */
    int16_t sound_above_db;    /**< Latest level above the floor, dB. */
} app_game_snapshot_t;

/** Copy config and create a caller-owned model; arguments must be non-NULL.
 * Clears *out_handle on failure. */
app_game_err_t app_game_create(const app_game_config_t *config, app_game_handle_t *out_handle);
/** Free the model and clear the handle. NULL pointer/handle is a no-op. */
void app_game_destroy(app_game_handle_t *handle);
/** Restore the initial pet state, keeping config. NULL is a no-op. */
void app_game_reset(app_game_handle_t handle);
/** Pausing stops ticks and ignores sensor input. NULL is a no-op. */
void app_game_set_paused(app_game_handle_t handle, bool paused);
/** Primary touch position in pixels and contact state. NULL is a no-op. */
void app_game_pointer(app_game_handle_t handle, int32_t x, int32_t y, bool pressed);
/** One accelerometer sample in g (x = screen right when held upright). */
void app_game_motion(app_game_handle_t handle, float ax, float ay, float az);
/** Latest microphone level in dBFS (-100..0); call once per tick before update. */
void app_game_sound(app_game_handle_t handle, float level_dbfs);
/** Current voice-chat state; NONE hands the cat back to its own modes.
 * Out-of-range values count as NONE. NULL is a no-op. */
void app_game_chat(app_game_handle_t handle, app_game_chat_t chat);
/** Advance one fixed tick unless paused. No rendering or hardware access. */
void app_game_update(app_game_handle_t handle);
/** Value snapshot on the owning loop; NULL returns all zeros. */
app_game_snapshot_t app_game_read(app_game_handle_t handle);
/** Stable lowercase names for logs and state JSON. */
const char *app_game_mode_name(app_game_mode_t mode);
const char *app_game_anim_name(app_game_anim_t anim);
/** Number of frames the atlas holds for anim (LOOK: 16). */
uint8_t app_game_anim_frames(app_game_anim_t anim);

#ifdef __cplusplus
}
#endif
