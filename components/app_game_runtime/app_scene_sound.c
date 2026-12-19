// SPDX-License-Identifier: Apache-2.0
/* Scene sounds. See private/app_scene_sound.h for why the speaker and the
 * microphone take turns on one clock bus. */
#include "private/app_scene_sound.h"

#include <stdbool.h>
#include "app_pet_mic.h"
#include "esp_log.h"
#include "raylib_lite_game_audio.h"

static const char *TAG = "scene_sound";

/* Played once on entering this scene (it fades out at its end). */
#define INTRO_SCENE APP_SCENE_EAT
#define INTRO_ASSET "fish_kungfu.sound"

typedef struct {
    app_scene_t scene;
    const char *asset;
} cue_asset_t;

static const cue_asset_t CUES[UI_SOUND_COUNT] = {
    [UI_SOUND_KNOCK] = {APP_SCENE_FISH, "fish_knock.sound"},
    [UI_SOUND_REEL_TICK] = {APP_SCENE_EAT, "reel_tick.sound"},
    [UI_SOUND_REEL_LAND] = {APP_SCENE_EAT, "reel_land.sound"},
    [UI_SOUND_DICE_SHAKE] = {APP_SCENE_DICE, "dice_shake.sound"},
    [UI_SOUND_DICE_LAND] = {APP_SCENE_DICE, "dice_land.sound"},
    [UI_SOUND_DRUM_KICK] = {APP_SCENE_DRUM, "drum_kick.sound"},
    [UI_SOUND_DRUM_SNARE] = {APP_SCENE_DRUM, "drum_snare.sound"},
    [UI_SOUND_DRUM_HAT] = {APP_SCENE_DRUM, "drum_hat.sound"},
    [UI_SOUND_DRUM_CLAP] = {APP_SCENE_DRUM, "drum_clap.sound"},
    [UI_SOUND_DRUM_TOM] = {APP_SCENE_DRUM, "drum_tom.sound"},
    [UI_SOUND_DRUM_CRASH] = {APP_SCENE_DRUM, "drum_crash.sound"},
    [UI_SOUND_TIMER_RING] = {APP_SCENE_TIMER, "timer_ring.sound"},
    /* The games reuse the existing cues; each scene loads its own copy. */
    [UI_SOUND_MOLE_HIT] = {APP_SCENE_MOLE, "fish_knock.sound"},
    [UI_SOUND_MOLE_GOLD] = {APP_SCENE_MOLE, "reel_land.sound"},
    [UI_SOUND_MOLE_END] = {APP_SCENE_MOLE, "dice_land.sound"},
    [UI_SOUND_2048_MERGE] = {APP_SCENE_2048, "reel_tick.sound"},
    [UI_SOUND_2048_WIN] = {APP_SCENE_2048, "reel_land.sound"},
    [UI_SOUND_MAZE_GOAL] = {APP_SCENE_MAZE, "reel_land.sound"},
};

/* Single owner (the update thread); one speaker, so one context. */
static struct {
    bool open;               /* Speaker initialised for `scene`. */
    bool mic_off;            /* We stopped the microphone and owe it a restart. */
    app_scene_t scene;
    Sound cues[UI_SOUND_COUNT];
    Sound intro;
} s_ctx;

static bool scene_has_sound(app_scene_t scene)
{
    for (int cue = UI_SOUND_NONE + 1; cue < UI_SOUND_COUNT; ++cue) {
        if (CUES[cue].asset && CUES[cue].scene == scene) {
            return true;
        }
    }
    return false;
}

static void unload(Sound *sound)
{
    if (sound->stream.buffer) {
        raylib_lite_game_audio_stop_sound(*sound);
        raylib_lite_game_audio_unload_sound(*sound);
    }
    *sound = (Sound){0};
}

static Sound load(const char *asset)
{
    const Sound sound = raylib_lite_game_audio_load_sound(asset);
    if (!sound.stream.buffer) {
        ESP_LOGW(TAG, "%s not loaded", asset);
    }
    return sound;
}

void app_scene_sound_stop(void)
{
    if (!s_ctx.open) {
        return;
    }
    unload(&s_ctx.intro);
    for (int cue = 0; cue < UI_SOUND_COUNT; ++cue) {
        unload(&s_ctx.cues[cue]);
    }
    raylib_lite_game_audio_close();
    s_ctx.open = false;
}

static void open_speaker(app_scene_t scene)
{
    if (!s_ctx.mic_off) {
        app_pet_mic_stop();
        s_ctx.mic_off = true;
    }
    /* Deleting the microphone's channel leaves the shared clock pins on its
     * idle controller, so the speaker would get no clock. */
    const esp_err_t err = app_pet_mic_return_clock_pins();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "speaker clock pins not reclaimed: %s", esp_err_to_name(err));
    }
    raylib_lite_game_audio_init();
    if (!raylib_lite_game_audio_ready()) {
        ESP_LOGW(TAG, "speaker unavailable");
        raylib_lite_game_audio_close();
        return;
    }
    s_ctx.open = true;
    s_ctx.scene = scene;
    for (int cue = UI_SOUND_NONE + 1; cue < UI_SOUND_COUNT; ++cue) {
        if (CUES[cue].asset && CUES[cue].scene == scene) {
            s_ctx.cues[cue] = load(CUES[cue].asset);
        }
    }
    if (scene == INTRO_SCENE) {
        s_ctx.intro = load(INTRO_ASSET);
        if (s_ctx.intro.stream.buffer) {
            raylib_lite_game_audio_play_sound(s_ctx.intro);
        }
    }
}

void app_scene_sound_enter(app_scene_t scene)
{
    if (s_ctx.open && s_ctx.scene == scene) {
        return;
    }
    app_scene_sound_stop();
    if (scene_has_sound(scene)) {
        open_speaker(scene);
    } else if (s_ctx.mic_off) {
        /* app_pet_mic logs its own failure; the pet then stays deaf. */
        (void)app_pet_mic_start();
        s_ctx.mic_off = false;
    }
}

void app_scene_sound_play(ui_sound_t cue)
{
    /* Each play takes a free mixer voice; cues are short, so even fast
     * tapping stays under the voice count and rarely steals the ringtone. */
    if (s_ctx.open && (unsigned)cue < UI_SOUND_COUNT && s_ctx.cues[cue].stream.buffer) {
        raylib_lite_game_audio_play_sound(s_ctx.cues[cue]);
    }
}
