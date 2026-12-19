// SPDX-License-Identifier: Apache-2.0
/* Module adapter for the Potato launcher: the shell routes touch to Home, the
 * pet or a tool; IMU and microphone feed the pet; haptics play on the device;
 * the clock and weather come from the device network service (sample data on
 * the Host); Grok chat runs through app_grok on the device and a scripted
 * stand-in on the Host. Single owner: the engine calls every entry point from one loop. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "include/app_game_runtime.h"
/* Engine Host accepts source lists, not component include paths. Reference only
 * the models' public headers so these translation units work on both targets. */
#include "../app_game/include/app_game.h"
#include "../app_launcher/include/app_key.h"
#include "../app_launcher/include/app_shell.h"
#include "../app_launcher/include/app_weather.h"
#include "private/app_game_view.h"
#include "private/app_ui_scenes.h"
#include "private/app_ui_view.h"
#include "private/game_config.h"
#include "raylib_lite_raylib.h"
#if defined(RAYLIB_LITE_GAME_NATIVE)
#include "app_grok.h"
#include "app_net.h"
#include "app_pet_mic.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_timer.h"
#include "native_feedback.h"
#include "private/app_scene_sound.h"
_Static_assert((int)APP_GROK_ERROR == (int)UI_GROK_ERROR &&
               (int)APP_GROK_SEARCHING == (int)UI_GROK_SEARCHING &&
               (int)APP_GROK_ERR_NOT_PAIRED == (int)UI_GROK_ERR_NOT_PAIRED,
               "app_grok and the UI share phase and error numbering");
#else
#include "host_asset_runtime.h"
#endif

/* Haptic shapes: strength 0..100 and milliseconds. */
enum {
    PURR_EVERY_MS = 420,
    PURR_STRENGTH = 30,
    PURR_MS = 200,
    MIN_VALID_YEAR = 2025,        /* Earlier wall time means SNTP has not run yet. */
    TICK_MS = 1000 / GAME_TICK_HZ,
};
#define QUIET_DBFS (-100.0f)
#define LOCAL_TIMEZONE "CST-8"    /* China Standard Time, no DST. */
#define HOST_SEED 0x5EED1234U
#if defined(RAYLIB_LITE_GAME_NATIVE)
#define AI_KEY_GPIO GPIO_NUM_7    /* Board AI key: active low, needs the pull-up. */
#define AI_KEY_PRESSED_LEVEL 0
#endif

/* Host stand-in timings for the Grok page. */
enum {
    SIM_GROK_SEARCH_MS = 1200,
    SIM_GROK_THINK_MS = 1200,
    SIM_GROK_SPEAK_MS = 3200,
};

typedef struct {
    bool held[GAME_SIM_ACTION_CODES];
    bool clap_pending;            /* One loud block per key press. */
    uint16_t shake_ticks;
    uint16_t imu_override_ticks;  /* Scenario IMU samples suppress the stand-in. */
    uint32_t phase;
    bool grok_hold_seen;          /* Host Grok stand-in: previous finger state... */
    int64_t grok_since_ms;        /* ...and when its phase began. */
} sim_inputs_t;

typedef struct {
    app_game_handle_t game;
    app_game_view_t view;
    app_shell_t shell;
    app_ui_scenes_t tools;
    app_ui_view_t ui;
    app_scene_t scene_seen;
    app_key_t key;
    bool key_ready;               /* The AI key pin is configured (device only). */
    bool control_paused;          /* Engine PAUSE control, separate from scene pausing. */
    uint32_t ticks;
    uint32_t haptic_seen;
    uint32_t shell_feedback_seen;
    uint32_t tools_haptic_seen;
    uint32_t tools_sound_seen;
    uint32_t refresh_seen;
    uint32_t token_refresh_seen;
    bool banner_gesture;          /* The current touch landed on the water banner. */
    bool finger_down;             /* A touch the shell is following. */
    uint32_t haptic_total;        /* All haptic requests, for scenario checks. */
    uint32_t next_purr;
    float level_db;
    sim_inputs_t sim;
} host_state_t;

static int64_t now_ms(const host_state_t *state)
{
#if defined(RAYLIB_LITE_GAME_NATIVE)
    (void)state;
    return esp_timer_get_time() / 1000;
#else
    /* Fixed ticks keep scripted Host runs deterministic. */
    return (int64_t)state->ticks * TICK_MS;
#endif
}

