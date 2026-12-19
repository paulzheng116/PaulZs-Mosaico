// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Dice: one to five six-sided dice. A roll tumbles through random faces with
 * slowing steps, then lands. Triggered by a tap or a shake (the caller decides). */
#include <stdbool.h>
#include <stdint.h>

enum { APP_DICE_MAX = 5, APP_DICE_FACES = 6 };

typedef enum {
    APP_DICE_EV_NONE = 0,
    APP_DICE_EV_STEP,        /* Faces tumbled. */
    APP_DICE_EV_LAND,        /* The roll finished. */
} app_dice_event_t;

typedef struct {
    uint8_t count;           /* Dice in play, 1..APP_DICE_MAX. */
    uint8_t face[APP_DICE_MAX];   /* 1..6. */
    bool rolling;
    bool rolled;             /* A roll has landed since the count was set. */
    uint8_t steps_left;
    uint16_t step_ms;
    int64_t next_ms;
    int64_t start_ms;
    uint32_t rng;
} app_dice_t;

void app_dice_init(app_dice_t *dice, uint32_t seed);
/** Use @p count dice (1..APP_DICE_MAX); ignored while rolling. */
bool app_dice_set_count(app_dice_t *dice, uint8_t count);
/** Start a roll; false while one is running. */
bool app_dice_roll(app_dice_t *dice, int64_t now_ms);
app_dice_event_t app_dice_tick(app_dice_t *dice, int64_t now_ms);
/** Sum of the dice in play. */
uint8_t app_dice_total(const app_dice_t *dice);
