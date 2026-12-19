// SPDX-License-Identifier: Apache-2.0
#include "include/app_key.h"
#include <string.h>

void app_key_init(app_key_t *key)
{
    if (key) {
        memset(key, 0, sizeof(*key));
    }
}

app_key_event_t app_key_update(app_key_t *key, bool pressed, uint32_t now_ms)
{
    if (!key) {
        return APP_KEY_NONE;
    }
    const uint32_t since = now_ms - key->edge_ms;
    if (pressed && !key->down) {
        key->down = true;
        key->long_fired = false;
        key->edge_ms = now_ms;
        return APP_KEY_NONE;
    }
    if (pressed) {
        if (!key->long_fired && since >= APP_KEY_LONG_MS) {
            key->long_fired = true;
            key->clicks = 0;
            return APP_KEY_LONG;
        }
        return APP_KEY_NONE;
    }
    if (key->down) {
        key->down = false;
        key->edge_ms = now_ms;
        if (key->long_fired) {
            return APP_KEY_NONE;
        }
        if (++key->clicks >= 2) {
            key->clicks = 0;
            return APP_KEY_DOUBLE;
        }
        return APP_KEY_NONE;
    }
    if (key->clicks && since >= APP_KEY_DOUBLE_MS) {
        key->clicks = 0;
        return APP_KEY_SINGLE;
    }
    return APP_KEY_NONE;
}
