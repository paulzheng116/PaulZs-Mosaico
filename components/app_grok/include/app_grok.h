// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Push-to-talk voice chat with xAI Grok through the Mac bridge
 * (tools/grok_bridge.py). The device finds the bridge on the LAN, streams the
 * microphone while the finger is down and plays the spoken answer. The xAI API
 * key never reaches the device.
 *
 * Needs Wi-Fi from app_net and a running app_pet_mic. The microphone and the
 * speaker share the ES8311 clock pins, so while Grok speaks the microphone is
 * stopped; app_grok_close() always leaves it running again.
 *
 * Single owner: call every function from the game update thread. */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APP_GROK_NO_WIFI = 0,
    APP_GROK_SEARCHING,    /* Looking for (or connecting to) the bridge. */
    APP_GROK_READY,
    APP_GROK_LISTENING,
    APP_GROK_THINKING,
    APP_GROK_SPEAKING,
    APP_GROK_ERROR,
} app_grok_phase_t;

typedef enum {
    APP_GROK_ERR_NONE = 0,
    APP_GROK_ERR_FAILED,
    APP_GROK_ERR_NO_KEY,
    APP_GROK_ERR_QUOTA,
    APP_GROK_ERR_SHORT,
    APP_GROK_ERR_TIMEOUT,
    APP_GROK_ERR_SPEAKER,
    APP_GROK_ERR_NOT_PAIRED,   /* The bridge serves another device. */
} app_grok_error_t;

typedef struct {
    app_grok_phase_t phase;
    app_grok_error_t error;    /* Meaningful in APP_GROK_ERROR. */
    float level;               /* Voice level 0..1 while listening or speaking. */
} app_grok_status_t;

/** The Grok page is shown: allocate buffers and start finding the bridge. */
esp_err_t app_grok_open(void);
/** The page is left: stop speech, drop the link and free everything. The
 * microphone is running on return. Safe when not open. */
void app_grok_close(void);
/** Once per tick: @p hold is the push-to-talk finger, @p out the status
 * (an error when the page could not open). */
void app_grok_update(bool hold, int64_t now_ms, app_grok_status_t *out);

#ifdef __cplusplus
}
#endif
