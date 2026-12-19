// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Drink-water tracker: cups today against a goal of eight, and a reminder
 * banner when it has been too long since the last cup. Reminders repeat every
 * APP_WATER_SNOOZE_MS until a cup is logged, stay quiet at night once the wall
 * clock is known, and stop for the day at the goal. Counts reset at midnight
 * and on power-off (nothing is written to flash). */
#include <stdbool.h>
#include <stdint.h>
#include "app_weather.h"

enum {
    APP_WATER_GOAL = 8,
    APP_WATER_MAX_CUPS = 99,
    APP_WATER_INTERVALS = 4,
    APP_WATER_DEFAULT_INTERVAL = 2,       /* 60 minutes. */
    APP_WATER_SNOOZE_MS = 15 * 60 * 1000,
    APP_WATER_BANNER_MS = 12000,          /* The banner hides by itself after this. */
    APP_WATER_UNDO_MS = 6000,             /* "Undo" shows this long after a cup. */
    APP_WATER_DAY_START_HOUR = 9,         /* Reminders only between 9:00 and 21:59. */
    APP_WATER_DAY_END_HOUR = 22,
};

typedef enum {
    APP_WATER_EV_NONE = 0,
    APP_WATER_EV_REMIND,                  /* The banner just appeared. */
} app_water_event_t;

typedef struct {
    uint8_t cups;
    uint8_t interval;                     /* Index into the interval choices. */
    bool banner;
    bool drank;                           /* A cup has been logged since power-on. */
    int64_t drink_ms, prev_drink_ms;      /* Last cup, and the one before (for undo). */
    int64_t next_remind_ms;
    int64_t banner_ms;
    uint32_t date;                        /* yyyymmdd of the count, 0 while unknown. */
} app_water_t;

void app_water_init(app_water_t *water, int64_t now_ms);
/** Minutes between reminders for choice @p index (0..APP_WATER_INTERVALS-1). */
uint16_t app_water_interval_min(uint8_t index);
/** Pick the reminder interval; the next reminder counts from the last cup. */
bool app_water_set_interval(app_water_t *water, uint8_t index, int64_t now_ms);
/** Log one cup; hides the banner and restarts the reminder clock. */
void app_water_drink(app_water_t *water, int64_t now_ms);
/** Take back the last cup within APP_WATER_UNDO_MS of logging it. */
bool app_water_undo(app_water_t *water, int64_t now_ms);
bool app_water_can_undo(const app_water_t *water, int64_t now_ms);
/** Hide the banner without logging a cup (the reminder comes back after a snooze). */
void app_water_dismiss(app_water_t *water);
app_water_event_t app_water_tick(app_water_t *water, const app_clock_t *clock, int64_t now_ms);
