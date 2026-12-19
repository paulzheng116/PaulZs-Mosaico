// SPDX-License-Identifier: Apache-2.0
/* Push-to-talk Grok chat (see include/app_grok.h).
 *
 * Tasks and ownership:
 * - Update thread (caller): phases, turns, speaker open/close, microphone stop/start.
 * - Microphone capture task (app_pet_mic sink): produces the uplink ring, publishes the level.
 * - Link task (grok_link.c): consumes the uplink ring, produces the downlink ring.
 * - Playback task: consumes the downlink ring into the DAC while one is published.
 * The rings stay allocated after the first open so no task can outlive its buffer. */
#include "include/app_grok.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include "app_pet_mic.h"
#include "esp_board_manager_includes.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "private/grok_link.h"
#include "private/grok_ring.h"

static const char *TAG = "app_grok";

#define DAC_DEVICE "audio_dac"
enum {
    SPEAKER_RATE_HZ = 24000,
    SPEAKER_BITS = 16,
    SPEAKER_VOLUME = 72,
    BYTES_PER_FRAME = 2,                      /* Mono PCM16. */
    UPLINK_BYTES = 64 * 1024,                 /* 2 s of 16 kHz microphone audio. */
    DOWNLINK_BYTES = 512 * 1024,              /* ~10.9 s of 24 kHz answer audio. */
    PLAY_CHUNK_FRAMES = SPEAKER_RATE_HZ / 50, /* 20 ms. */
    PREBUFFER_BYTES = SPEAKER_RATE_HZ * BYTES_PER_FRAME * 150 / 1000,
    MIN_TALK_MS = 300,
    MAX_TALK_MS = 30000,
    THINK_TIMEOUT_MS = 15000,
    ERROR_SHOW_MS = 4000,
    TAIL_MS = 150,                            /* Let the DMA play out after the last sample. */
    DOWN_WAIT_MS = 20,
    PLAY_TASK_STACK = 3072,
    PLAY_TASK_PRIORITY = 6,
    PLAY_IDLE_MS = 10,
    PLAY_STOP_WAIT_MS = 500,
    LEVEL_SCALE = 1000,
    TURN_LIMIT = 255,                         /* Turns run 1..255; 0 means none. */
};
#define LEVEL_FLOOR_DB (-55.0f)
#define LEVEL_SPAN_DB 40.0f

typedef struct {
    bool open;
    bool hold_seen;
    bool speaker;              /* This module owns the DAC. */
    bool links_ok;             /* The link task stopped, so the rings are unshared. */
    app_grok_phase_t phase;
    app_grok_error_t error;
    int64_t phase_ms;
    int64_t empty_ms;          /* Downlink ran dry at this time; 0 = not dry. */
    uint8_t turn;              /* Last turn number handed out. */
    dev_audio_codec_handles_t *dac;
} grok_t;

static grok_t s_grok = {.links_ok = true};
static grok_ring_t s_up;
static grok_ring_t s_down;
static atomic_bool s_capture;            /* Sink copies microphone audio to s_up. */
static atomic_uint s_turn;               /* Turn whose answer is wanted; 0 = none. */
static atomic_uint s_audio_turn;         /* Turn whose audio s_down holds. */
static atomic_uint s_turn_done;          /* Last turn the bridge finished. */
static atomic_uint s_error;              /* (turn << 8) | code from the bridge; 0 = none. */
static atomic_int s_mic_level;           /* 0..LEVEL_SCALE */
static atomic_int s_play_level;
static _Atomic(esp_codec_dev_handle_t) s_dac;   /* Published to the playback task. */
static atomic_uint s_play_loops;         /* Completed playback iterations. */
static atomic_bool s_play_run;
static TaskHandle_t s_play_task;
static SemaphoreHandle_t s_play_done;