static app_clock_t read_clock(void)
{
    app_clock_t clock = {0};
    const time_t now = time(NULL);
    struct tm local;
    if (now <= 0 || !localtime_r(&now, &local) || local.tm_year + 1900 < MIN_VALID_YEAR) {
        return clock;
    }
    clock = (app_clock_t) {
        .valid = true,
        .year = (uint16_t)(local.tm_year + 1900),
        .month = (uint8_t)(local.tm_mon + 1),
        .day = (uint8_t)local.tm_mday,
        .weekday = (uint8_t)local.tm_wday,
        .hour = (uint8_t)local.tm_hour,
        .minute = (uint8_t)local.tm_min,
        .second = (uint8_t)local.tm_sec,
    };
    return clock;
}

static void play(host_state_t *state, uint8_t strength, uint16_t ms,
                 uint8_t second_strength, uint16_t gap_ms, uint16_t second_ms)
{
    ++state->haptic_total;
#if defined(RAYLIB_LITE_GAME_NATIVE)
    if (second_ms) {
        raylib_lite_native_feedback_pattern(strength, ms, second_strength, gap_ms, second_ms);
    } else {
        raylib_lite_native_feedback_pulse(strength, ms);
    }
#else
    (void)strength, (void)ms, (void)second_strength, (void)gap_ms, (void)second_ms;
#endif
}

static void pet_feedback(host_state_t *state, const app_game_snapshot_t *snap)
{
    if (snap->haptic_seq != state->haptic_seen) {
        state->haptic_seen = snap->haptic_seq;
        switch (snap->haptic) {
        case APP_GAME_HAPTIC_TAP: play(state, 45, 40, 0, 0, 0); break;
        case APP_GAME_HAPTIC_STARTLE: play(state, 85, 60, 60, 60, 90); break;
        case APP_GAME_HAPTIC_DIZZY: play(state, 70, 140, 70, 90, 140); break;
        case APP_GAME_HAPTIC_NUDGE: play(state, 35, 50, 35, 140, 50); break;
        default: break;
        }
        state->next_purr = snap->tick + 4U;  /* Let a one-shot finish first. */
    }
    if (snap->purring && !snap->paused && snap->tick >= state->next_purr) {
        play(state, PURR_STRENGTH, PURR_MS, 0, 0, 0);
        state->next_purr = snap->tick + (PURR_EVERY_MS * GAME_TICK_HZ + 999U) / 1000U;
    }
}

static void launcher_feedback(host_state_t *state)
{
    const app_shell_snapshot_t shell = app_shell_read(&state->shell);
    if (shell.feedback_seq != state->shell_feedback_seen) {
        state->shell_feedback_seen = shell.feedback_seq;
        switch (shell.feedback) {
        case APP_SHELL_FEEDBACK_OPEN: play(state, 30, 18, 0, 0, 0); break;
        case APP_SHELL_FEEDBACK_HOME: play(state, 40, 22, 0, 0, 0); break;
        case APP_SHELL_FEEDBACK_PAGE: play(state, 20, 12, 0, 0, 0); break;
        case APP_SHELL_FEEDBACK_UNLOCK: play(state, 40, 22, 0, 0, 0); break;
        default: break;
        }
    }
    if (state->tools.haptic_seq != state->tools_haptic_seen) {
        state->tools_haptic_seen = state->tools.haptic_seq;
        switch (state->tools.haptic) {
        case UI_HAPTIC_BUTTON: play(state, 30, 18, 0, 0, 0); break;
        case UI_HAPTIC_KNOCK: play(state, 70, 35, 0, 0, 0); break;
        case UI_HAPTIC_REEL: play(state, 18, 8, 0, 0, 0); break;
        case UI_HAPTIC_LAND: play(state, 60, 40, 60, 60, 40); break;
        case UI_HAPTIC_ALARM: play(state, 90, 250, 90, 150, 400); break;
        case UI_HAPTIC_DRUM: play(state, 40, 15, 0, 0, 0); break;
        case UI_HAPTIC_MISS: play(state, 60, 40, 60, 50, 40); break;
        case UI_HAPTIC_NUDGE: play(state, 55, 60, 55, 120, 60); break;
        case UI_HAPTIC_BUMP: play(state, 25, 12, 0, 0, 0); break;
        default: break;
        }
    }
    if (state->tools.sound_seq != state->tools_sound_seen) {
        state->tools_sound_seen = state->tools.sound_seq;
#if defined(RAYLIB_LITE_GAME_NATIVE)
        app_scene_sound_play(state->tools.sound);
#endif
    }
}

