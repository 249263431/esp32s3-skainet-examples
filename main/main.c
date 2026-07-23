/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "voice_data.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_process_sdkconfig.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "driver/i2s_std.h"
#include "freertos/semphr.h"
#include "speech_commands_action.h"
#include "model_path.h"
#include "esp_tts.h"
#include "esp_tts_voice_xiaole.h"
#include "esp_tts_voice_template.h"
#include "esp_partition.h"
#include "spi_flash_mmap.h"

// ================================================================
// 全局变量
// ================================================================
i2s_chan_handle_t rx_chan = NULL;
i2s_chan_handle_t tx_chan = NULL;  // 新增：发送通道

int wakeup_flag = 0;
volatile voice_id_t voice_request = VOICE_NONE;  // 语音播放请求（feed_Task 处理）
volatile int voice_is_playing = 0;                // 语音正在播放标志（detect_Task 判断）
static const esp_afe_sr_iface_t *afe_handle = NULL;
static esp_afe_sr_data_t *afe_data = NULL;
static volatile int task_flag = 0;
static SemaphoreHandle_t feed_ready_sem = NULL;
srmodel_list_t *models = NULL;

// TTS voice table — populated at boot with pre-synthesized PCM
#define VOICE_TABLE_SIZE 11
voice_entry_t voice_table[VOICE_TABLE_SIZE] = {0};

// ================================================================
// 音效播放器 — MAX98357A I²S 输出 (仅保留语音播放和静音冲刷)
// ================================================================
// 静音策略：BCLK/LRCLK 持续运行（TX 不能禁用，否则 RX 丢时钟），写全零数据
#define SAMPLE_RATE         16000
#define CHUNK_SAMPLES       256          // 每块 256 采样 ≈ 16ms，内存恒定 ~2KB

static int32_t silence_buf[CHUNK_SAMPLES * 2];

// 冲刷 DMA：连续写多块全零数据覆盖全部描述符，确保功放彻底静音
static void sound_flush(void)
{
    memset(silence_buf, 0, sizeof(silence_buf));
    const size_t sz = CHUNK_SAMPLES * 2 * sizeof(int32_t);
    for (int j = 0; j < 6; j++) {
        size_t written = 0;
        i2s_channel_write(tx_chan, silence_buf, sz, &written, portMAX_DELAY);
    }
}

// 语音播放请求（非阻塞，feed_Task 内异步执行，避免阻塞检测管线）

