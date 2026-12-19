// SPDX-License-Identifier: Apache-2.0
#include "include/app_water.h"

#include <stddef.h>

enum { MS_PER_MIN = 60 * 1000 };

static const uint16_t INTERVAL_MIN[APP_WATER_INTERVALS] = {30, 45, 60, 90};

uint16_t app_water_interval_min(uint8_t index)
{
    return index < APP_WATER_INTERVALS ? INTERVAL_MIN[index] : INTERVAL_MIN[APP_WATER_DEFAULT_INTERVAL];
}

static int64_t interval_ms(const app_water_t *water)
{
    return (int64_t)app_water_interval_min(water->interval) * MS_PER_MIN;
}

void app_water_init(app_water_t *water, int64_t now_ms)
{
    if (!water) {
        return;
    }
    *water = (app_water_t) {.interval = APP_WATER_DEFAULT_INTERVAL};
    water->next_remind_ms = now_ms + interval_ms(water);
}

bool app_water_set_interval(app_water_t *water, uint8_t index, int64_t now_ms)
{
    if (!water || index >= APP_WATER_INTERVALS || index == water->interval) {
        return false;
    }
    water->interval = index;
    const int64_t base = water->drank ? water->drink_ms : now_ms;
    water->next_remind_ms = base + interval_ms(water);
    if (water->next_remind_ms < now_ms) {
        water->next_remind_ms = now_ms;
    }
    return true;
}

void app_water_drink(app_water_t *water, int64_t now_ms)
{
    if (!water) {
        return;
    }
    if (water->cups < APP_WATER_MAX_CUPS) {
        ++water->cups;
    }
    water->prev_drink_ms = water->drank ? water->drink_ms : 0;
    water->drink_ms = now_ms;
    water->drank = true;
    water->banner = false;
    water->next_remind_ms = now_ms + interval_ms(water);
}

bool app_water_can_undo(const app_water_t *water, int64_t now_ms)
{
    return water && water->drank && water->cups > 0 && now_ms - water->drink_ms < APP_WATER_UNDO_MS;
}

bool app_water_undo(app_water_t *water, int64_t now_ms)
{
    if (!app_water_can_undo(water, now_ms)) {
        return false;
    }
    --water->cups;
    water->drank = water->prev_drink_ms != 0;
    water->drink_ms = water->prev_drink_ms;
    water->prev_drink_ms = 0;
    water->next_remind_ms = (water->drank ? water->drink_ms : now_ms) + interval_ms(water);
    return true;
}

void app_water_dismiss(app_water_t *water)
{
    if (water) {
        water->banner = false;
    }
}

static bool awake_hours(const app_clock_t *clock)
{
    return !clock || !clock->valid ||
           (clock->hour >= APP_WATER_DAY_START_HOUR && clock->hour < APP_WATER_DAY_END_HOUR);
}

app_water_event_t app_water_tick(app_water_t *water, const app_clock_t *clock, int64_t now_ms)
{
    if (!water) {
        return APP_WATER_EV_NONE;
    }
    if (clock && clock->valid) {
        const uint32_t date = (uint32_t)clock->year * 10000U + clock->month * 100U + clock->day;
        if (water->date && date != water->date) {
            water->cups = 0;   /* A new day. */
            water->prev_drink_ms = 0;
        }
        water->date = date;
    }
    if (water->banner && now_ms - water->banner_ms >= APP_WATER_BANNER_MS) {
        water->banner = false;
    }
    if (water->banner || now_ms < water->next_remind_ms || water->cups >= APP_WATER_GOAL ||
            !awake_hours(clock)) {
        return APP_WATER_EV_NONE;
    }
    water->banner = true;
    water->banner_ms = now_ms;
    water->next_remind_ms = now_ms + APP_WATER_SNOOZE_MS;
    return APP_WATER_EV_REMIND;
}
