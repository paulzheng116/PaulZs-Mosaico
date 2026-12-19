// SPDX-License-Identifier: Apache-2.0
#include "include/app_timer.h"

#include <stddef.h>

enum {
    DEFAULT_PRESET = 1,
    MS_PER_MIN = 60000,
    RINGS = 4,               /* Rings after reaching zero unless tapped. */
    RING_EVERY_MS = 3000,
};

static const uint8_t PRESET_MIN[APP_TIMER_PRESETS] = {1, 3, 5, 10};

static int64_t elapsed(const app_timer_clock_t *clock, int64_t now_ms)
{
    return clock->banked_ms + (clock->run ? now_ms - clock->since_ms : 0);
}

static int64_t countdown_ms(const app_timer_t *timer)
{
    return (int64_t)PRESET_MIN[timer->preset] * MS_PER_MIN;
}

void app_timer_init(app_timer_t *timer)
{
    if (timer) {
        *timer = (app_timer_t) {.preset = DEFAULT_PRESET};
    }
}

void app_timer_set_mode(app_timer_t *timer, app_timer_mode_t mode)
{
    if (timer && (unsigned)mode < APP_TIMER_MODES) {
        timer->mode = mode;
    }
}

bool app_timer_set_preset(app_timer_t *timer, uint8_t preset)
{
    if (!timer || preset >= APP_TIMER_PRESETS || timer->ringing) {
        return false;
    }
    const app_timer_clock_t *clock = &timer->clocks[APP_TIMER_COUNTDOWN];
    if (clock->run || clock->banked_ms) {
        return false;
    }
    timer->preset = preset;
    return true;
}

void app_timer_reset(app_timer_t *timer)
{
    if (!timer) {
        return;
    }
    timer->clocks[timer->mode] = (app_timer_clock_t) {0};
    if (timer->mode == APP_TIMER_COUNTDOWN) {
        timer->ringing = false;
    }
}

void app_timer_toggle(app_timer_t *timer, int64_t now_ms)
{
    if (!timer) {
        return;
    }
    if (timer->mode == APP_TIMER_COUNTDOWN && timer->ringing) {
        app_timer_reset(timer);
        return;
    }
    app_timer_clock_t *clock = &timer->clocks[timer->mode];
    if (clock->run) {
        clock->banked_ms = elapsed(clock, now_ms);
        clock->run = false;
    } else {
        clock->since_ms = now_ms;
        clock->run = true;
    }
}

app_timer_event_t app_timer_tick(app_timer_t *timer, int64_t now_ms)
{
    if (!timer) {
        return APP_TIMER_EV_NONE;
    }
    app_timer_clock_t *clock = &timer->clocks[APP_TIMER_COUNTDOWN];
    if (clock->run && elapsed(clock, now_ms) >= countdown_ms(timer)) {
        clock->run = false;
        clock->banked_ms = countdown_ms(timer);
        timer->ringing = true;
        timer->rings_left = RINGS;
        timer->next_ring_ms = now_ms;
    }
    if (timer->ringing && timer->rings_left && now_ms >= timer->next_ring_ms) {
        --timer->rings_left;
        timer->next_ring_ms = now_ms + RING_EVERY_MS;
        return APP_TIMER_EV_RING;
    }
    return APP_TIMER_EV_NONE;
}

int64_t app_timer_shown_ms(const app_timer_t *timer, int64_t now_ms)
{
    if (!timer) {
        return 0;
    }
    const int64_t spent = elapsed(&timer->clocks[timer->mode], now_ms);
    if (timer->mode == APP_TIMER_STOPWATCH) {
        return spent;
    }
    const int64_t left = countdown_ms(timer) - spent;
    return left > 0 ? left : 0;
}

bool app_timer_fresh(const app_timer_t *timer, int64_t now_ms)
{
    return timer && !timer->clocks[timer->mode].run && elapsed(&timer->clocks[timer->mode], now_ms) == 0 &&
           !(timer->mode == APP_TIMER_COUNTDOWN && timer->ringing);
}

bool app_timer_running(const app_timer_t *timer)
{
    return timer && timer->clocks[timer->mode].run;
}

uint8_t app_timer_preset_min(uint8_t preset)
{
    return preset < APP_TIMER_PRESETS ? PRESET_MIN[preset] : 0;
}
