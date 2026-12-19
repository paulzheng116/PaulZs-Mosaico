// SPDX-License-Identifier: Apache-2.0
#include "include/app_dice.h"

#include <stddef.h>

enum {
    ROLL_STEPS = 10,
    ROLL_FIRST_MS = 40,
    ROLL_GROWTH_PERCENT = 125,   /* Each step lasts 1.25x the previous one (~1.3 s in all). */
};

static uint32_t next_random(app_dice_t *dice)
{
    dice->rng ^= dice->rng << 13;
    dice->rng ^= dice->rng >> 17;
    dice->rng ^= dice->rng << 5;
    return dice->rng;
}

static void tumble(app_dice_t *dice)
{
    for (int i = 0; i < APP_DICE_MAX; ++i) {
        /* A new face every step, so the tumble never looks stuck. */
        const uint32_t shift = 1U + next_random(dice) % (APP_DICE_FACES - 1U);
        dice->face[i] = (uint8_t)((dice->face[i] - 1U + shift) % APP_DICE_FACES + 1U);
    }
}

void app_dice_init(app_dice_t *dice, uint32_t seed)
{
    if (!dice) {
        return;
    }
    *dice = (app_dice_t) {.count = 1, .rng = seed ? seed : 0x68E31DA4U};
    for (int i = 0; i < APP_DICE_MAX; ++i) {
        dice->face[i] = APP_DICE_FACES;
    }
}

bool app_dice_set_count(app_dice_t *dice, uint8_t count)
{
    if (!dice || dice->rolling || count < 1 || count > APP_DICE_MAX || count == dice->count) {
        return false;
    }
    dice->count = count;
    dice->rolled = false;
    return true;
}

bool app_dice_roll(app_dice_t *dice, int64_t now_ms)
{
    if (!dice || dice->rolling) {
        return false;
    }
    dice->rolling = true;
    dice->steps_left = ROLL_STEPS;
    dice->step_ms = ROLL_FIRST_MS;
    dice->next_ms = now_ms;
    dice->start_ms = now_ms;
    return true;
}

app_dice_event_t app_dice_tick(app_dice_t *dice, int64_t now_ms)
{
    if (!dice || !dice->rolling || now_ms < dice->next_ms) {
        return APP_DICE_EV_NONE;
    }
    tumble(dice);
    if (--dice->steps_left == 0) {
        dice->rolling = false;
        dice->rolled = true;
        return APP_DICE_EV_LAND;
    }
    dice->next_ms = now_ms + dice->step_ms;
    dice->step_ms = (uint16_t)(dice->step_ms * ROLL_GROWTH_PERCENT / 100U);
    return APP_DICE_EV_STEP;
}

uint8_t app_dice_total(const app_dice_t *dice)
{
    if (!dice) {
        return 0;
    }
    uint8_t total = 0;
    for (int i = 0; i < dice->count; ++i) {
        total = (uint8_t)(total + dice->face[i]);
    }
    return total;
}
