// SPDX-License-Identifier: Apache-2.0
/* ES8311 microphone loudness meter. The capture task owns every codec and I2S
 * resource from creation to release; other code only reads an atomic level or
 * receives blocks through the optional sink (see include/app_pet_mic.h). */
#include "app_pet_mic.h"

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include "driver/i2s_std.h"
#include "es8311_codec.h"
#include "esp_board_manager.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "pet_mic";

/* ESP-Mosaico audio wiring (BSP esp_mosaico.h; same on v1.0 and v1.2). */
enum {
    MIC_GPIO_MCLK = 54,
    MIC_GPIO_BCLK = 37,
    MIC_GPIO_WS = 49,
    MIC_GPIO_DIN = 40,
    SPEAKER_GPIO_DOUT = 52,
    MIC_CODEC_ADDR = 0x32,       /* 8-bit form of 7-bit 0x19 (Board Manager: 50). */
    MIC_SAMPLE_RATE = 16000,
    MIC_CHANNELS = 2,
    MIC_BLOCK_FRAMES = MIC_SAMPLE_RATE / 50,  /* 20 ms blocks. */
    MIC_TASK_STACK = 4096,
    MIC_TASK_PRIORITY = 4,
    MIC_STOP_WAIT_MS = 500,
    LEVEL_NONE = INT32_MIN,
};
#define MIC_INPUT_GAIN_DB (30.0f)
#define MIC_FLOOR_DBFS (-100.0f)

typedef struct {
    i2s_chan_handle_t rx;
    const audio_codec_data_if_t *data_if;
    const audio_codec_ctrl_if_t *ctrl_if;
    const audio_codec_gpio_if_t *gpio_if;
    const audio_codec_if_t *codec_if;
    esp_codec_dev_handle_t dev;
} mic_hw_t;

/* Board Manager peripheral of the speaker ("i2s_audio_out" in the board's
 * board_peripherals.yaml); it shares MCLK/BCLK/WS with the microphone. */
#define SPEAKER_I2S_PERIPH "i2s_audio_out"

static TaskHandle_t s_task;
static _Atomic(app_pet_mic_sink_t) s_sink;
static void *s_sink_ctx;
static SemaphoreHandle_t s_done;
static atomic_bool s_running;
static atomic_int_least32_t s_peak_centi_db = LEVEL_NONE;

static void hw_release(mic_hw_t *hw)
{
    if (hw->dev) {
        (void)esp_codec_dev_close(hw->dev);
        esp_codec_dev_delete(hw->dev);
    }
    if (hw->codec_if) {
        (void)audio_codec_delete_codec_if(hw->codec_if);
    }
    if (hw->ctrl_if) {
        (void)audio_codec_delete_ctrl_if(hw->ctrl_if);
    }
    if (hw->gpio_if) {
        (void)audio_codec_delete_gpio_if(hw->gpio_if);
    }
    if (hw->data_if) {
        (void)audio_codec_delete_data_if(hw->data_if);
    }
    if (hw->rx) {
        (void)i2s_channel_disable(hw->rx);
        (void)i2s_del_channel(hw->rx);
    }
    *hw = (mic_hw_t) {
        0
    };
}

