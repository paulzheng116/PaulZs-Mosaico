// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Pomodoro timer, same rules as AI Passport: focus 15/25/45/60 min (default 25),
 * then a 5 min break that waits for a tap; break end returns to focus. Keeps
 * counting while another scene is shown. Times are monotonic milliseconds. */
#include <stdbool.h>
#include <stdint.h>

enum { APP_POMO_BREAK_MIN = 5, APP_POMO_DEFAULT_MIN = 25, APP_POMO_LENGTHS = 4 };

typedef enum { APP_POMO_FOCUS = 0, APP_POMO_BREAK } app_pomo_mode_t;

typedef enum {
    APP_POMO_EV_NONE = 0,
    APP_POMO_EV_START,       /* Started or resumed. */
    APP_POMO_EV_PAUSE,
    APP_POMO_EV_LENGTH,      /* Focus length changed. */
    APP_POMO_EV_GIVE_UP,     /* Dropped this round, back to a fresh focus. */
    APP_POMO_EV_FOCUS_DONE,  /* done +1, switched to break. */
    APP_POMO_EV_BREAK_DONE,  /* Back to focus. */
} app_pomo_event_t;

typedef struct {
    app_pomo_mode_t mode;
    uint8_t len_min;
    bool run;
    int64_t left_ms;         /* Remaining while paused / not started. */
    int64_t end_ms;          /* Deadline while running. */
    uint16_t done;           /* Focus rounds finished since boot. */
} app_pomo_t;

void app_pomo_init(app_pomo_t *pomo);
/** Tap on the dial: start, pause or resume. */
app_pomo_event_t app_pomo_toggle(app_pomo_t *pomo, int64_t now_ms);
/** Step focus length by @p dir (+1/-1); only while a fresh focus is shown. */
app_pomo_event_t app_pomo_step_length(app_pomo_t *pomo, int dir, int64_t now_ms);
/** Drop a paused, started round. */
app_pomo_event_t app_pomo_give_up(app_pomo_t *pomo, int64_t now_ms);
/** Finish the running segment when due; call every frame. */
app_pomo_event_t app_pomo_tick(app_pomo_t *pomo, int64_t now_ms);
int64_t app_pomo_left_ms(const app_pomo_t *pomo, int64_t now_ms);
int64_t app_pomo_full_ms(const app_pomo_t *pomo);
/** Not running and nothing elapsed yet. */
bool app_pomo_fresh(const app_pomo_t *pomo, int64_t now_ms);