void feed_Task(void *arg)
{
    esp_afe_sr_data_t *afe_data = arg;
    int audio_chunksize = afe_handle->get_feed_chunksize(afe_data);
    int nch = afe_handle->get_feed_channel_num(afe_data);

    // INMP441: 24-bit 有符号 I²S，需 64 SCK/帧 → slot_bit_width=32
    // 读取 32-bit 立体声，软件提取右声道 + 转为 16-bit 喂给 AFE
    int i2s_read_size = audio_chunksize * sizeof(int32_t) * 2;  // 2 channels × 32-bit
    int32_t *i2s_buff = malloc(i2s_read_size);
    int16_t *feed_buff = malloc(audio_chunksize * sizeof(int16_t));
    // 语音播放立体声缓冲区（预分配，避免循环内反复 malloc/free）
    int32_t *stereo_buff = malloc(audio_chunksize * 2 * sizeof(int32_t));
    assert(i2s_buff && feed_buff && stereo_buff);

    // 语音播放状态
    const int16_t *voice_pcm = NULL;
    int voice_remain = 0;
    voice_id_t voice_playing_id = VOICE_NONE;

    // 预分配静音缓冲区（语音播放期间喂给 AFE，避免扬声器回声）
    int16_t *silence_feed = calloc(audio_chunksize, sizeof(int16_t));
    assert(silence_feed);

    // 等待 detect_Task 初始化完成再开始喂数据
    xSemaphoreTake(feed_ready_sem, portMAX_DELAY);

    while (task_flag) {
        size_t bytes_read = 0;
        // portMAX_DELAY 阻塞等待 DMA 攒够数据，同时自动让出 CPU 避免 WDT
        esp_err_t ret = i2s_channel_read(rx_chan, (uint8_t *)i2s_buff, i2s_read_size, &bytes_read, portMAX_DELAY);

        if (ret != ESP_OK || bytes_read != i2s_read_size) continue;

        // 检查是否有新语音请求（仅在空闲时接受）
        if (voice_request != VOICE_NONE && voice_pcm == NULL) {
            voice_id_t id = voice_request;
            voice_request = VOICE_NONE;   // 原子读走请求
            int table_size = sizeof(voice_table) / sizeof(voice_table[0]);
            printf("[FEED] voice_request=%d, table_size=%d\n", (int)id, table_size);
            if (id >= 0 && id < table_size) {
                const voice_entry_t *v = &voice_table[id];
                printf("[FEED] voice_table[%d]: data=%p, length=%d\n",
                       (int)id, (void *)v->data, v->length);
                if (v->data && v->length > 0) {
                    voice_pcm = v->data;
                    voice_remain = v->length;
                    voice_playing_id = id;
                    voice_is_playing = 1;  // 通知 detect_Task 进入等待模式
                    sound_flush();  // 冲刷 TX DMA 残留
                    printf("[FEED] playing voice #%d, %d samples\n", (int)id, v->length);
                } else {
                    printf("[FEED] SKIP — voice_table[%d] has no data!\n", (int)id);
                }
            } else {
                printf("[FEED] SKIP — id %d out of range\n", (int)id);
            }
        }

        // ---- 阶段 1：语音播放 — 写 TX + 喂静音给 AFE（让 VAD 自然过渡）----
        if (voice_pcm != NULL) {
            int n = (voice_remain < audio_chunksize) ? voice_remain : audio_chunksize;

            // 构建立体声输出（16-bit mono → 32-bit stereo left-justified）
            for (int i = 0; i < n; i++) {
                int32_t val = (int32_t)voice_pcm[i] << 16;
                stereo_buff[i * 2]     = val;
                stereo_buff[i * 2 + 1] = val;
            }
            // 剩余填充静音
            for (int i = n; i < audio_chunksize; i++) {
                stereo_buff[i * 2]     = 0;
                stereo_buff[i * 2 + 1] = 0;
            }

            // 写语音到 TX
            size_t written = 0;
            i2s_channel_write(tx_chan, stereo_buff, audio_chunksize * 2 * sizeof(int32_t),
                              &written, portMAX_DELAY);

            voice_pcm    += n;
            voice_remain -= n;

            // 喂静音给 AFE — 避免扬声器回声污染 VAD/WakeNet
            afe_handle->feed(afe_data, silence_feed);

            // 语音播放完毕 → 直接进入命令模式
            if (voice_remain <= 0) {
                voice_id_t finished_id = voice_playing_id;
                voice_pcm = NULL;
                voice_playing_id = VOICE_NONE;
                sound_flush();  // 尾冲刷
                printf("[VOICE] played voice #%d (%d samples, %.2fs)\n",
                       (int)finished_id,
                       voice_table[finished_id].length,
                       (float)voice_table[finished_id].length / SAMPLE_RATE);
                voice_is_playing = 0;  // 最后才通知 detect_Task（确保日志先输出）
            }
        }
        // ---- 正常模式：提取麦克风音频喂给 AFE ----
        else {
            for (int i = 0; i < audio_chunksize; i++) {
                int32_t raw_r = i2s_buff[i * 2 + 1];           // right channel 32-bit
                feed_buff[i] = (int16_t)((uint32_t)raw_r >> 16); // top 16 bits → int16_t
            }
            afe_handle->feed(afe_data, feed_buff);
        }
    }
    if (i2s_buff) free(i2s_buff);
    if (feed_buff) free(feed_buff);
    if (stereo_buff) free(stereo_buff);
    if (silence_feed) free(silence_feed);
    vTaskDelete(NULL);
}

