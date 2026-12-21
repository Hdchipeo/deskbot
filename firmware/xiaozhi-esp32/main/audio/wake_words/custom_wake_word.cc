#include "custom_wake_word.h"
#include "audio_service.h"
#include "system_info.h"
#include "assets.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_mn_iface.h>
#include <esp_mn_models.h>
#include <esp_mn_speech_commands.h>
#include <cJSON.h>

#include <algorithm>
#include <cstring>

#define TAG "CustomWakeWord"

CustomWakeWord::CustomWakeWord()
    : wake_word_opus_() {
}

CustomWakeWord::~CustomWakeWord() {
    running_ = false;
    stop_task_ = true;
    if (detect_task_ != nullptr) {
        xTaskNotifyGive(detect_task_);
        for (int wait_ms = 0; wait_ms < 500 && !detect_task_exited_.load(std::memory_order_acquire); wait_ms += 10) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        detect_task_ = nullptr;
    }
    if (detect_task_stack_ != nullptr) {
        heap_caps_free(detect_task_stack_);
        detect_task_stack_ = nullptr;
    }
    if (detect_task_buffer_ != nullptr) {
        heap_caps_free(detect_task_buffer_);
        detect_task_buffer_ = nullptr;
    }
    if (ring_buf_ != nullptr) {
        heap_caps_free(ring_buf_);
        ring_buf_ = nullptr;
    }

    if (multinet_model_data_ != nullptr && multinet_ != nullptr) {
        multinet_->destroy(multinet_model_data_);
        multinet_model_data_ = nullptr;
    }

    if (wake_word_encode_task_stack_ != nullptr) {
        heap_caps_free(wake_word_encode_task_stack_);
    }

    if (wake_word_encode_task_buffer_ != nullptr) {
        heap_caps_free(wake_word_encode_task_buffer_);
    }

    if (owns_models_ && models_ != nullptr) {
        esp_srmodel_deinit(models_);
    }
}

void CustomWakeWord::ParseWakenetModelConfig() {
    // Read index.json
    auto& assets = Assets::GetInstance();
    void* ptr = nullptr;
    size_t size = 0;
    if (!assets.GetAssetData("index.json", ptr, size)) {
        ESP_LOGE(TAG, "Failed to read index.json");
        return;
    }
    cJSON* root = cJSON_ParseWithLength(static_cast<char*>(ptr), size);
    if (root == nullptr) {
        ESP_LOGE(TAG, "Failed to parse index.json");
        return;
    }
    cJSON* multinet_model = cJSON_GetObjectItem(root, "multinet_model");
    if (cJSON_IsObject(multinet_model)) {
        cJSON* language = cJSON_GetObjectItem(multinet_model, "language");
        cJSON* duration = cJSON_GetObjectItem(multinet_model, "duration");
        cJSON* threshold = cJSON_GetObjectItem(multinet_model, "threshold");
        cJSON* commands = cJSON_GetObjectItem(multinet_model, "commands");
        if (cJSON_IsString(language)) {
            language_ = language->valuestring;
        }
        if (cJSON_IsNumber(duration)) {
            duration_ = duration->valueint;
        }
        if (cJSON_IsNumber(threshold)) {
            threshold_ = threshold->valuedouble;
        }
        if (cJSON_IsArray(commands)) {
            for (int i = 0; i < cJSON_GetArraySize(commands); i++) {
                cJSON* command = cJSON_GetArrayItem(commands, i);
                if (cJSON_IsObject(command)) {
                    cJSON* command_name = cJSON_GetObjectItem(command, "command");
                    cJSON* text = cJSON_GetObjectItem(command, "text");
                    cJSON* action = cJSON_GetObjectItem(command, "action");
                    if (cJSON_IsString(command_name) && cJSON_IsString(text) && cJSON_IsString(action)) {
                        commands_.push_back({command_name->valuestring, text->valuestring, action->valuestring});
                        ESP_LOGI(TAG, "Command: %s, Text: %s, Action: %s", command_name->valuestring, text->valuestring, action->valuestring);
                    }
                }
            }
        }
    }
    cJSON_Delete(root);
}


