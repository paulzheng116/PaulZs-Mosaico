// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Launcher shell: lock screen, Home grid, scene switching and the bottom-edge
 * "go Home" swipe. Pure logic (no drawing, no hardware). Single owner: the runtime loop
 * calls every function; treat the struct fields as private. */
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    APP_SCENE_HOME = 0,
    APP_SCENE_PET,
    APP_SCENE_CLOCK,
    APP_SCENE_POMO,
    APP_SCENE_FISH,
    APP_SCENE_EAT,
    APP_SCENE_DICE,
    APP_SCENE_DRUM,
    APP_SCENE_SCHULTE,
    APP_SCENE_TIMER,
    APP_SCENE_GROK,                /* Push-to-talk voice chat (device + Mac bridge). */
    APP_SCENE_WATER,
    APP_SCENE_TOKEN,
    APP_SCENE_MOLE,
    APP_SCENE_2048,
    APP_SCENE_MAZE,
    APP_SCENE_LOCK,                /* Avatar + QR; swipe up from the bottom to unlock. */
    APP_SCENE_COUNT,
} app_scene_t;

/* Home layout in screen pixels (480x480 panel), shared with the renderer. */
enum {
    APP_SHELL_SCREEN_PX = 480,
    APP_SHELL_TILES = 15,
    APP_SHELL_TILES_PER_PAGE = 4,
    APP_SHELL_PAGES = (APP_SHELL_TILES + APP_SHELL_TILES_PER_PAGE - 1) / APP_SHELL_TILES_PER_PAGE,
    APP_SHELL_TILE_PX = 200,
    APP_SHELL_TILE_GAP_PX = 24,
    APP_SHELL_GRID_LEFT = (APP_SHELL_SCREEN_PX - 2 * APP_SHELL_TILE_PX - APP_SHELL_TILE_GAP_PX) / 2,
    APP_SHELL_GRID_TOP = 20,
    APP_SHELL_EDGE_ZONE_PX = 44,   /* Bottom strip where the go-Home swipe starts. */
    APP_SHELL_LOCK_ZONE_PX = 120,  /* Bottom strip where the unlock swipe starts. */
};

typedef enum {
    APP_SHELL_FEEDBACK_NONE = 0,
    APP_SHELL_FEEDBACK_OPEN,       /* A tile opened its scene. */
    APP_SHELL_FEEDBACK_HOME,       /* The edge swipe returned Home. */
    APP_SHELL_FEEDBACK_PAGE,       /* Home flipped a page. */
    APP_SHELL_FEEDBACK_UNLOCK,     /* The lock screen opened. */
} app_shell_feedback_t;

typedef enum {
    APP_SHELL_CONSUMED = 0,        /* The shell used this pointer sample. */
    APP_SHELL_FORWARD,             /* Deliver it to the current scene's content. */
} app_shell_route_t;

typedef struct {
    app_scene_t scene;
    float page_pos;                /* 0..PAGES-1; fractional while sliding/dragging. */
    int8_t pressed_tile;           /* Tile under a resting finger on Home, -1 none. */
    float edge_pull_px;            /* Travel of the current go-Home swipe, >= 0. */
    float lock_px;                 /* Lock layer raised this far; >= SCREEN_PX once gone. */
    uint32_t scene_seq;            /* Increments on every scene change. */
    uint32_t feedback_seq;         /* Increments with each new feedback event. */
    app_shell_feedback_t feedback;
} app_shell_snapshot_t;

typedef struct {
    app_scene_t scene;
    uint8_t page;
    float page_pos;
    float drag_px;
    bool down, edge, forward, home_drag, went_home;
    int16_t start_x, start_y, last_x, last_y;
    uint32_t start_ms;
    int8_t pressed_tile;
    float edge_pull_px;
    app_scene_t resume;            /* Scene the lock screen returns to. */
    bool lock_drag, unlocked;      /* Current gesture is an unlock swipe / has unlocked. */
    float lock_px;
    uint32_t idle_ms;              /* Time since the last touch. */
    uint32_t lock_ms;              /* Time the lock screen has been up untouched. */
    uint32_t scene_seq, feedback_seq;
    app_shell_feedback_t feedback;
} app_shell_t;

/** Start on @p first with Home on page 0 (the lock screen then resumes Home). */
void app_shell_init(app_shell_t *shell, app_scene_t first);
/** Route one primary-pointer sample (pressed=false is the release). */
app_shell_route_t app_shell_pointer(app_shell_t *shell, int x, int y, bool pressed, uint32_t now_ms);
/** Advance page-slide and lock animations by @p dt_ms; locks Home and the
 * interactive tools after a while without touches, and hands a lock screen
 * left alone to the moving pet (the static QR would mark the AMOLED). */
void app_shell_update(app_shell_t *shell, uint32_t dt_ms);
/** Show the lock screen; unlocking returns to the current scene. */
void app_shell_lock(app_shell_t *shell);
/** Show @p scene at once (a lock screen slides off over it) and count it as
 * activity; for the board key, which works from any page. */
void app_shell_summon(app_shell_t *shell, app_scene_t scene);
/** Switch scene directly (scenario/test entry). */
void app_shell_open(app_shell_t *shell, app_scene_t scene);
app_shell_snapshot_t app_shell_read(const app_shell_t *shell);
/** Scene opened by Home tile @p tile (0..TILES-1). */
app_scene_t app_shell_tile_scene(int tile);
/** Top-left of tile @p tile when Home rests on page @p page_pos (may be off-screen). */
void app_shell_tile_origin(int tile, float page_pos, float *x, float *y);
const char *app_shell_scene_name(app_scene_t scene);