static int level_of(const int16_t *pcm, size_t frames)
{
    if (!frames) {
        return 0;
    }
    double energy = 0.0;
    for (size_t i = 0; i < frames; ++i) {
        energy += (double)pcm[i] * pcm[i];
    }
    const double rms = sqrt(energy / (double)frames);
    if (rms < 1.0) {
        return 0;
    }
    const float db = (float)(20.0 * log10(rms / 32768.0));
    float level = (db - LEVEL_FLOOR_DB) / LEVEL_SPAN_DB;
    level = level < 0.0f ? 0.0f : (level > 1.0f ? 1.0f : level);
    return (int)(level * LEVEL_SCALE);
}

/* ---- Callbacks from other tasks ---------------------------------------- */

static void mic_sink(const int16_t *pcm, size_t frames, void *ctx)
{
    (void)ctx;
    atomic_store(&s_mic_level, level_of(pcm, frames));
    if (atomic_load(&s_capture)) {
        (void)grok_ring_write(&s_up, pcm, frames * BYTES_PER_FRAME);   /* Overflow drops audio. */
    }
}

static void on_audio(uint8_t turn, const uint8_t *pcm, size_t bytes)
{
    if (turn != atomic_load(&s_turn)) {
        return;
    }
    if (atomic_load(&s_audio_turn) != turn) {
        /* First audio of a new answer: the speaker is closed while a turn waits
         * for its first audio, so the consumer is idle and old audio can go. */
        grok_ring_drop(&s_down);
        atomic_store(&s_audio_turn, turn);
    }
    while (bytes) {
        const size_t wrote = grok_ring_write(&s_down, pcm, bytes);
        pcm += wrote;
        bytes -= wrote;
        if (bytes) {
            if (turn != atomic_load(&s_turn)) {
                return;   /* Cancelled while waiting for room. */
            }
            vTaskDelay(pdMS_TO_TICKS(DOWN_WAIT_MS));
        }
    }
}

static void on_turn_end(uint8_t turn)
{
    atomic_store(&s_turn_done, turn);
}

static void on_error(uint8_t turn, uint8_t code)
{
    atomic_store(&s_error, ((unsigned)turn << 8) | code);
}

static void play_task(void *arg)
{
    (void)arg;
    static int16_t chunk[PLAY_CHUNK_FRAMES];
    while (atomic_load(&s_play_run)) {
        const esp_codec_dev_handle_t dac = atomic_load(&s_dac);
        if (!dac) {
            atomic_store(&s_play_level, 0);
            vTaskDelay(pdMS_TO_TICKS(PLAY_IDLE_MS));
        } else {
            const size_t got = grok_ring_read(&s_down, chunk, sizeof(chunk));
            memset((uint8_t *)chunk + got, 0, sizeof(chunk) - got);
            atomic_store(&s_play_level, level_of(chunk, got / BYTES_PER_FRAME));
            (void)esp_codec_dev_write(dac, chunk, sizeof(chunk));   /* Paces this loop. */
        }
        atomic_fetch_add(&s_play_loops, 1);
    }
    xSemaphoreGive(s_play_done);
    vTaskDelete(NULL);
}

/* ---- Speaker (update thread) ------------------------------------------- */

static bool open_speaker(void)
{
    app_pet_mic_stop();
    esp_err_t err = app_pet_mic_return_clock_pins();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "speaker clock pins not reclaimed: %s", esp_err_to_name(err));
    }
    err = esp_board_manager_init_device_by_name(DAC_DEVICE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "speaker init failed: %s", esp_err_to_name(err));
        (void)app_pet_mic_start();
        return false;
    }
    dev_audio_codec_handles_t *dac = NULL;
    err = esp_board_manager_get_device_handle(DAC_DEVICE, (void **)&dac);
    esp_codec_dev_sample_info_t info = {
        .sample_rate = SPEAKER_RATE_HZ,
        .bits_per_sample = SPEAKER_BITS,
        .channel = 1,
    };
    if (err != ESP_OK || !dac || !dac->codec_dev ||
            esp_codec_dev_open(dac->codec_dev, &info) != ESP_CODEC_DEV_OK) {
        ESP_LOGW(TAG, "speaker open failed");
        (void)esp_board_manager_deinit_device_by_name(DAC_DEVICE);
        (void)app_pet_mic_start();
        return false;
    }
    (void)esp_codec_dev_set_out_vol(dac->codec_dev, SPEAKER_VOLUME);
    s_grok.dac = dac;
    s_grok.speaker = true;
    s_grok.empty_ms = 0;
    atomic_store(&s_dac, dac->codec_dev);
    return true;
}