bool CustomWakeWord::Initialize(AudioCodec* codec, srmodel_list_t* models_list) {
    codec_ = codec;
    commands_.clear();

    if (models_list == nullptr) {
        language_ = "cn";
        models_ = esp_srmodel_init("model");
        owns_models_ = models_ != nullptr;
#ifdef CONFIG_CUSTOM_WAKE_WORD
        threshold_ = CONFIG_CUSTOM_WAKE_WORD_THRESHOLD / 100.0f;
        commands_.push_back({CONFIG_CUSTOM_WAKE_WORD, CONFIG_CUSTOM_WAKE_WORD_DISPLAY, "wake"});
#endif
    } else {
        models_ = models_list;
        ParseWakenetModelConfig();
    }

    if (models_ == nullptr || models_->num == -1) {
        ESP_LOGE(TAG, "Failed to initialize wakenet model");
        return false;
    }

    // 初始化 multinet (命令词识别)
    mn_name_ = esp_srmodel_filter(models_, ESP_MN_PREFIX, language_.c_str());
    if (mn_name_ == nullptr) {
        ESP_LOGW(TAG, "Language '%s' multinet not found, falling back to any multinet model", language_.c_str());
        mn_name_ = esp_srmodel_filter(models_, ESP_MN_PREFIX, NULL);
    }
    if (mn_name_ == nullptr) {
        ESP_LOGE(TAG, "Failed to initialize multinet, mn_name is nullptr");
        ESP_LOGI(TAG, "Please refer to https://pcn7cs20v8cr.feishu.cn/wiki/CpQjwQsCJiQSWSkYEvrcxcbVnwh to add custom wake word");
        return false;
    }

    ESP_LOGI(TAG, "Before MultiNet create (%s): PSRAM free=%uKB, largest=%uKB",
             mn_name_,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024));
    multinet_ = esp_mn_handle_from_name(mn_name_);
    multinet_model_data_ = multinet_->create(mn_name_, duration_);
    if (multinet_model_data_ == nullptr) {
        ESP_LOGE(TAG, "Failed to create MultiNet model '%s' (PSRAM free=%uKB)",
                 mn_name_,
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
        return false;
    }
    ESP_LOGI(TAG, "After MultiNet create: PSRAM free=%uKB, largest=%uKB",
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024));
    multinet_->set_det_threshold(multinet_model_data_, threshold_);
    const size_t chunksize = static_cast<size_t>(multinet_->get_samp_chunksize(multinet_model_data_));
    chunk_buf_.resize(chunksize);
    if (esp_mn_commands_clear() != ESP_OK) {
        ESP_LOGI(TAG, "Allocating MultiNet command table for '%s'", mn_name_);
        esp_mn_commands_alloc(multinet_, multinet_model_data_);
        esp_mn_commands_clear();
    }
    for (size_t i = 0; i < commands_.size(); i++) {
        esp_err_t add_err = esp_mn_commands_add(static_cast<int>(i) + 1, commands_[i].command.c_str());
        if (add_err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to register wake command #%u ('%s'): %s",
                     static_cast<unsigned>(i + 1), commands_[i].command.c_str(), esp_err_to_name(add_err));
        }
    }
    esp_mn_commands_update();
    
    multinet_->print_active_speech_commands(multinet_model_data_);
#if CONFIG_SEND_WAKE_WORD_DATA
    if (!wake_word_audio_cache_.Initialize(16000 * 2)) {
        ESP_LOGW(TAG, "Wake-word audio upload disabled: PSRAM cache allocation failed");
    }
