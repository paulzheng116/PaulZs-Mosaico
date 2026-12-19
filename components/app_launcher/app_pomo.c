// SPDX-License-Identifier: Apache-2.0
#include "include/app_pomo.h"

#include <stddef.h>

#define MS_PER_MIN 60000LL

static const uint8_t LENGTHS[APP_POMO_LENGTHS] = {15, 25, 45, 60};

int64_t app_pomo_full_ms(const app_pomo_t *pomo)
{
    if (!pomo) {
        return 0;
    }
    return (pomo->mode == APP_POMO_BREAK ? APP_POMO_BREAK_MIN : pomo->len_min) * MS_PER_MIN;
}

static void reset_segment(app_pomo_t *pomo, app_pomo_mode_t mode)
{
    pomo->mode = mode;
    pomo->run = false;
    pomo->left_ms = app_pomo_full_ms(pomo);
    pomo->end_ms = 0;
}

void app_pomo_init(app_pomo_t *pomo)
{
    if (!pomo) {
        return;
    }
    *pomo = (app_pomo_t) {.len_min = APP_POMO_DEFAULT_MIN};
    reset_segment(pomo, APP_POMO_FOCUS);
}

int64_t app_pomo_left_ms(const app_pomo_t *pomo, int64_t now_ms)
{
    if (!pomo) {
        return 0;
    }
    if (!pomo->run) {
        return pomo->left_ms;
    }
    const int64_t left = pomo->end_ms - now_ms;
    return left > 0 ? left : 0;
}

bool app_pomo_fresh(const app_pomo_t *pomo, int64_t now_ms)
{
    return pomo && !pomo->run && app_pomo_left_ms(pomo, now_ms) == app_pomo_full_ms(pomo);
}

app_pomo_event_t app_pomo_toggle(app_pomo_t *pomo, int64_t now_ms)
{
    if (!pomo) {
        return APP_POMO_EV_NONE;
    }
    if (pomo->run) {
        pomo->left_ms = app_pomo_left_ms(pomo, now_ms);
        pomo->run = false;
        return APP_POMO_EV_PAUSE;
    }
    pomo->end_ms = now_ms + pomo->left_ms;
    pomo->run = true;
    return APP_POMO_EV_START;
}

app_pomo_event_t app_pomo_step_length(app_pomo_t *pomo, int dir, int64_t now_ms)
{
    if (!pomo || pomo->mode != APP_POMO_FOCUS || !app_pomo_fresh(pomo, now_ms) || !dir) {
        return APP_POMO_EV_NONE;
    }
    size_t index = 0;
    while (index + 1 < APP_POMO_LENGTHS && LENGTHS[index] != pomo->len_min) {
        ++index;
    }
    if (dir > 0 && index + 1 < APP_POMO_LENGTHS) {
        ++index;
    } else if (dir < 0 && index > 0) {
        --index;
    } else {
        return APP_POMO_EV_NONE;
    }
    pomo->len_min = LENGTHS[index];
    reset_segment(pomo, APP_POMO_FOCUS);
    return APP_POMO_EV_LENGTH;
}

app_pomo_event_t app_pomo_give_up(app_pomo_t *pomo, int64_t now_ms)
{
    if (!pomo || pomo->run || app_pomo_fresh(pomo, now_ms)) {
        return APP_POMO_EV_NONE;
    }
    reset_segment(pomo, APP_POMO_FOCUS);
    return APP_POMO_EV_GIVE_UP;
}

app_pomo_event_t app_pomo_tick(app_pomo_t *pomo, int64_t now_ms)
{
    if (!pomo || !pomo->run || now_ms < pomo->end_ms) {
        return APP_POMO_EV_NONE;
    }
    if (pomo->mode == APP_POMO_FOCUS) {
        if (pomo->done < UINT16_MAX) {
            ++pomo->done;
        }
        reset_segment(pomo, APP_POMO_BREAK);
        return APP_POMO_EV_FOCUS_DONE;
    }
    reset_segment(pomo, APP_POMO_FOCUS);
    return APP_POMO_EV_BREAK_DONE;
}