static void close_speaker(void)
{
    if (!s_grok.speaker) {
        return;
    }
    /* Any playback iteration that still holds the handle ends before the
     * counter moves past the value read after unpublishing it. */
    atomic_store(&s_dac, NULL);
    const unsigned seen = atomic_load(&s_play_loops);
    const int64_t deadline = esp_timer_get_time() + (int64_t)PLAY_STOP_WAIT_MS * 1000;
    while (atomic_load(&s_play_loops) == seen && esp_timer_get_time() < deadline) {
        vTaskDelay(1);   /* One tick, whatever the tick rate. */
    }
    if (atomic_load(&s_play_loops) == seen) {
        ESP_LOGW(TAG, "playback did not release the speaker in time");
    }
    (void)esp_codec_dev_close(s_grok.dac->codec_dev);
    (void)esp_board_manager_deinit_device_by_name(DAC_DEVICE);
    s_grok.dac = NULL;
    s_grok.speaker = false;
    if (app_pet_mic_start() != ESP_OK) {
        ESP_LOGW(TAG, "microphone did not restart");
    }
}

/* ---- Phases (update thread) -------------------------------------------- */

static void enter(app_grok_phase_t phase, int64_t now)
{
    s_grok.phase = phase;
    s_grok.phase_ms = now;
}

static void fail(app_grok_error_t error, int64_t now)
{
    atomic_store(&s_capture, false);
    atomic_store(&s_turn, 0);
    close_speaker();
    s_grok.error = error;
    enter(APP_GROK_ERROR, now);
}

static app_grok_error_t map_error(unsigned code)
{
    switch (code) {
    case GROK_LINK_ERR_NO_KEY: return APP_GROK_ERR_NO_KEY;
    case GROK_LINK_ERR_QUOTA: return APP_GROK_ERR_QUOTA;
    case GROK_LINK_ERR_NOT_PAIRED: return APP_GROK_ERR_NOT_PAIRED;
    default: return APP_GROK_ERR_FAILED;
    }
}

/* A bridge error for the current turn (or for the link) since the last call. */
static app_grok_error_t take_error(void)
{
    const unsigned packed = atomic_exchange(&s_error, 0);
    if (!packed) {
        return APP_GROK_ERR_NONE;
    }
    const unsigned turn = packed >> 8;
    if (turn && turn != atomic_load(&s_turn)) {
        return APP_GROK_ERR_NONE;   /* A cancelled turn's late error. */
    }
    return map_error(packed & 0xff);
}

/* Cancel what is in flight and start listening for a new turn. */
static void start_turn(int64_t now)
{
    const unsigned old = atomic_load(&s_turn);
    if (old) {
        (void)grok_link_command(GROK_FRAME_CANCEL, (uint8_t)old);
    }
    close_speaker();
    s_grok.turn = (uint8_t)(s_grok.turn % TURN_LIMIT + 1);
    atomic_store(&s_turn, s_grok.turn);
    if (!grok_link_command(GROK_FRAME_TALK, s_grok.turn)) {
        fail(APP_GROK_ERR_FAILED, now);
        return;
    }
    atomic_store(&s_capture, true);
    enter(APP_GROK_LISTENING, now);
}

static void finish_talk(int64_t now)
{
    atomic_store(&s_capture, false);
    if (now - s_grok.phase_ms < MIN_TALK_MS) {
        (void)grok_link_command(GROK_FRAME_CANCEL, s_grok.turn);
        fail(APP_GROK_ERR_SHORT, now);
        return;
    }
    if (!grok_link_command(GROK_FRAME_SEND, s_grok.turn)) {
        fail(APP_GROK_ERR_FAILED, now);
        return;
    }
    enter(APP_GROK_THINKING, now);
}