#endif

    if (ring_buf_ == nullptr) {
        ring_buf_ = static_cast<int16_t*>(
            heap_caps_malloc(kRingCapacitySamples * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (detect_task_stack_ == nullptr) {
        detect_task_stack_ = static_cast<StackType_t*>(
            heap_caps_malloc(kDetectTaskStackBytes, MALLOC_CAP_SPIRAM));
    }
    if (detect_task_buffer_ == nullptr) {
        detect_task_buffer_ = static_cast<StaticTask_t*>(
            heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL));
    }
    if (ring_buf_ == nullptr || detect_task_stack_ == nullptr || detect_task_buffer_ == nullptr) {
        ESP_LOGE(TAG, "Failed to allocate async MultiNet worker buffers");
        return false;
    }

    stop_task_.store(false, std::memory_order_release);
    detect_task_exited_.store(false, std::memory_order_release);
#if CONFIG_SOC_CPU_CORES_NUM > 1
    detect_task_ = xTaskCreateStaticPinnedToCore(
        [](void* arg) {
            static_cast<CustomWakeWord*>(arg)->DetectTask();
        },
        "mn_detect", kDetectTaskStackBytes, this, 1, detect_task_stack_, detect_task_buffer_, 0);
#else
    detect_task_ = xTaskCreateStatic(
        [](void* arg) {
            static_cast<CustomWakeWord*>(arg)->DetectTask();
        },
        "mn_detect", kDetectTaskStackBytes, this, 1, detect_task_stack_, detect_task_buffer_);
#endif
    if (detect_task_ == nullptr) {
        detect_task_exited_.store(true, std::memory_order_release);
        ESP_LOGE(TAG, "Failed to create mn_detect task");
        return false;
    }
    ESP_LOGI(TAG, "Async MultiNet worker started (ring=32KB PSRAM, core=0, prio=1)");
    return true;
}

void CustomWakeWord::OnWakeWordDetected(std::function<void(const std::string& wake_word)> callback) {
    wake_word_detected_callback_ = callback;
}

std::vector<std::string> CustomWakeWord::GetWakeWords() const {
    std::vector<std::string> words;
    if (multinet_model_data_ == nullptr) {
        return words;
    }
    for (const auto& command : commands_) {
        if (command.action == "wake" && !command.text.empty()) {
            words.push_back(command.text);
        }
    }
    return words;
}

void CustomWakeWord::Start() {
    reset_requested_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
}

void CustomWakeWord::Stop() {
    running_.store(false, std::memory_order_release);
    reset_requested_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(ring_mutex_);
        ring_tail_ = ring_head_;
    }
    if (detect_task_ != nullptr) {
        xTaskNotifyGive(detect_task_);
    }
}

void CustomWakeWord::ResetDetector() {
    reset_requested_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(ring_mutex_);
        ring_tail_ = ring_head_;
    }
    if (detect_task_ != nullptr) {
        xTaskNotifyGive(detect_task_);
    }
}

void CustomWakeWord::Feed(const std::vector<int16_t>& data) {
    FeedSamples(data.data(), data.size(), false);
}

void CustomWakeWord::FeedMono(const int16_t* data, size_t samples) {
    FeedSamples(data, samples, true);
}

void CustomWakeWord::FeedSamples(const int16_t* data, size_t samples, bool mono) {
    if (multinet_model_data_ == nullptr || ring_buf_ == nullptr || data == nullptr || samples == 0 ||
        !running_.load(std::memory_order_acquire)) {
        return;
    }

    constexpr size_t kMask = kRingCapacitySamples - 1U;
    {
        std::lock_guard<std::mutex> lock(ring_mutex_);
        if (!running_.load(std::memory_order_relaxed)) {
            return;
        }
        const int ch = (!mono && codec_ != nullptr) ? std::max(1, codec_->input_channels()) : 1;
        if (ch == 1) {
            const int16_t* src = data;
            size_t count = samples;
            if (count > kRingCapacitySamples) {
                src += (count - kRingCapacitySamples);
                count = kRingCapacitySamples;
            }
            const size_t avail = ring_head_ - ring_tail_;
            if (avail + count > kRingCapacitySamples) {
                ring_tail_ = ring_head_ + count - kRingCapacitySamples;
            }
            const size_t head_idx = ring_head_ & kMask;
            const size_t first = std::min(count, kRingCapacitySamples - head_idx);
            std::memcpy(ring_buf_ + head_idx, src, first * sizeof(int16_t));
            if (count > first) {
                std::memcpy(ring_buf_, src + first, (count - first) * sizeof(int16_t));
            }
            ring_head_ += count;
        } else {
            for (size_t i = 0; i < samples; i += static_cast<size_t>(ch)) {
                ring_buf_[ring_head_ & kMask] = data[i];
                ++ring_head_;
                if ((ring_head_ - ring_tail_) > kRingCapacitySamples) {
                    ++ring_tail_;
                }
            }
        }
    }
    if (detect_task_ != nullptr) {
        xTaskNotifyGive(detect_task_);
    }
}