/* Pause the pet whenever another scene is shown, so it neither ages nor
 * purrs off-screen; the engine PAUSE control still applies on its own. */
/* Grok talks on its own page (finger) and on the pet page (AI key). */
static bool grok_scene(app_scene_t scene)
{
    return scene == APP_SCENE_GROK || scene == APP_SCENE_PET;
}

static void sync_scene(host_state_t *state)
{
    const app_scene_t scene = state->shell.scene;
    if (scene == state->scene_seen) {
        return;
    }
    const bool had_grok = grok_scene(state->scene_seen);
#if defined(RAYLIB_LITE_GAME_NATIVE)
    /* Grok returns the speaker and microphone before another scene takes them. */
    if (had_grok && !grok_scene(scene)) {
        app_grok_close();
    }
    /* Sound scenes take the speaker; the rest give the microphone back. */
    app_scene_sound_enter(scene);
    app_net_set_token_active(scene == APP_SCENE_TOKEN);
    if (grok_scene(scene) && !had_grok) {
        (void)app_grok_open();   /* On failure app_grok_update() reports an error. */
    }
#endif
    if (grok_scene(scene) && !had_grok) {
        state->tools.grok = (ui_grok_t) {.phase = UI_GROK_SEARCHING};
        state->sim.grok_since_ms = now_ms(state);
    }
    /* Moving between the two Grok scenes ends a turn being spoken (it is sent). */
    state->tools.grok_hold = false;
    state->tools.grok_talk = false;
    state->tools.grok_note_ms = 0;
    app_game_chat(state->game, APP_GAME_CHAT_NONE);
    state->scene_seen = scene;
    app_ui_scenes_enter(&state->tools, scene, now_ms(state));
    app_game_set_paused(state->game, scene != APP_SCENE_PET || state->control_paused);
    if (scene == APP_SCENE_EAT && state->tools.eat.dish < 0) {
        const app_clock_t clock = read_clock();
        if (clock.valid) {
            app_eat_set_meal(&state->tools.eat, app_eat_meal_for_hour(clock.hour));
        }
    }
}

/* AI key on the pet page: one press listens, the next sends; a press while
 * Grok thinks or answers interrupts it and listens again. */
static void pet_chat_press(host_state_t *state)
{
    app_ui_scenes_t *tools = &state->tools;
    switch (tools->grok.phase) {
    case UI_GROK_LISTENING:
        tools->grok_talk = false;
        play(state, 35, 18, 0, 0, 0);
        break;
    case UI_GROK_NO_WIFI:
    case UI_GROK_SEARCHING:
        tools->grok_note_ms = now_ms(state);   /* The pet page says why nothing starts. */
        play(state, 30, 20, 30, 60, 20);
        break;
    default:
        tools->grok_talk = true;
        play(state, 60, 30, 0, 0, 0);
        break;
    }
}

/* AI key: a press calls the pet out (on the pet page it talks to Grok); a
 * long press locks. A double press counts as a press. */
static void board_key(host_state_t *state)
{
#if defined(RAYLIB_LITE_GAME_NATIVE)
    const bool pressed = state->key_ready && gpio_get_level(AI_KEY_GPIO) == AI_KEY_PRESSED_LEVEL;
#else
    const bool pressed = state->sim.held[GAME_SIM_AI_KEY];
#endif
    switch (app_key_update(&state->key, pressed, (uint32_t)now_ms(state))) {
    case APP_KEY_SINGLE:
    case APP_KEY_DOUBLE:
        if (state->shell.scene == APP_SCENE_PET) {
            pet_chat_press(state);
        } else {
            app_shell_summon(&state->shell, APP_SCENE_PET);
            play(state, 60, 50, 0, 0, 0);
        }
        break;
    case APP_KEY_LONG:
        if (state->shell.scene != APP_SCENE_LOCK) {
            app_shell_lock(&state->shell);
            play(state, 40, 22, 0, 0, 0);
        }
        break;
    default:
        break;
    }
}

static void set_control_paused(host_state_t *state, bool paused)
{
    state->control_paused = paused;
    app_game_set_paused(state->game, paused || state->shell.scene != APP_SCENE_PET);
}

/* Talk control for the current Grok scene: the finger or the AI key toggle. */
static bool grok_hold(const host_state_t *state)
{
    return state->shell.scene == APP_SCENE_PET ? state->tools.grok_talk : state->tools.grok_hold;
}

/* After the Grok update: the AI key toggle ends with the turn (sent, capped at
 * the talk limit or failed), and the cat acts the conversation out. */
