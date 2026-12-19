// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Timer page: a countdown with minute presets and a stopwatch. Both clocks
 * keep running while the other tab or another scene is shown; a finished
 * countdown rings a few times until it is tapped. */
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    APP_TIMER_COUNTDOWN = 0,
    APP_TIMER_STOPWATCH,
    APP_TIMER_MODES,
} app_timer_mode_t;

typedef enum {
    APP_TIMER_EV_NONE = 0,
    APP_TIMER_EV_RING,       /* Countdown at zero: ring now (repeats while ringing). */
} app_timer_event_t;

enum { APP_TIMER_PRESETS = 4 };

typedef struct {
    bool run;
    int64_t banked_ms;       /* Elapsed before the current run. */
    int64_t since_ms;        /* Start of the current run. */
} app_timer_clock_t;

typedef struct {
    app_timer_mode_t mode;   /* Tab on screen. */
    uint8_t preset;          /* Countdown length, index into the presets. */
    app_timer_clock_t clocks[APP_TIMER_MODES];
    bool ringing;
    uint8_t rings_left;
    int64_t next_ring_ms;
} app_timer_t;

void app_timer_init(app_timer_t *timer);
void app_timer_set_mode(app_timer_t *timer, app_timer_mode_t mode);
/** Pick a countdown length; ignored while that countdown is running or paused. */
bool app_timer_set_preset(app_timer_t *timer, uint8_t preset);
/** Start or pause the shown clock; a ringing countdown is silenced and reset. */
void app_timer_toggle(app_timer_t *timer, int64_t now_ms);
/** Zero the shown clock and stop it. */
void app_timer_reset(app_timer_t *timer);
app_timer_event_t app_timer_tick(app_timer_t *timer, int64_t now_ms);
/** Countdown remaining or stopwatch elapsed for the shown tab, in ms. */
int64_t app_timer_shown_ms(const app_timer_t *timer, int64_t now_ms);
/** The shown clock is at its start (nothing run yet). */
bool app_timer_fresh(const app_timer_t *timer, int64_t now_ms);
bool app_timer_running(const app_timer_t *timer);
uint8_t app_timer_preset_min(uint8_t preset);