void detect_Task(void *arg)
{
    esp_afe_sr_data_t *afe_data = arg;
    vTaskDelay(pdMS_TO_TICKS(100));

    int afe_chunksize = afe_handle->get_fetch_chunksize(afe_data);
    char *mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_CHINESE);
    printf("multinet:%s\n", mn_name);
    esp_mn_iface_t *multinet = esp_mn_handle_from_name(mn_name);
    model_iface_data_t *model_data = multinet->create(mn_name, 6000);
    esp_mn_commands_update_from_sdkconfig(multinet, model_data);
    int mu_chunksize = multinet->get_samp_chunksize(model_data);
    assert(mu_chunksize == afe_chunksize);

    multinet->print_active_speech_commands(model_data);
    printf("------------detect start------------\n");
    // 初始化完成，通知 feed_Task 开始喂数据
    xSemaphoreGive(feed_ready_sem);

    int multinet_need_clean = 0;   // 延迟清理标志
    int waiting_for_voice = 0;     // 等待 voice_is_playing 变为 1（防止竞争条件）
    int voice_was_playing = 0;     // 检测 voice_is_playing 下降沿

    while (task_flag) {
        afe_fetch_result_t* res = afe_handle->fetch(afe_data); 
        if (!res || res->ret_value == ESP_FAIL) {
            printf("fetch error!\n");
            continue; 
        }

        // 未唤醒：检测唤醒词
        if (!wakeup_flag) {
            if (res->wakeup_state == WAKENET_DETECTED) {
                printf("WAKEWORD DETECTED\n");
                wakeup_flag = 1;
                multinet_need_clean = 1;
                waiting_for_voice = 1;
                voice_request = VOICE_HAODE;   // 非阻塞：feed_Task 异步播放
            }
        }
        // 已唤醒：检测命令词
        else {
            // 等待 feed_Task 响应 voice_request 并设置 voice_is_playing
            if (waiting_for_voice) {
                if (voice_is_playing) {
                    waiting_for_voice = 0;  // 语音播放已开始
                }
                continue;
            }

            // 语音播放期间：持续 fetch 排空 AFE 输出
            if (voice_is_playing) {
                voice_was_playing = 1;
                continue;
            }

            // 语音刚结束（下降沿）→ 立刻 clean Multinet
            // 无需排空：1.84s 播放期间已喂满静音，残留的 1-2 帧静音无害
            if (voice_was_playing) {
                voice_was_playing = 0;
                if (multinet_need_clean) {
                    multinet->clean(model_data);
                    multinet_need_clean = 0;
                    printf("------------command mode ready------------\n");
                }
            }

            if (multinet_need_clean) {
                multinet->clean(model_data);
                multinet_need_clean = 0;
                printf("------------command mode ready------------\n");
            }
            esp_mn_state_t mn_state = multinet->detect(model_data, res->data);

            if (mn_state == ESP_MN_STATE_DETECTED) {
                esp_mn_results_t *mn_result = multinet->get_results(model_data);
                for (int i = 0; i < mn_result->num; i++) {
                    printf("TOP %d, command_id: %d, phrase_id: %d, string:%s prob: %f\n", 
                    i+1, mn_result->command_id[i], mn_result->phrase_id[i], mn_result->string, mn_result->prob[i]);
                }
                speech_commands_action(mn_result->command_id[0], mn_result->string);
                printf("-----------listening-----------\n");
            }

            if (mn_state == ESP_MN_STATE_TIMEOUT) {
                esp_mn_results_t *mn_result = multinet->get_results(model_data);
                printf("timeout, string:%s\n", mn_result->string);
                afe_handle->enable_wakenet(afe_data);
                wakeup_flag = 0;
                printf("-----------awaits to be waken up-----------\n");
            }
        }
    }
    if (model_data) {
        multinet->destroy(model_data);
        model_data = NULL;
    }
    printf("detect exit\n");
    vTaskDelete(NULL);
}