static void pet_chat_sync(host_state_t *state)
{
    app_ui_scenes_t *tools = &state->tools;
    app_game_chat_t chat = APP_GAME_CHAT_NONE;
    switch (tools->grok.phase) {
    case UI_GROK_LISTENING: chat = APP_GAME_CHAT_LISTEN; break;
    case UI_GROK_THINKING: chat = APP_GAME_CHAT_THINK; break;
    case UI_GROK_SPEAKING: chat = APP_GAME_CHAT_SPEAK; break;
    default: break;
    }
    if (chat != APP_GAME_CHAT_LISTEN) {
        tools->grok_talk = false;
    }
    if (tools->grok.phase != UI_GROK_NO_WIFI && tools->grok.phase != UI_GROK_SEARCHING) {
        tools->grok_note_ms = 0;
    }
    app_game_chat(state->game, chat);
}

#if !defined(RAYLIB_LITE_GAME_NATIVE)
/* Synthetic microphone level for the simulator, in dBFS. */
static float sim_level(sim_inputs_t *sim)
{
    const uint32_t phase = sim->phase;
    float level = -70.0f + (float)(phase * 7U % 5U);  /* Quiet room hiss. */
    if (sim->held[GAME_SIM_LOUD]) {
        level = -8.0f - (float)(phase % 3U);
    } else if (sim->held[GAME_SIM_TALK]) {
        level = phase % 6U < 4U ? -38.0f - (float)(phase % 4U) : -58.0f;  /* Syllables. */
    }
    if (sim->clap_pending) {
        sim->clap_pending = false;
        level = -12.0f;
    }
    return level;
}

/* Scripted Grok turn so the page can be previewed: find the bridge, listen
 * while held, think, then speak. */
static void sim_grok(host_state_t *state, int64_t now)
{
    sim_inputs_t *sim = &state->sim;
    ui_grok_t *grok = &state->tools.grok;
    const bool hold = grok_hold(state);
    const bool press = hold && !sim->grok_hold_seen;
    const bool release = !hold && sim->grok_hold_seen;
    sim->grok_hold_seen = hold;
    const int64_t age = now - sim->grok_since_ms;
    ui_grok_phase_t next = grok->phase;
    if (press && grok->phase != UI_GROK_SEARCHING) {
        next = UI_GROK_LISTENING;
    } else if (grok->phase == UI_GROK_SEARCHING && age >= SIM_GROK_SEARCH_MS) {
        next = UI_GROK_READY;
    } else if (grok->phase == UI_GROK_LISTENING && release) {
        next = UI_GROK_THINKING;
    } else if (grok->phase == UI_GROK_THINKING && age >= SIM_GROK_THINK_MS) {
        next = UI_GROK_SPEAKING;
    } else if (grok->phase == UI_GROK_SPEAKING && age >= SIM_GROK_SPEAK_MS) {
        next = UI_GROK_READY;
    }
    if (next != grok->phase) {
        grok->phase = next;
        sim->grok_since_ms = now;
    }
    const float t = (float)now;
    if (grok->phase == UI_GROK_LISTENING) {
        grok->level = 0.25f + 0.65f * fabsf(sinf(t * 0.013f)) * (0.5f + 0.5f * sinf(t * 0.004f));
    } else if (grok->phase == UI_GROK_SPEAKING) {
        grok->level = 0.3f + 0.6f * fabsf(sinf(t * 0.011f) * sinf(t * 0.0037f + 1.0f));
    } else {
        grok->level = 0.0f;
    }
}

static void sim_motion(host_state_t *state)
{
    sim_inputs_t *sim = &state->sim;
    if (sim->imu_override_ticks) {
        --sim->imu_override_ticks;
        return;
    }
    float ax = 0.0f;
    float az = 1.0f;
    if (sim->held[GAME_SIM_TILT_LEFT] != sim->held[GAME_SIM_TILT_RIGHT]) {
        ax = sim->held[GAME_SIM_TILT_RIGHT] ? 0.6f : -0.6f;
        az = 0.8f;
    }
    if (sim->shake_ticks) {
        --sim->shake_ticks;
        ax = sim->shake_ticks % 2U ? 2.0f : 0.0f;
        az = 1.0f;
    }
    app_game_motion(state->game, ax, 0.0f, az);
    app_ui_scenes_motion(&state->tools, state->shell.scene, ax, 0.0f, az, now_ms(state));
}
#endif