static esp_err_t open_i2s(mic_hw_t *hw)
{
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    esp_err_t err = i2s_new_channel(&chan, NULL, &hw->rx);
    if (err != ESP_OK) {
        return err;
    }
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(MIC_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = MIC_GPIO_MCLK,
            .bclk = MIC_GPIO_BCLK,
            .ws = MIC_GPIO_WS,
            .dout = I2S_GPIO_UNUSED,
            .din = MIC_GPIO_DIN,
        },
    };
    std.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    if ((err = i2s_channel_init_std_mode(hw->rx, &std)) != ESP_OK ||
            (err = i2s_channel_enable(hw->rx)) != ESP_OK) {
        return err;
    }
    i2s_chan_info_t info = {0};
    if ((err = i2s_channel_get_info(hw->rx, &info)) != ESP_OK) {
        return err;
    }
    audio_codec_i2s_cfg_t data_cfg = {
        .port = (uint8_t)info.id,
        .rx_handle = hw->rx,
    };
    hw->data_if = audio_codec_new_i2s_data(&data_cfg);
    return hw->data_if ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t open_codec(mic_hw_t *hw)
{
    void *bus = NULL;
    esp_err_t err = esp_board_manager_get_periph_handle("i2c_master", &bus);
    if (err != ESP_OK || !bus) {
        return err != ESP_OK ? err : ESP_ERR_INVALID_STATE;
    }
    audio_codec_i2c_cfg_t i2c_cfg = {
        .addr = MIC_CODEC_ADDR,
        .bus_handle = bus,
    };
    hw->ctrl_if = audio_codec_new_i2c_ctrl(&i2c_cfg);
    hw->gpio_if = audio_codec_new_gpio();
    if (!hw->ctrl_if || !hw->gpio_if) {
        return ESP_ERR_NO_MEM;
    }
    es8311_codec_cfg_t codec_cfg = {
        .ctrl_if = hw->ctrl_if,
        .gpio_if = hw->gpio_if,
        .sys_cfg = {.is_master = false, .no_mclk = false},
        .adc_cfg = {.digital_mic = false},
        .pa_cfg = {.pa_pin = -1},
    };
    hw->codec_if = es8311_codec_new(&codec_cfg);
    if (!hw->codec_if) {
        return ESP_FAIL;
    }
    esp_codec_dev_cfg_t dev_cfg = {
        .dev_type = ESP_CODEC_DEV_TYPE_IN,
        .codec_if = hw->codec_if,
        .data_if = hw->data_if,
    };
    hw->dev = esp_codec_dev_new(&dev_cfg);
    if (!hw->dev) {
        return ESP_ERR_NO_MEM;
    }
    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = 16,
        .channel = MIC_CHANNELS,
        .sample_rate = MIC_SAMPLE_RATE,
        .mclk_multiple = 256,
    };
    if (esp_codec_dev_open(hw->dev, &fs) != ESP_CODEC_DEV_OK) {
        return ESP_FAIL;
    }
    (void)esp_codec_dev_set_in_gain(hw->dev, MIC_INPUT_GAIN_DB);
    return ESP_OK;
}

/* Level of the louder slot in dBFS; @p out_slot names that slot. ES8311 drives
 * one slot, the other may be silent. */
static float block_dbfs(const int16_t *samples, size_t count, int *out_slot)
{
    double energy[MIC_CHANNELS] = {0};
    for (size_t i = 0; i + 1 < count; i += MIC_CHANNELS) {
        energy[0] += (double)samples[i] * samples[i];
        energy[1] += (double)samples[i + 1] * samples[i + 1];
    }
    *out_slot = energy[1] > energy[0] ? 1 : 0;
    const double frames = (double)(count / MIC_CHANNELS);
    const double louder = energy[*out_slot];
    const double rms = frames > 0.0 ? sqrt(louder / frames) : 0.0;
    if (rms < 1.0) {
        return MIC_FLOOR_DBFS;
    }
    const float db = (float)(20.0 * log10(rms / 32768.0));
    return db < MIC_FLOOR_DBFS ? MIC_FLOOR_DBFS : db;
}

/* Hand the louder slot of one block to the sink as mono PCM. */
static void feed_sink(const int16_t *block, size_t count, int slot)
{
    const app_pet_mic_sink_t sink = atomic_load_explicit(&s_sink, memory_order_acquire);
    if (!sink) {
        return;
    }
    static int16_t mono[MIC_BLOCK_FRAMES];
    size_t frames = 0;
    for (size_t i = (size_t)slot; i < count && frames < MIC_BLOCK_FRAMES; i += MIC_CHANNELS) {
        mono[frames++] = block[i];
    }
    sink(mono, frames, s_sink_ctx);
}

static void publish_peak(float db)
{
    const int_least32_t centi = (int_least32_t)lroundf(db * 100.0f);
    int_least32_t old = atomic_load_explicit(&s_peak_centi_db, memory_order_relaxed);
    while ((old == LEVEL_NONE || centi > old) &&
            !atomic_compare_exchange_weak_explicit(&s_peak_centi_db, &old, centi,
                    memory_order_release, memory_order_relaxed)) {
    }
}

