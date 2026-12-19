// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Wooden fish counter (AI Passport rules): taps within 900 ms keep a combo,
 * shown from 5 hits. Counts live in RAM for this boot. */
#include <stdint.h>

enum { APP_FISH_COMBO_GAP_MS = 900, APP_FISH_COMBO_SHOW_MIN = 5 };
#define APP_FISH_COUNT_MAX 9999999U

typedef struct {
    uint32_t count;
    uint32_t combo;
    int64_t last_ms;
} app_fish_t;

void app_fish_init(app_fish_t *fish);
/** Register one knock; returns the combo length including it. */
uint32_t app_fish_tap(app_fish_t *fish, int64_t now_ms);
/** Current combo, or 0 once the gap has expired. */
uint32_t app_fish_combo(const app_fish_t *fish, int64_t now_ms);