static int initialize(void *value, const char *asset_root)
{
    host_state_t *state = value;
#if defined(RAYLIB_LITE_GAME_NATIVE)
    (void)asset_root;
#else
    raylib_lite_host_assets_set_root(asset_root);
#endif
    const app_game_config_t config = {GAME_WIDTH, GAME_HEIGHT, GAME_TICK_HZ, 0};
    if (app_game_create(&config, &state->game) != APP_GAME_OK) {
        return -1;
    }
    state->level_db = QUIET_DBFS;
#if defined(RAYLIB_LITE_GAME_NATIVE)
    setenv("TZ", LOCAL_TIMEZONE, 1);
    tzset();
#endif
    app_shell_init(&state->shell, APP_SCENE_LOCK);
    state->scene_seen = APP_SCENE_LOCK;
    app_key_init(&state->key);
    app_game_set_paused(state->game, true);      /* The pet waits behind its tile. */
    const app_clock_t clock = read_clock();
#if defined(RAYLIB_LITE_GAME_NATIVE)
    const uint32_t seed = (uint32_t)time(NULL) ^ 0xA5A5U;
#else
    const uint32_t seed = HOST_SEED;   /* Same dice, reel and Schulte board every Host run. */
#endif
    app_ui_scenes_init(&state->tools, seed, clock.valid ? clock.hour : -1, now_ms(state));
    InitWindow(GAME_WIDTH, GAME_HEIGHT, GAME_NAME);
    SetTargetFPS(GAME_TICK_HZ);
    if (app_game_view_init(&state->view) != 0 || app_ui_view_init(&state->ui) != 0) {
        app_ui_view_close(&state->ui);
        app_game_view_close(&state->view);
        app_game_destroy(&state->game);
        return -1;
    }
#if defined(RAYLIB_LITE_GAME_NATIVE)
    /* The board's motor driver calls ledc_set_duty_and_update(), which needs the
     * LEDC fade service; the board profile never installs it, so every haptic
     * write failed. Already-installed is fine (ESP_ERR_INVALID_STATE). */
    (void)ledc_fade_func_install(0);
    raylib_lite_native_feedback_init();
    const gpio_config_t key_pin = {.pin_bit_mask = 1ULL << AI_KEY_GPIO, .mode = GPIO_MODE_INPUT,
                                   .pull_up_en = GPIO_PULLUP_ENABLE};
    /* Touch still reaches every page if the key cannot be read. */
    state->key_ready = gpio_config(&key_pin) == ESP_OK;
    /* The pet still works without sound if the microphone cannot start. */
    (void)app_pet_mic_start();
    /* Clock and weather degrade to "not synced" without Wi-Fi. */
    (void)app_net_start();
#endif
    return 0;
}

static void shutdown(void *value)
{
    host_state_t *state = value;
#if defined(RAYLIB_LITE_GAME_NATIVE)
    app_net_stop();
    app_grok_close();
    app_scene_sound_stop();
    app_pet_mic_stop();
    raylib_lite_native_feedback_stop();
#endif
    app_ui_view_close(&state->ui);
    app_game_view_close(&state->view);
    app_game_destroy(&state->game);
}

static void on_action(host_state_t *state, int code, bool pressed)
{
    if (pressed && code == GAME_ACTION_RESET) {
        app_game_reset(state->game);
        return;
    }
    if (pressed && code == GAME_ACTION_PAUSE) {
        set_control_paused(state, !state->control_paused);
        return;
    }
#if defined(RAYLIB_LITE_GAME_NATIVE)
    (void)code;
#else
    if (code < 0 || code >= GAME_SIM_ACTION_CODES) {
        return;
    }
    const bool was_held = state->sim.held[code];
    state->sim.held[code] = pressed;
    if (pressed && !was_held) {
        if (code == GAME_SIM_SHAKE) {
            state->sim.shake_ticks = 12;
        } else if (code == GAME_SIM_CLAP) {
            state->sim.clap_pending = true;
        }
    }
#endif
}

static void route_pointer(host_state_t *state, int x, int y, bool pressed)
{
    const app_scene_t scene = state->shell.scene;
    const int64_t now = now_ms(state);
    /* The drink-water banner sits over every scene; a touch that starts on it
     * is its own until release, and the shell never sees it. */
    if (state->banner_gesture) {
        state->banner_gesture = pressed;
        return;
    }
    if (pressed && !state->finger_down && app_ui_scenes_banner_press(&state->tools, x, y, now)) {
        state->banner_gesture = true;
        return;
    }
    state->finger_down = pressed;
    if (app_shell_pointer(&state->shell, x, y, pressed, (uint32_t)now) == APP_SHELL_FORWARD) {
        if (scene == APP_SCENE_PET) {
            app_game_pointer(state->game, x, y, pressed);
        } else {
            app_ui_scenes_pointer(&state->tools, scene, x, y, pressed, now);
        }
    }
    sync_scene(state);
}

