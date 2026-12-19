// SPDX-License-Identifier: Apache-2.0
#pragma once
/* One physical push key (the board's AI key) sampled once per frame: tells a
 * single press, a double press and a long press apart. Pure logic; the caller
 * supplies the level, so the Host feeds a keyboard key instead. Sampling at the
 * frame rate (33 ms) outlasts contact bounce, so no separate debounce. */
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    APP_KEY_NONE = 0,
    APP_KEY_SINGLE,          /* Released, and no second press followed in time. */
    APP_KEY_DOUBLE,          /* Second press released within the double window. */
    APP_KEY_LONG,            /* Held past the long threshold (fires while held). */
} app_key_event_t;

enum {
    APP_KEY_DOUBLE_MS = 300,  /* Release-to-press gap that still counts as double. */
    APP_KEY_LONG_MS = 600,    /* Hold this long for a long press. */
};

typedef struct {
    bool down;
    bool long_fired;          /* This hold already reported LONG; its release is quiet. */
    uint8_t clicks;           /* Short presses waiting for the double window. */
    uint32_t edge_ms;         /* Last press or release. */
} app_key_t;

void app_key_init(app_key_t *key);
/** Feed the current level; returns at most one event per call. */
app_key_event_t app_key_update(app_key_t *key, bool pressed, uint32_t now_ms);