static void capture_task(void *arg)
{
    (void)arg;
    static int16_t block[MIC_BLOCK_FRAMES * MIC_CHANNELS];
    mic_hw_t hw = {0};
    esp_err_t err = open_i2s(&hw);
    if (err == ESP_OK) {
        err = open_codec(&hw);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "microphone unavailable: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "listening at %d Hz, gain %.0f dB", MIC_SAMPLE_RATE, MIC_INPUT_GAIN_DB);
    }
    while (err == ESP_OK && atomic_load_explicit(&s_running, memory_order_acquire)) {
        if (esp_codec_dev_read(hw.dev, block, sizeof(block)) != ESP_CODEC_DEV_OK) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        int slot = 0;
        const size_t count = sizeof(block) / sizeof(block[0]);
        publish_peak(block_dbfs(block, count, &slot));
        feed_sink(block, count, slot);
    }
    hw_release(&hw);
    atomic_store(&s_peak_centi_db, LEVEL_NONE);
    xSemaphoreGive(s_done);
    vTaskSuspend(NULL);
}

esp_err_t app_pet_mic_start(void)
{
    if (s_task) {
        return ESP_OK;
    }
    if (!s_done && !(s_done = xSemaphoreCreateBinary())) {
        return ESP_ERR_NO_MEM;
    }
    atomic_store(&s_peak_centi_db, LEVEL_NONE);
    atomic_store(&s_running, true);
    if (xTaskCreate(capture_task, "pet_mic", MIC_TASK_STACK, NULL, MIC_TASK_PRIORITY,
                    &s_task) != pdPASS) {
        atomic_store(&s_running, false);
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool app_pet_mic_take_level(float *out_dbfs)
{
    if (!out_dbfs || !s_task) {
        return false;
    }
    const int_least32_t centi = atomic_exchange_explicit(&s_peak_centi_db, LEVEL_NONE,
                                                         memory_order_acquire);
    if (centi == LEVEL_NONE) {
        return false;
    }
    *out_dbfs = (float)centi / 100.0f;
    return true;
}

void app_pet_mic_set_sink(app_pet_mic_sink_t sink, void *ctx)
{
    /* The context is written before the function so the task never pairs a
     * new function with a stale context. */
    if (sink) {
        s_sink_ctx = ctx;
    }
    atomic_store_explicit(&s_sink, sink, memory_order_release);
}

esp_err_t app_pet_mic_return_clock_pins(void)
{
    if (s_task) {
        return ESP_ERR_INVALID_STATE;
    }
    i2s_chan_handle_t tx = NULL;
    esp_err_t err = esp_board_manager_get_periph_handle(SPEAKER_I2S_PERIPH, (void **)&tx);
    if (err != ESP_OK || !tx) {
        return err != ESP_OK ? err : ESP_ERR_INVALID_STATE;
    }
    const i2s_std_gpio_config_t pins = {
        .mclk = MIC_GPIO_MCLK,
        .bclk = MIC_GPIO_BCLK,
        .ws = MIC_GPIO_WS,
        .dout = SPEAKER_GPIO_DOUT,
        .din = I2S_GPIO_UNUSED,
    };
    /* Pins can only change on a stopped channel; the board leaves it running. */
    const bool was_running = i2s_channel_disable(tx) == ESP_OK;
    err = i2s_channel_reconfig_std_gpio(tx, &pins);
    if (was_running) {
        const esp_err_t restart = i2s_channel_enable(tx);
        if (err == ESP_OK) {
            err = restart;
        }
    }
    return err;
}

void app_pet_mic_stop(void)
{
    if (!s_task) {
        return;
    }
    atomic_store_explicit(&s_running, false, memory_order_release);
    if (xSemaphoreTake(s_done, pdMS_TO_TICKS(MIC_STOP_WAIT_MS)) == pdTRUE) {
        vTaskDelete(s_task);
    } else {
        ESP_LOGW(TAG, "capture task did not stop in time");
    }
    s_task = NULL;
}