static void input(void *value, const raylib_lite_game_input_v1_t *event)
{
    host_state_t *state = value;
    if (!event) {
        return;
    }
    switch (event->type) {
    case RAYLIB_LITE_GAME_INPUT_POINTER:
        if (event->track_id == 0) {
            route_pointer(state, event->x, event->y, event->pressed);
        }
        break;
    case RAYLIB_LITE_GAME_INPUT_IMU:
        if (isfinite(event->value_x) && isfinite(event->value_y) && isfinite(event->value_z)) {
            const float lateral = GAME_IMU_LATERAL_SIGN * event->value_x;
            app_game_motion(state->game, lateral, event->value_y, event->value_z);
            app_ui_scenes_motion(&state->tools, state->shell.scene, lateral, event->value_y,
                                 event->value_z, now_ms(state));
            state->sim.imu_override_ticks = 15;
        }
        break;
    case RAYLIB_LITE_GAME_INPUT_CONTROL:
        switch (event->code) {
        case RAYLIB_LITE_GAME_CONTROL_PAUSE: set_control_paused(state, true); break;
        case RAYLIB_LITE_GAME_CONTROL_RESUME: set_control_paused(state, false); break;
        case RAYLIB_LITE_GAME_CONTROL_RESET: app_game_reset(state->game); break;
        default: break;
        }
        break;
    case RAYLIB_LITE_GAME_INPUT_ACTION:
        on_action(state, (int)event->code, event->pressed);
        break;
    default:
        break;
    }
}

static app_ui_frame_t gather_frame(const host_state_t *state)
{
    app_ui_frame_t frame = {
        .shell = app_shell_read(&state->shell),
        .tools = &state->tools,
        .clock = read_clock(),
        .now_ms = now_ms(state),
    };
#if defined(RAYLIB_LITE_GAME_NATIVE)
    app_net_snapshot_t net = {0};
    app_net_read(&net);
    frame.net = net.state;
    frame.weather = net.weather;
    frame.refreshing = net.refreshing;
    frame.bridge = net.bridge;
    frame.bridge_wait_s = net.bridge_wait_s;
    frame.token = net.token;
#else
    /* Sample conditions so the simulator shows filled weather and token cards. */
    frame.net = APP_NET_ONLINE;
    frame.weather = (app_weather_t) {.valid = true, .wmo_code = 2, .temp_c = 19,
                                     .high_c = 23, .low_c = 16, .age_s = 300};
    frame.bridge = APP_BRIDGE_FOUND;
    frame.token = (app_token_t) {
        .valid = true,
        .views = {{38420000, 31200000, 7220000}, {186500000, 150400000, 36100000},
                  {642000000, 511000000, 131000000}},
        .days = {21300000, 34800000, 12600000, 41200000, 28900000, 9400000, 38420000},
        .today_wday = 5, .has_window = true, .window_left_s = 7980, .window_frac = 0.56f,
        .age_s = 120,
    };
#endif
    return frame;
}

static void update(void *value)
{
    host_state_t *state = value;
    ++state->ticks;
    app_shell_update(&state->shell, TICK_MS);
    board_key(state);
    sync_scene(state);   /* The shell may have locked itself, or the key moved it. */
    if (state->tools.refresh_seq != state->refresh_seen) {
        state->refresh_seen = state->tools.refresh_seq;
#if defined(RAYLIB_LITE_GAME_NATIVE)
        app_net_request_refresh();
#endif
    }
    if (state->tools.token_refresh_seq != state->token_refresh_seen) {
        state->token_refresh_seen = state->tools.token_refresh_seq;
#if defined(RAYLIB_LITE_GAME_NATIVE)
        app_net_request_token_refresh();
#endif
    }
#if defined(RAYLIB_LITE_GAME_NATIVE)
    float level = 0.0f;
    if (app_pet_mic_take_level(&level)) {
        state->level_db = level;
    }
    if (grok_scene(state->shell.scene)) {
        app_grok_status_t status;
        app_grok_update(grok_hold(state), now_ms(state), &status);
        state->tools.grok = (ui_grok_t) {
            .phase = (ui_grok_phase_t)status.phase,
            .error = (ui_grok_error_t)status.error,
            .level = status.level,
        };
    }
#else
    ++state->sim.phase;
    state->level_db = sim_level(&state->sim);
    sim_motion(state);
    if (grok_scene(state->shell.scene)) {
        sim_grok(state, now_ms(state));
    }
#endif
    if (state->shell.scene == APP_SCENE_PET) {
        pet_chat_sync(state);
    }
    const app_clock_t clock = read_clock();
    app_ui_scenes_tick(&state->tools, state->shell.scene, &clock, now_ms(state));
    app_game_sound(state->game, state->level_db);
    app_game_update(state->game);
    const app_game_snapshot_t snap = app_game_read(state->game);
    if (!snap.paused) {
        app_game_view_step(&state->view, &snap, GAME_TICK_HZ);
    }
    if (state->shell.scene == APP_SCENE_PET) {
        pet_feedback(state, &snap);
    } else {
        state->haptic_seen = snap.haptic_seq;   /* Drop events queued off-screen. */
    }
    launcher_feedback(state);
    const app_ui_frame_t frame = gather_frame(state);
    app_ui_view_step(&state->ui, &frame, GAME_TICK_HZ);
}

