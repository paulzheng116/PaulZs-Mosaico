// SPDX-License-Identifier: Apache-2.0
#include "include/app_fish.h"

#include <stddef.h>

void app_fish_init(app_fish_t *fish)
{
    if (fish) {
        *fish = (app_fish_t) {0};
    }
}

uint32_t app_fish_combo(const app_fish_t *fish, int64_t now_ms)
{
    if (!fish || !fish->combo || now_ms - fish->last_ms > APP_FISH_COMBO_GAP_MS) {
        return 0;
    }
    return fish->combo;
}

uint32_t app_fish_tap(app_fish_t *fish, int64_t now_ms)
{
    if (!fish) {
        return 0;
    }
    fish->combo = app_fish_combo(fish, now_ms) + 1U;
    fish->last_ms = now_ms;
    if (fish->count < APP_FISH_COUNT_MAX) {
        ++fish->count;
    }
    return fish->combo;
}