/**
 * @brief Pre-synthesize TTS text into PCM buffer (16kHz mono 16-bit)
 * @return heap-allocated buffer, or NULL on failure
 */
static int16_t* tts_synthesize(esp_tts_handle_t tts, const char *text, int *out_len)
{
    if (!esp_tts_parse_chinese(tts, text)) {
        printf("[TTS] Parse '%s' failed\n", text);
        *out_len = 0;
        return NULL;
    }

    // First pass: count total samples
    int total = 0;
    int len = 0;
    while (1) {
        esp_tts_stream_play(tts, &len, 3);
        if (len <= 0) break;
        total += len;
    }
    esp_tts_stream_reset(tts);

    if (total == 0) {
        *out_len = 0;
        return NULL;
    }

    // Allocate buffer
    int16_t *buf = malloc(total * sizeof(int16_t));
    if (!buf) {
        printf("[TTS] malloc(%d) failed\n", total * (int)sizeof(int16_t));
        *out_len = 0;
        return NULL;
    }

    // Second pass: synthesize again and fill buffer
    if (!esp_tts_parse_chinese(tts, text)) {
        free(buf);
        *out_len = 0;
        return NULL;
    }
    int pos = 0;
    len = 0;
    while (1) {
        short *pcm = esp_tts_stream_play(tts, &len, 3);
        if (len <= 0) break;
        memcpy(buf + pos, pcm, len * sizeof(int16_t));
        pos += len;
    }
    esp_tts_stream_reset(tts);

    *out_len = total;
    return buf;
}