static void idle_phase(grok_link_state_t link, int64_t now)
{
    const app_grok_phase_t want = link == GROK_LINK_UP ? APP_GROK_READY
                                  : link == GROK_LINK_SEARCHING ? APP_GROK_SEARCHING : APP_GROK_NO_WIFI;
    if (s_grok.phase != want) {
        enter(want, now);
    }
}

static void thinking(bool press, grok_link_state_t link, int64_t now)
{
    const unsigned turn = s_grok.turn;
    const bool done = atomic_load(&s_turn_done) == turn;
    const bool has_audio = atomic_load(&s_audio_turn) == turn;
    const size_t queued = has_audio ? grok_ring_used(&s_down) : 0;
    if (press) {
        start_turn(now);
    } else if (queued >= PREBUFFER_BYTES || (done && queued)) {
        if (open_speaker()) {
            enter(APP_GROK_SPEAKING, now);
        } else {
            (void)grok_link_command(GROK_FRAME_CANCEL, (uint8_t)turn);
            fail(APP_GROK_ERR_SPEAKER, now);
        }
    } else if (done) {
        atomic_store(&s_turn, 0);
        enter(APP_GROK_READY, now);   /* Grok had nothing to say. */
    } else if (link != GROK_LINK_UP) {
        fail(APP_GROK_ERR_FAILED, now);
    } else if (now - s_grok.phase_ms >= THINK_TIMEOUT_MS) {
        (void)grok_link_command(GROK_FRAME_CANCEL, (uint8_t)turn);
        fail(APP_GROK_ERR_TIMEOUT, now);
    }
}

static void speaking(bool press, grok_link_state_t link, int64_t now)
{
    if (press) {
        start_turn(now);   /* Barge in: stop the answer and listen. */
        return;
    }
    const bool finished = atomic_load(&s_turn_done) == s_grok.turn || link != GROK_LINK_UP;
    if (grok_ring_used(&s_down)) {
        s_grok.empty_ms = 0;
        return;
    }
    if (!s_grok.empty_ms) {
        s_grok.empty_ms = now;   /* Ran dry: the answer ended or the bridge is slow. */
    } else if (finished && now - s_grok.empty_ms >= TAIL_MS) {
        close_speaker();
        atomic_store(&s_turn, 0);
        enter(APP_GROK_READY, now);
    } else if (!finished && now - s_grok.empty_ms >= THINK_TIMEOUT_MS) {
        (void)grok_link_command(GROK_FRAME_CANCEL, s_grok.turn);
        fail(APP_GROK_ERR_TIMEOUT, now);
    }
}

/* ---- Public ------------------------------------------------------------- */