void CustomWakeWord::DetectTask() {
    constexpr size_t kMask = kRingCapacitySamples - 1U;
    const size_t chunksize = chunk_buf_.size();

    while (!stop_task_.load(std::memory_order_acquire)) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
        if (stop_task_.load(std::memory_order_acquire)) {
            break;
        }
        if (reset_requested_.exchange(false, std::memory_order_acq_rel)) {
            {
                std::lock_guard<std::mutex> lock(ring_mutex_);
                ring_tail_ = ring_head_;
            }
            multinet_->clean(multinet_model_data_);
        }

        uint32_t consecutive_chunks = 0U;
        while (running_.load(std::memory_order_acquire) &&
               !stop_task_.load(std::memory_order_acquire)) {
            if (reset_requested_.exchange(false, std::memory_order_acq_rel)) {
                {
                    std::lock_guard<std::mutex> lock(ring_mutex_);
                    ring_tail_ = ring_head_;
                }
                multinet_->clean(multinet_model_data_);
                break;
            }

            bool have_chunk = false;
            {
                std::lock_guard<std::mutex> lock(ring_mutex_);
                size_t avail = ring_head_ - ring_tail_;
                if (avail >= chunksize && chunksize > 0) {
                    if (avail > kMaxQueuedSamples) {
                        // Drop oldest backlog so wake latency stays under ~0.5 s under heavy load
                        ring_tail_ = ring_head_ - 8192;
                    }
                    const size_t tail_idx = ring_tail_ & kMask;
                    const size_t first = std::min(chunksize, kRingCapacitySamples - tail_idx);
                    std::memcpy(chunk_buf_.data(), ring_buf_ + tail_idx, first * sizeof(int16_t));
                    if (chunksize > first) {
                        std::memcpy(chunk_buf_.data() + first, ring_buf_, (chunksize - first) * sizeof(int16_t));
                    }
                    ring_tail_ += chunksize;
                    have_chunk = true;
                }
            }
            if (!have_chunk) {
                break;
            }

#if CONFIG_SEND_WAKE_WORD_DATA
            wake_word_audio_cache_.Store(chunk_buf_.data(), chunksize);
#endif

            const int64_t det_t0_us = esp_timer_get_time();
            esp_mn_state_t mn_state = multinet_->detect(multinet_model_data_, chunk_buf_.data());
            const int64_t det_us = esp_timer_get_time() - det_t0_us;
            if (mn_state == ESP_MN_STATE_DETECTED) {
                std::string detected_word;
                esp_mn_results_t* mn_result = multinet_->get_results(multinet_model_data_);
                for (int i = 0; mn_result != nullptr && i < mn_result->num &&
                                running_.load(std::memory_order_acquire);
                     ++i) {
                    ESP_LOGI(TAG, "Custom wake word detected: command_id=%d, string=%s, prob=%f",
                             mn_result->command_id[i],
                             mn_result->string ? mn_result->string : "",
                             mn_result->prob[i]);
                    const int cid = mn_result->command_id[i];
                    if (cid >= 1 && static_cast<size_t>(cid) <= commands_.size()) {
                        auto& command = commands_[static_cast<size_t>(cid - 1)];
                        if (command.action == "wake") {
                            last_detected_wake_word_ = command.text;
                            detected_word = last_detected_wake_word_;
                            running_.store(false, std::memory_order_release);
                            break;
                        }
                    }
                }
                {
                    std::lock_guard<std::mutex> lock(ring_mutex_);
                    ring_tail_ = ring_head_;
                }
                multinet_->clean(multinet_model_data_);
                if (!detected_word.empty() && wake_word_detected_callback_) {
                    wake_word_detected_callback_(detected_word);
                }
                break;
            } else if (mn_state == ESP_MN_STATE_TIMEOUT) {
                ESP_LOGD(TAG, "Command word detection timeout, cleaning state");
                multinet_->clean(multinet_model_data_);
            }

            // Adaptive CPU0 yield based on actual MultiNet6 chunk compute time to guarantee IDLE0 headroom.
            ++consecutive_chunks;
            uint32_t yield_ms = std::clamp<uint32_t>(
                static_cast<uint32_t>(std::max<int64_t>(0, det_us) / 3000LL), 5U, 16U);
            if ((consecutive_chunks & 15U) == 0U) {
                yield_ms = std::max<uint32_t>(yield_ms, 20U);
            }
            vTaskDelay(pdMS_TO_TICKS(yield_ms));
        }
    }

    detect_task_exited_.store(true, std::memory_order_release);
    vTaskDelete(nullptr);
}

size_t CustomWakeWord::GetFeedSize() {
    if (multinet_model_data_ == nullptr) {
        return 0;
    }
    return multinet_->get_samp_chunksize(multinet_model_data_);
}

