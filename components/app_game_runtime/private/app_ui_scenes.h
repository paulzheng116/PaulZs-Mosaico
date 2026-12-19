// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Touch, motion and timing for the launcher tools (clock, pomodoro,
 * wooden fish, what-to-eat, dice, drum pads, Schulte grid, timer, Grok, water,
 * token usage, whack-a-mole, 2048, tilt maze) and the drink-water banner shown
 * over every scene. Pure apart from the haptic/sound/refresh requests it posts.
 * Single owner: the runtime loop. */
#include <stdbool.h>
#include <stdint.h>
#include "../../app_launcher/include/app_2048.h"
#include "../../app_launcher/include/app_dice.h"
#include "../../app_launcher/include/app_eat.h"
#include "../../app_launcher/include/app_fish.h"
#include "../../app_launcher/include/app_maze.h"
#include "../../app_launcher/include/app_mole.h"
#include "../../app_launcher/include/app_pomo.h"
#include "../../app_launcher/include/app_schulte.h"
#include "../../app_launcher/include/app_shell.h"
#include "../../app_launcher/include/app_timer.h"
#include "../../app_launcher/include/app_token.h"
#include "../../app_launcher/include/app_water.h"

typedef enum {
    UI_HAPTIC_NONE = 0,
    UI_HAPTIC_BUTTON,      /* Light confirmation. */
    UI_HAPTIC_KNOCK,       /* Wooden fish hit. */
    UI_HAPTIC_REEL,        /* One reel or dice step. */
    UI_HAPTIC_LAND,        /* Reel or dice stopped. */
    UI_HAPTIC_ALARM,       /* Pomodoro segment or countdown finished. */
    UI_HAPTIC_DRUM,        /* Pad hit. */
    UI_HAPTIC_MISS,        /* Wrong Schulte number. */
    UI_HAPTIC_NUDGE,       /* Drink-water reminder. */
    UI_HAPTIC_BUMP,        /* Maze ball hit a wall. */
} ui_haptic_t;

/* Sound cues; the device plays them only while the scene holds the speaker. */
typedef enum {
    UI_SOUND_NONE = 0,
    UI_SOUND_KNOCK,
    UI_SOUND_REEL_TICK,
    UI_SOUND_REEL_LAND,
    UI_SOUND_DICE_SHAKE,
    UI_SOUND_DICE_LAND,
    UI_SOUND_DRUM_KICK,    /* Pads in screen order from here. */
    UI_SOUND_DRUM_SNARE,
    UI_SOUND_DRUM_HAT,
    UI_SOUND_DRUM_CLAP,
    UI_SOUND_DRUM_TOM,
    UI_SOUND_DRUM_CRASH,
    UI_SOUND_TIMER_RING,
    UI_SOUND_MOLE_HIT,
    UI_SOUND_MOLE_GOLD,
    UI_SOUND_MOLE_END,
    UI_SOUND_2048_MERGE,
    UI_SOUND_2048_WIN,
    UI_SOUND_MAZE_GOAL,
    UI_SOUND_COUNT,
} ui_sound_t;

enum {
    UI_DRUM_PADS = UI_SOUND_DRUM_CRASH - UI_SOUND_DRUM_KICK + 1,
};

/* Grok chat as the device link (or the Host stand-in) reports it. */
typedef enum {
    UI_GROK_NO_WIFI = 0,
    UI_GROK_SEARCHING,     /* Looking for the Mac bridge on the LAN. */
    UI_GROK_READY,
    UI_GROK_LISTENING,     /* Finger down: the microphone streams to Grok. */
    UI_GROK_THINKING,      /* Released: waiting for the answer. */
    UI_GROK_SPEAKING,
    UI_GROK_ERROR,
} ui_grok_phase_t;

typedef enum {
    UI_GROK_ERR_NONE = 0,
    UI_GROK_ERR_FAILED,    /* Bridge or Grok failed this turn. */
    UI_GROK_ERR_NO_KEY,    /* The bridge has no xAI API key. */
    UI_GROK_ERR_QUOTA,     /* The bridge's daily minutes are used up. */
    UI_GROK_ERR_SHORT,     /* Released too soon to be speech. */
    UI_GROK_ERR_TIMEOUT,   /* No answer in time. */
    UI_GROK_ERR_SPEAKER,   /* The speaker could not open. */
    UI_GROK_ERR_NOT_PAIRED,/* The bridge serves another device. */
} ui_grok_error_t;

typedef struct {
    ui_grok_phase_t phase;
    ui_grok_error_t error;     /* Meaningful in UI_GROK_ERROR. */
    float level;               /* Voice level 0..1 while listening or speaking. */
} ui_grok_t;

typedef struct {
    app_pomo_t pomo;
    app_fish_t fish;
    app_eat_t eat;
    app_dice_t dice;
    app_schulte_t schulte;
    app_timer_t timer;
    app_water_t water;
    app_mole_t mole;
    app_2048_t g2048;
    app_maze_t maze;
    uint8_t token_view;        /* Token page tab: today, week, month. */
    int16_t swipe_x, swipe_y;  /* 2048: where the current gesture started... */
    bool swipe_used;           /* ...and whether it already moved the board. */
    int64_t fish_hit_ms;       /* Last knock, for the bounce/float animation. */
    uint32_t fish_hit_seq;
    int64_t eat_pull_ms;       /* Last spin start, for the lever animation. */
    int64_t drum_hit_ms[UI_DRUM_PADS];
    bool shake_armed;          /* Dice: re-armed once motion settles. */
    bool grok_hold;            /* Push-to-talk: finger down on the Grok page. */
    bool grok_talk;            /* Pet page: AI key pressed once to talk, again to send. */
    int64_t grok_note_ms;      /* Pet page: AI key pressed while Grok was not reachable. */
    ui_grok_t grok;            /* Written by the runtime every tick. */
    bool was_down;
    uint32_t haptic_seq;
    ui_haptic_t haptic;
    uint32_t sound_seq;
    ui_sound_t sound;
    uint32_t refresh_seq;      /* Clock page tap asks for a weather refresh. */
    uint32_t token_refresh_seq;   /* Token page tap asks for a fresh sample. */
} app_ui_scenes_t;

/** @p hour picks the first meal (-1 when the time is unknown). */
void app_ui_scenes_init(app_ui_scenes_t *ui, uint32_t seed, int hour, int64_t now_ms);
/** The shell switched to @p scene. */
void app_ui_scenes_enter(app_ui_scenes_t *ui, app_scene_t scene, int64_t now_ms);
/** Touch-down at (x, y) on the drink-water banner logs a cup; true if it hit
 * the banner (the whole gesture then belongs to it). */
bool app_ui_scenes_banner_press(app_ui_scenes_t *ui, int x, int y, int64_t now_ms);
/** Pointer sample forwarded by the shell for @p scene. */
void app_ui_scenes_pointer(app_ui_scenes_t *ui, app_scene_t scene, int x, int y,
                           bool pressed, int64_t now_ms);
/** Accelerometer sample in g (screen right, screen up, out of the screen). */
void app_ui_scenes_motion(app_ui_scenes_t *ui, app_scene_t scene, float ax, float ay, float az,
                          int64_t now_ms);
/** Advance timers once per tick; @p scene is on screen, @p clock may be invalid. */
void app_ui_scenes_tick(app_ui_scenes_t *ui, app_scene_t scene, const app_clock_t *clock, int64_t now_ms);
