// SPDX-License-Identifier: Apache-2.0
#pragma once
/* "What to eat" picker. Menus come from AI Passport; the meal follows the hour
 * and a tap spins a vertical slot-machine reel of that meal's dishes, which
 * eases out and lands with the pick on the payline. */
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    APP_EAT_BREAKFAST = 0,
    APP_EAT_LUNCH,
    APP_EAT_DINNER,
    APP_EAT_LATE,
    APP_EAT_MEALS,
} app_eat_meal_t;

typedef enum {
    APP_EAT_EV_NONE = 0,
    APP_EAT_EV_STEP,     /* Another dish crossed the payline. */
    APP_EAT_EV_LAND,     /* The reel stopped on the pick. */
} app_eat_event_t;

typedef struct {
    app_eat_meal_t meal;
    int8_t dish;         /* Landed dish, -1 before the first spin of this meal. */
    bool spinning;
    float pos;           /* Reel position in dishes: dish i is on the payline at i (mod count). */
    float from;          /* Position when the spin started, 0..count-1. */
    uint16_t travel;     /* Whole dishes the spin moves. */
    int8_t target;
    int32_t shown;       /* Dish slot on the payline at the last tick, for STEP events. */
    int64_t start_ms;
    uint32_t rng;
} app_eat_t;

/** @p hour 0..23 picks the meal; pass -1 when the time is unknown (lunch). */
void app_eat_init(app_eat_t *eat, uint32_t seed, int hour);
app_eat_meal_t app_eat_meal_for_hour(int hour);
/** Choose another meal; ignored while spinning. */
void app_eat_set_meal(app_eat_t *eat, app_eat_meal_t meal);
/** Start a spin; false while one is running. */
bool app_eat_spin(app_eat_t *eat, int64_t now_ms);
app_eat_event_t app_eat_tick(app_eat_t *eat, int64_t now_ms);
/** Reel position in dishes as of the last tick (see app_eat_t.pos). */
float app_eat_reel_pos(const app_eat_t *eat);
const char *app_eat_meal_name(app_eat_meal_t meal);
uint8_t app_eat_dish_count(app_eat_meal_t meal);
const char *app_eat_dish_name(app_eat_meal_t meal, int dish);