void CustomWakeWord::EncodeWakeWordData() {
    const size_t stack_size = 4096 * 7;
    wake_word_opus_.clear();
    if (wake_word_encode_task_stack_ == nullptr) {
        wake_word_encode_task_stack_ = (StackType_t*)heap_caps_malloc(stack_size, MALLOC_CAP_SPIRAM);
        assert(wake_word_encode_task_stack_ != nullptr);
    }
    if (wake_word_encode_task_buffer_ == nullptr) {
        wake_word_encode_task_buffer_ = (StaticTask_t*)heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL);
        assert(wake_word_encode_task_buffer_ != nullptr);
    }

    wake_word_encode_task_ = xTaskCreateStatic([](void* arg) {
        auto this_ = (CustomWakeWord*)arg;
        {
            auto start_time = esp_timer_get_time();
            // Create encoder
            esp_opus_enc_config_t opus_enc_cfg = AS_OPUS_ENC_CONFIG();
            void* encoder_handle = nullptr;
            auto ret = esp_opus_enc_open(&opus_enc_cfg, sizeof(esp_opus_enc_config_t), &encoder_handle);
            if (encoder_handle == nullptr) {
                ESP_LOGE(TAG, "Failed to create audio encoder, error code: %d", ret);
                this_->wake_word_audio_cache_.Clear();
                std::lock_guard<std::mutex> lock(this_->wake_word_mutex_);
                this_->wake_word_opus_.push_back(std::vector<uint8_t>());
                this_->wake_word_cv_.notify_all();
                vTaskDelete(nullptr);
                return;
            }
            // Get frame size
            int frame_size = 0;
            int outbuf_size = 0;
            esp_opus_enc_get_frame_size(encoder_handle, &frame_size, &outbuf_size);
            frame_size = frame_size / sizeof(int16_t);
            // Encode all PCM data
            int packets = 0;
            std::vector<int16_t> in_buffer(frame_size);
            esp_audio_enc_in_frame_t in = {};
            esp_audio_enc_out_frame_t out = {};
            const size_t cached_samples = this_->wake_word_audio_cache_.Size();
            for (size_t offset = 0;
                 offset + static_cast<size_t>(frame_size) <= cached_samples;
                 offset += frame_size) {
                if (this_->wake_word_audio_cache_.Read(
                        offset, in_buffer.data(), frame_size) != static_cast<size_t>(frame_size)) {
                    break;
                }
                std::vector<uint8_t> opus_buf(outbuf_size);
                in.buffer = reinterpret_cast<uint8_t*>(in_buffer.data());
                in.len = frame_size * sizeof(int16_t);
                out.buffer = opus_buf.data();
                out.len = outbuf_size;
                out.encoded_bytes = 0;
                ret = esp_opus_enc_process(encoder_handle, &in, &out);
                if (ret == ESP_AUDIO_ERR_OK) {
                    std::lock_guard<std::mutex> lock(this_->wake_word_mutex_);
                    this_->wake_word_opus_.emplace_back(opus_buf.data(), opus_buf.data() + out.encoded_bytes);
                    this_->wake_word_cv_.notify_all();
                    packets++;
                } else {
                    ESP_LOGE(TAG, "Failed to encode audio, error code: %d", ret);
                }
            }
            this_->wake_word_audio_cache_.Clear();
            // Close encoder
            esp_opus_enc_close(encoder_handle);
            auto end_time = esp_timer_get_time();
            ESP_LOGI(TAG, "Encode wake word opus %d packets in %ld ms", packets, (long)((end_time - start_time) / 1000));

            std::lock_guard<std::mutex> lock(this_->wake_word_mutex_);
            this_->wake_word_opus_.push_back(std::vector<uint8_t>());
            this_->wake_word_cv_.notify_all();
        }
        vTaskDelete(NULL);
    }, "encode_wake_word", stack_size, this, 2, wake_word_encode_task_stack_, wake_word_encode_task_buffer_);
}

bool CustomWakeWord::GetWakeWordOpus(std::vector<uint8_t>& opus) {
    std::unique_lock<std::mutex> lock(wake_word_mutex_);
    wake_word_cv_.wait(lock, [this]() {
        return !wake_word_opus_.empty();
    });
    opus.swap(wake_word_opus_.front());
    wake_word_opus_.pop_front();
    return !opus.empty();
}