static esp_err_t allocate_rings(void)
{
    if (s_up.buf) {
        return ESP_OK;
    }
    s_up.buf = heap_caps_malloc(UPLINK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_down.buf = heap_caps_malloc(DOWNLINK_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_up.buf || !s_down.buf) {
        heap_caps_free(s_up.buf);
        heap_caps_free(s_down.buf);
        s_up.buf = NULL;
        s_down.buf = NULL;
        return ESP_ERR_NO_MEM;
    }
    s_up.size = UPLINK_BYTES;
    s_down.size = DOWNLINK_BYTES;
    return ESP_OK;
}

static void stop_playback(void)
{
    if (!s_play_task) {
        return;
    }
    atomic_store(&s_play_run, false);
    if (xSemaphoreTake(s_play_done, pdMS_TO_TICKS(PLAY_STOP_WAIT_MS)) == pdTRUE) {
        s_play_task = NULL;
    } else {
        ESP_LOGE(TAG, "playback task did not stop");
    }
}

esp_err_t app_grok_open(void)
{
    if (s_grok.open) {
        return ESP_OK;
    }
    if (!s_grok.links_ok || s_play_task) {
        return ESP_ERR_INVALID_STATE;   /* A task from the last visit is still running. */
    }
    esp_err_t err = allocate_rings();
    if (err == ESP_OK && !s_play_done && !(s_play_done = xSemaphoreCreateBinary())) {
        err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        return err;
    }
    /* No task touches the rings yet, so they can be emptied directly. */
    atomic_store(&s_up.head, 0);
    atomic_store(&s_up.tail, 0);
    atomic_store(&s_down.head, 0);
    atomic_store(&s_down.tail, 0);
    atomic_store(&s_capture, false);
    atomic_store(&s_turn, 0);
    atomic_store(&s_audio_turn, 0);
    atomic_store(&s_turn_done, 0);
    atomic_store(&s_error, 0);
    atomic_store(&s_dac, NULL);
    atomic_store(&s_play_run, true);
    if (xTaskCreate(play_task, "grok_play", PLAY_TASK_STACK, NULL, PLAY_TASK_PRIORITY, &s_play_task) != pdPASS) {
        s_play_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    const grok_link_handlers_t handlers = {
        .on_audio = on_audio, .on_turn_end = on_turn_end, .on_error = on_error,
    };
    err = grok_link_start(&handlers, &s_up);
    if (err != ESP_OK) {
        stop_playback();
        return err;
    }
    app_pet_mic_set_sink(mic_sink, NULL);
    const uint8_t turn = s_grok.turn;
    s_grok = (grok_t) {.open = true, .links_ok = false, .phase = APP_GROK_SEARCHING, .turn = turn};
    return ESP_OK;
}

void app_grok_close(void)
{
    if (!s_grok.open) {
        return;
    }
    atomic_store(&s_capture, false);
    atomic_store(&s_turn, 0);          /* Releases a link task waiting for room. */
    app_pet_mic_set_sink(NULL, NULL);
    s_grok.links_ok = grok_link_stop();
    close_speaker();
    stop_playback();
    (void)app_pet_mic_start();         /* No-op when already running. */
    s_grok.open = false;
}

void app_grok_update(bool hold, int64_t now_ms, app_grok_status_t *out)
{
    if (!out) {
        return;
    }
    if (!s_grok.open) {
        /* app_grok_open() failed for this visit. */
        *out = (app_grok_status_t) {.phase = APP_GROK_ERROR, .error = APP_GROK_ERR_FAILED};
        return;
    }
    const bool press = hold && !s_grok.hold_seen;
    const bool release = !hold && s_grok.hold_seen;
    s_grok.hold_seen = hold;
    const grok_link_state_t link = grok_link_state();
    const app_grok_error_t error = take_error();
    if (error != APP_GROK_ERR_NONE && s_grok.phase != APP_GROK_ERROR) {
        if (s_grok.phase == APP_GROK_LISTENING || s_grok.phase == APP_GROK_THINKING ||
                s_grok.phase == APP_GROK_SPEAKING) {
            (void)grok_link_command(GROK_FRAME_CANCEL, s_grok.turn);
        }
        fail(error, now_ms);
    }
    switch (s_grok.phase) {
    case APP_GROK_LISTENING:
        if (link != GROK_LINK_UP) {
            fail(APP_GROK_ERR_FAILED, now_ms);
        } else if (release || now_ms - s_grok.phase_ms >= MAX_TALK_MS) {
            finish_talk(now_ms);
        }
        break;
    case APP_GROK_THINKING:
        thinking(press, link, now_ms);
        break;
    case APP_GROK_SPEAKING:
        speaking(press, link, now_ms);
        break;
    case APP_GROK_ERROR:
        if (press && link == GROK_LINK_UP) {
            start_turn(now_ms);
        } else if (now_ms - s_grok.phase_ms >= ERROR_SHOW_MS) {
            idle_phase(link, now_ms);
        }
        break;
    default:
        idle_phase(link, now_ms);
        if (press && link == GROK_LINK_UP) {
            start_turn(now_ms);
        }
        break;
    }
    int level = 0;
    if (s_grok.phase == APP_GROK_LISTENING) {
        level = atomic_load(&s_mic_level);
    } else if (s_grok.phase == APP_GROK_SPEAKING) {
        level = atomic_load(&s_play_level);
    }
    *out = (app_grok_status_t) {
        .phase = s_grok.phase,
        .error = s_grok.phase == APP_GROK_ERROR ? s_grok.error : APP_GROK_ERR_NONE,
        .level = (float)level / LEVEL_SCALE,
    };
}