static int render(void *value)
{
    host_state_t *state = value;
    if (!state->game) {
        return -1;
    }
    BeginDrawing();
    if (!raylib_lite_raylib_frame_available()) {
        EndDrawing();
        return -1;
    }
    const app_ui_frame_t frame = gather_frame(state);
    if (frame.shell.scene == APP_SCENE_PET) {
        const app_game_snapshot_t snap = app_game_read(state->game);
        app_game_view_draw(&state->view, &snap);
    } else {
        app_ui_view_draw(&state->ui, &frame);
    }
    app_ui_view_draw_overlay(&state->ui, &frame);
    EndDrawing();
    return 0;
}

static uint32_t state_hash(const void *value)
{
    const host_state_t *state = value;
    const app_game_snapshot_t s = app_game_read(state->game);
    /* Hash named fields, avoiding platform-dependent struct padding. */
    uint32_t hash = state->ticks;
    hash = hash * 31U + (uint32_t)state->shell.scene;
    hash = hash * 31U + state->shell.page;
    hash = hash * 31U + state->tools.fish.count;
    hash = hash * 31U + (uint32_t)(int32_t)state->tools.eat.dish;
    hash = hash * 31U + (uint32_t)(app_pomo_left_ms(&state->tools.pomo, now_ms(state)) / 1000);
    hash = hash * 31U + app_dice_total(&state->tools.dice);
    hash = hash * 31U + state->tools.schulte.next;
    hash = hash * 31U + (uint32_t)(app_timer_shown_ms(&state->tools.timer, now_ms(state)) / 1000);
    hash = hash * 31U + state->tools.water.cups;
    hash = hash * 31U + state->tools.mole.score;
    hash = hash * 31U + state->tools.g2048.score;
    hash = hash * 31U + state->tools.maze.level;
    hash = hash * 31U + s.tick;
    hash = hash * 31U + (uint32_t)s.mode;
    hash = hash * 31U + (uint32_t)s.anim;
    hash = hash * 31U + s.frame;
    hash = hash * 31U + (uint32_t)(uint16_t)s.cat_x;
    hash = hash * 31U + s.mood;
    hash = hash * 31U + s.haptic_seq;
    hash = hash * 31U + s.heart_seq;
    return hash * 31U + s.paused;
}

/* Fields of the later tools, closing the state object. The maze walls go out
 * as hex (4 blocks per digit, row-major) so scripted runs can steer the ball. */
