// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Scene sounds on the speaker (device only). Scenes that play sounds (wooden
 * fish, what-to-eat, dice, drum pads, timer) hold the speaker while shown and
 * load only their own cues; the wooden fish also plays its ringtone once on
 * entry (the fade-out is baked into the asset). Assets come from
 * assets_src/make_fish_sounds.py and assets_src/make_ui_sounds.py.
 *
 * The ES8311 has one clock bus. The board's I2S0 TX drives MCLK/BCLK/WS for the
 * speaker, and app_pet_mic routes the same pins to its own I2S RX master. So the
 * speaker and the microphone take turns: every other scene (the pet and the
 * sound visualiser among them) gets the microphone back.
 *
 * Single owner: call every function from the game update thread. */
#include "../../app_launcher/include/app_shell.h"
#include "app_ui_scenes.h"

/* Hand the speaker or the microphone to @p scene. On failure the scene stays
 * silent; calling again with the same scene does nothing. */
void app_scene_sound_enter(app_scene_t scene);

/* Play @p cue over earlier sounds. Ignored unless the shown scene owns it. */
void app_scene_sound_play(ui_sound_t cue);

/* Close the speaker without restarting the microphone (shutdown). */
void app_scene_sound_stop(void);
