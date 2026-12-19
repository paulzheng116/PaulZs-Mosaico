// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Microphone loudness meter for the pet (ES8311 ADC over I2S RX).
 * One owner starts and stops it; app_pet_mic_take_level() may be called from
 * that owner while the capture task runs. Nothing is recorded or stored here;
 * an attached sink (Grok push-to-talk) receives the raw blocks.
 *
 * The microphone routes the codec's shared MCLK/BCLK/WS pins to its own I2S RX
 * master. After app_pet_mic_stop(), app_pet_mic_return_clock_pins() gives them
 * back to the speaker's I2S TX so it can play. */

/** Receives each 20 ms block as 16 kHz mono PCM16, on the capture task. Must
 * return quickly and must not call back into this component. */
typedef void (*app_pet_mic_sink_t)(const int16_t *pcm, size_t frames, void *ctx);

/** Start capture. Needs the Board Manager "i2c_master" peripheral and board
 * power already up. Safe to call again while running. */
esp_err_t app_pet_mic_start(void);
/** Loudest 20 ms block since the previous call, in dBFS (-100..0).
 * Returns false until the first block arrives or when stopped. */
bool app_pet_mic_take_level(float *out_dbfs);
/** Stop capture and release codec, I2S and task. Safe when not started. */
void app_pet_mic_stop(void);
/** Attach (or detach with NULL) the block sink; survives stop/start. The
 * context must outlive the attachment. */
void app_pet_mic_set_sink(app_pet_mic_sink_t sink, void *ctx);
/** Route the shared clock pins back to the speaker (Board Manager
 * "i2s_audio_out"); call while stopped. */
esp_err_t app_pet_mic_return_clock_pins(void);

#ifdef __cplusplus
}
#endif