static int apps_json(const app_ui_scenes_t *tools, char *output, size_t capacity)
{
    const app_maze_t *maze = &tools->maze;
    enum { MAZE_HEX = (APP_MAZE_MAX_GRID * APP_MAZE_MAX_GRID + 3) / 4 + 1 };
    char walls[MAZE_HEX];
    char cells[APP_2048_CELLS + 1];
    const int blocks = maze->grid * maze->grid;
    for (int i = 0; i < (blocks + 3) / 4; ++i) {
        unsigned nibble = 0;
        for (int b = 0; b < 4; ++b) {
            const int k = i * 4 + b;
            nibble = nibble << 1 | (k < blocks && maze->wall[k / maze->grid][k % maze->grid]);
        }
        walls[i] = "0123456789abcdef"[nibble];
    }
    walls[(blocks + 3) / 4] = '\0';
    for (int i = 0; i < APP_2048_CELLS; ++i) {
        cells[i] = "0123456789abcdef"[tools->g2048.cell[i] & 0xF];
    }
    cells[APP_2048_CELLS] = '\0';
    unsigned mole_up = 0;
    for (int i = 0; i < APP_MOLE_HOLES; ++i) {
        mole_up |= (unsigned)(tools->mole.holes[i].state == APP_MOLE_UP) << i;
    }
    const int size = snprintf(output, capacity,
                              "\"water\":%u,\"banner\":%s,\"mole\":%u,\"mole_phase\":%d,\"mole_up\":%u,"
                              "\"g2048\":%lu,\"g2048_cells\":\"%s\",\"g2048_over\":%s,"
                              "\"maze_level\":%u,\"maze_n\":%u,\"maze_x\":%.3f,\"maze_y\":%.3f,"
                              "\"maze_won\":%s,\"maze\":\"%s\",\"token_view\":%u}",
                              (unsigned)tools->water.cups, tools->water.banner ? "true" : "false",
                              (unsigned)tools->mole.score, (int)tools->mole.phase, mole_up,
                              (unsigned long)tools->g2048.score, cells, tools->g2048.over ? "true" : "false",
                              (unsigned)maze->level, (unsigned)maze->grid, (double)maze->x, (double)maze->y,
                              maze->won ? "true" : "false", walls, (unsigned)tools->token_view);
    return size < 0 || (size_t)size >= capacity ? -1 : size;
}

static int state_json(const void *value, char *output, size_t capacity)
{
    if (!output || !capacity) {
        return -1;
    }
    const host_state_t *state = value;
    const app_game_snapshot_t s = app_game_read(state->game);
    const app_ui_scenes_t *tools = &state->tools;
    int size = snprintf(output, capacity,
                        "{\"phase\":\"%s\",\"scene\":\"%s\",\"page\":%u,\"pomo_left_s\":%ld,"
                        "\"pomo_run\":%s,\"fish\":%lu,\"eat_meal\":%d,\"eat_dish\":%d,"
                        "\"dice\":%u,\"schulte_next\":%u,\"timer_s\":%ld,\"grok\":%d,\"ui_sounds\":%lu,\"ui_sound\":%d,"
                        "\"ui_haptics\":%lu,"
                        "\"tick\":%lu,\"mode\":\"%s\",\"anim\":\"%s\","
                        "\"anim_frame\":%u,\"cat_x\":%d,\"mood\":%u,\"purring\":%s,"
                        "\"haptics\":%lu,\"hearts\":%lu,\"sound_floor_db\":%d,"
                        "\"sound_above_db\":%d,\"state_hash\":\"%08lx\",",
                        state->control_paused ? "paused" : "running",
                        app_shell_scene_name(state->shell.scene), (unsigned)state->shell.page,
                        (long)((app_pomo_left_ms(&tools->pomo, now_ms(state)) + 999) / 1000),
                        tools->pomo.run ? "true" : "false", (unsigned long)tools->fish.count,
                        (int)tools->eat.meal, (int)tools->eat.dish,
                        (unsigned)app_dice_total(&tools->dice), (unsigned)tools->schulte.next,
                        (long)(app_timer_shown_ms(&tools->timer, now_ms(state)) / 1000),
                        (int)tools->grok.phase, (unsigned long)tools->sound_seq, (int)tools->sound,
                        (unsigned long)state->haptic_total, (unsigned long)s.tick,
                        app_game_mode_name(s.mode), app_game_anim_name(s.anim),
                        (unsigned)s.frame, (int)s.cat_x, (unsigned)s.mood,
                        s.purring ? "true" : "false", (unsigned long)s.haptic_seq,
                        (unsigned long)s.heart_seq, (int)s.sound_floor_db,
                        (int)s.sound_above_db, (unsigned long)state_hash(value));
    if (size < 0 || (size_t)size >= capacity) {
        return -1;
    }
    const int more = apps_json(tools, output + size, capacity - (size_t)size);
    return more < 0 ? -1 : size + more;
}

static const raylib_lite_game_module_v1_t s_module = {
    .descriptor = {
        RAYLIB_LITE_GAME_MODULE_ABI_V1, GAME_NAME, GAME_NAME,
        GAME_WIDTH, GAME_HEIGHT, GAME_TICK_HZ, 1
    },
    .state_size = sizeof(host_state_t),
    .initialize = initialize, .shutdown = shutdown, .input = input,
    .update = update, .render = render,
    .state_hash = state_hash, .state_json = state_json,
};

const raylib_lite_game_module_v1_t *app_game_runtime_module(void)
{
    return &s_module;
}