void app_main()
{
    led_init();  // 初始化 LED（GPIO 19，低电平点亮）
    models = esp_srmodel_init("model");

    // 一次调用同时创建 TX+RX（都是 MASTER，共享同一控制器时钟）
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx_chan, &rx_chan));

    // GPIO 配置（TX/RX 共享 BCLK=16, WS=17）
    i2s_std_gpio_config_t gpio_cfg = {
        .mclk = I2S_GPIO_UNUSED,
        .bclk = 16,
        .ws   = 17,
        .dout = 18,  // GPIO 18 接功放 DIN
        .din  = 13,
        .invert_flags = {
            .mclk_inv = false,
            .bclk_inv = false,
            .ws_inv = false,
        },
    };

    // TX: MSB/Left-Justified（MAX98357A 支持此格式），32-bit 立体声
    i2s_std_config_t tx_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(16000),
        .slot_cfg = I2S_STD_MSB_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = gpio_cfg,
    };

    // RX: 标准 Philips I²S（INMP441 格式），32-bit 立体声
    i2s_std_config_t rx_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(16000),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = gpio_cfg,
    };

    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx_chan, &tx_cfg));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx_chan, &rx_cfg));

    // RX 先使能（DMA 准备好），TX 后使能（产生 BCLK/WS 时钟）
    ESP_ERROR_CHECK(i2s_channel_enable(rx_chan));
    ESP_ERROR_CHECK(i2s_channel_enable(tx_chan));

    // I²S 使能后冲刷 DMA 缓冲，消除启动瞬间的爆音
    sound_flush();

    // ==================== TTS 预合成 ====================
    printf("[TTS] Initializing...\n");
    esp_partition_iterator_t part_iter = esp_partition_find(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "voice_data");
    const esp_partition_t *part;
    if (part_iter != NULL) {
        part = esp_partition_get(part_iter);
        esp_partition_iterator_release(part_iter);
        printf("[TTS] Found partition '%s' at 0x%lx, %lu KB\n",
               part->label, part->address, part->size / 1024);
    } else {
        printf("[TTS] FATAL: voice_data partition not found\n");
        abort();
    }

    // Memory-map voice data from flash (read-only)
    esp_partition_mmap_handle_t mmap_handle;
    const void *voice_data_addr;
    esp_err_t err = esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA,
                                        &voice_data_addr, &mmap_handle);
    if (err != ESP_OK) {
        printf("[TTS] mmap failed: %d\n", err);
        abort();
    }

    // Create TTS voice set
    esp_tts_voice_t *voice = esp_tts_voice_set_init(&esp_tts_voice_template,
        (int16_t *)voice_data_addr);
    if (!voice) {
        printf("[TTS] voice_set_init failed\n");
        abort();
    }

    // Create TTS handle
    esp_tts_handle_t tts_handle = esp_tts_create(voice);
    if (!tts_handle) {
        printf("[TTS] tts_create failed\n");
        abort();
    }
    printf("[TTS] Initialized OK\n");

    // Pre-synthesize 11 phrases into voice_table[]
    printf("[TTS] Pre-synthesizing phrases...\n");
    const char *phrases[] = {
        "我在",
        "电灯已打开",
        "电灯已关闭",
        "风机已打开",
        "风机已关闭",
        "风速一档",
        "风速二档",
        "风速三档",
        "左右摆风已打开",
        "左右摆风已关闭",
        "摆风已停止",
    };
    for (int i = 0; i < VOICE_TABLE_SIZE; i++) {
        int samples;
        int16_t *pcm = tts_synthesize(tts_handle, phrases[i], &samples);
        if (pcm && samples > 0) {
            voice_table[i].data = pcm;
            voice_table[i].length = samples;
            printf("[TTS] '%s' -> %d samples (%.2f s, %d bytes)\n",
                   phrases[i], samples, (float)samples / SAMPLE_RATE,
                   samples * (int)sizeof(int16_t));
        } else {
            printf("[TTS] FAILED: '%s'\n", phrases[i]);
            voice_table[i].data = NULL;
            voice_table[i].length = 0;
        }
    }

    // ==================== 启动语音：小智准备就绪 ====================
    printf("[TTS] Startup voice '小智准备就绪'...\n");
    int startup_len = 0;
    int16_t *startup_pcm = tts_synthesize(tts_handle, "小智准备就绪", &startup_len);
    if (startup_pcm && startup_len > 0) {
        // 分块播放，复用 I2S 立体声格式 (16-bit mono → 32-bit stereo left-justified)
        int32_t *stereo = malloc(CHUNK_SAMPLES * 2 * sizeof(int32_t));
        if (stereo) {
            int pos = 0;
            while (pos < startup_len) {
                int n = (startup_len - pos < CHUNK_SAMPLES) ? (startup_len - pos) : CHUNK_SAMPLES;
                for (int i = 0; i < n; i++) {
                    int32_t val = (int32_t)startup_pcm[pos + i] << 16;
                    stereo[i * 2]     = val;
                    stereo[i * 2 + 1] = val;
                }
                for (int i = n; i < CHUNK_SAMPLES; i++) {
                    stereo[i * 2]     = 0;
                    stereo[i * 2 + 1] = 0;
                }
                size_t written = 0;
                i2s_channel_write(tx_chan, stereo, CHUNK_SAMPLES * 2 * sizeof(int32_t),
                                  &written, portMAX_DELAY);
                pos += n;
            }
            sound_flush();
            free(stereo);
            printf("[TTS] Startup voice played (%.2f s)\n",
                   (float)startup_len / SAMPLE_RATE);
        }
        free(startup_pcm);
    }
    printf("[TTS] Pre-synthesis complete\n");

    // TTS handle no longer needed after pre-synthesis
    esp_tts_destroy(tts_handle);
    esp_tts_voice_set_free(voice);
    printf("[TTS] Handle released\n");

    afe_config_t *afe_config = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    afe_handle = esp_afe_handle_from_config(afe_config);
    esp_afe_sr_data_t *afe_data = afe_handle->create_from_config(afe_config);
    afe_config_free(afe_config);

    task_flag = 1;
    feed_ready_sem = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(&detect_Task, "detect", 8 * 1024, (void*)afe_data, 6, NULL, 1);
    xTaskCreatePinnedToCore(&feed_Task, "feed", 8 * 1024, (void*)afe_data, 5, NULL, 0);
}