#include "application.h"
#include "assets.h"
#include "assets/lang_config.h"
#include "audio_codec.h"
#include "board.h"
#include "cjson_utils.h"
#include "display.h"
#include "mcp_server.h"
#include "mqtt_protocol.h"
#include "settings.h"
#include "system_info.h"
#include "text_glyph_payload.h"
#include "websocket_protocol.h"
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
#include "boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_voice_gateway.h"
#endif

#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <arpa/inet.h>
#include <cJSON.h>
#include <algorithm>
#include <cstring>
#include <limits>

#define TAG "Application"

Application::Application() : notify_player_(audio_service_) {
    event_group_ = xEventGroupCreate();
    voice_io_exit_group_ = xEventGroupCreate();

#if CONFIG_USE_DEVICE_AEC && CONFIG_USE_SERVER_AEC
#error "CONFIG_USE_DEVICE_AEC and CONFIG_USE_SERVER_AEC cannot be enabled at the same time"
#elif CONFIG_USE_DEVICE_AEC
    aec_mode_ = kAecOnDeviceSide;
#elif CONFIG_USE_SERVER_AEC
    aec_mode_ = kAecOnServerSide;
#else
    aec_mode_ = kAecOff;
#endif

    esp_timer_create_args_t clock_timer_args = {.callback =
                                                    [](void* arg) {
                                                        Application* app = (Application*)arg;
                                                        xEventGroupSetBits(app->event_group_,
                                                                           MAIN_EVENT_CLOCK_TICK);
                                                    },
                                                .arg = this,
                                                .dispatch_method = ESP_TIMER_TASK,
                                                .name = "clock_timer",
                                                .skip_unhandled_events = true};
    esp_timer_create(&clock_timer_args, &clock_timer_handle_);

    esp_timer_create_args_t tts_grace_args = {
        .callback =
            [](void* arg) {
                Application* app = (Application*)arg;
                xEventGroupSetBits(app->event_group_, MAIN_EVENT_TTS_STOP_GRACE);
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "tts_stop_grace",
        .skip_unhandled_events = true};
    esp_timer_create(&tts_grace_args, &tts_stop_grace_timer_);

    esp_timer_create_args_t activation_retry_args = {
        .callback =
            [](void* arg) {
                Application* app = (Application*)arg;
                xEventGroupSetBits(app->event_group_, MAIN_EVENT_ACTIVATION_RETRY);
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "activation_retry",
        .skip_unhandled_events = true};
    esp_timer_create(&activation_retry_args, &activation_retry_timer_);
}

Application::~Application() {
    StopVoiceNetWorker();
    notify_player_.Stop();
    if (clock_timer_handle_ != nullptr) {
        esp_timer_stop(clock_timer_handle_);
        esp_timer_delete(clock_timer_handle_);
    }
    if (startup_wake_word_hint_timer_ != nullptr) {
        esp_timer_stop(startup_wake_word_hint_timer_);
        esp_timer_delete(startup_wake_word_hint_timer_);
    }
    if (tts_stop_grace_timer_ != nullptr) {
        esp_timer_stop(tts_stop_grace_timer_);
        esp_timer_delete(tts_stop_grace_timer_);
    }
    if (activation_retry_timer_ != nullptr) {
        esp_timer_stop(activation_retry_timer_);
        esp_timer_delete(activation_retry_timer_);
    }
    if (voice_io_exit_group_ != nullptr) {
        vEventGroupDelete(voice_io_exit_group_);
        voice_io_exit_group_ = nullptr;
    }
    vEventGroupDelete(event_group_);
}

std::shared_ptr<Protocol> Application::GetProtocolCopy() const {
    std::lock_guard<std::mutex> lock(protocol_mutex_);
    return protocol_;
}

void Application::SetProtocolPtr(std::shared_ptr<Protocol> proto) {
    std::lock_guard<std::mutex> lock(protocol_mutex_);
    protocol_ = std::move(proto);
}

bool Application::SetDeviceState(DeviceState state) { return state_machine_.TransitionTo(state); }

void Application::Initialize() {
    auto& board = Board::GetInstance();
    SetDeviceState(kDeviceStateStarting);

    // Setup the display
    auto display = board.GetDisplay();
    display->SetupUI();
    // Print board name/version info
    display->SetChatMessage("system", SystemInfo::GetUserAgent().c_str());

    // Setup the audio service
    auto codec = board.GetAudioCodec();
    audio_service_.Initialize(codec);
    audio_service_.Start();
    ESP_LOGI(TAG, "After board/audio init");
    SystemInfo::PrintHeapStats();

    AudioServiceCallbacks callbacks;
    callbacks.on_send_queue_available = [this]() {
        xEventGroupSetBits(event_group_, MAIN_EVENT_SEND_AUDIO);
    };
    callbacks.on_wake_word_detected = [this](const std::string& wake_word) {
        xEventGroupSetBits(event_group_, MAIN_EVENT_WAKE_WORD_DETECTED);
    };
    callbacks.on_vad_change = [this](bool speaking) {
        if (GetDeviceState() == kDeviceStateConnecting) {
            bool confirmed = false;
            const int64_t now_us = esp_timer_get_time();
            {
                std::lock_guard<std::mutex> lock(wake_sample_mutex_);
                wake_early_speech_.OnVadSample(now_us, speaking);
                confirmed = wake_early_speech_.confirmed();
            }
            if (confirmed) {
                voice_wake_speech_detected_.store(true, std::memory_order_release);
            }
        }
        xEventGroupSetBits(event_group_, MAIN_EVENT_VAD_CHANGE);
    };
    callbacks.on_playback_drained = [this]() {
        xEventGroupSetBits(event_group_, MAIN_EVENT_PLAYBACK_DRAINED);
    };
    callbacks.on_playback_progress = [this](uint32_t playback_id, uint32_t media_position_ms) {
        notify_player_.OnPlaybackProgress(playback_id, media_position_ms);
    };
    callbacks.on_first_speaker_output = [this](int64_t timestamp_us) {
        bool should_log = false;
        {
            std::lock_guard<std::mutex> lock(wake_sample_mutex_);
            if (wake_sample_.t_wake_detect_us > 0 && wake_sample_.t_first_speaker_us == 0 &&
                GetDeviceState() == kDeviceStateSpeaking) {
                wake_sample_.t_first_speaker_us = timestamp_us;
                should_log = !wake_sample_.logged;
            }
        }
        if (should_log) {
            LogWakeSummaryIfReady("first_speaker");
        }
    };
    audio_service_.SetCallbacks(callbacks);

    // Load local fonts, images and speech models before starting the network. A pending
    // update must finish first: these resources can reference the partition being rewritten.
    {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        CheckAssetsVersion();
#else
        Settings settings("assets", false);
        if (settings.GetString("download_url").empty()) {
            CheckAssetsVersion();
        }
#endif
    }

    // Add state change listeners
    state_machine_.AddStateChangeListener([this](DeviceState old_state, DeviceState new_state) {
        xEventGroupSetBits(event_group_, MAIN_EVENT_STATE_CHANGED);
    });

    // Start the clock timer to update the status bar
    esp_timer_start_periodic(clock_timer_handle_, 1000000);

    // Add MCP common tools (only once during initialization)
    auto& mcp_server = McpServer::GetInstance();
    mcp_server.AddCommonTools();
    mcp_server.AddUserOnlyTools();
    // Registration is complete here, so this is the only place the whole inventory exists.
    // It is logged because a server that accepts a bounded number of tools drops the rest
    // quietly: the only sign on this device was an alert at boot and a sad face, which is
    // easy to see and hard to connect to a tool list.
    mcp_server.LogToolInventory();

    // Set network event callback for UI updates and network state handling
    board.SetNetworkEventCallback([this](NetworkEvent event, const std::string& data) {
        auto display = Board::GetInstance().GetDisplay();

        switch (event) {
            case NetworkEvent::Scanning:
                display->ShowNotification(Lang::Strings::SCANNING_WIFI, 30000);
                xEventGroupSetBits(event_group_, MAIN_EVENT_NETWORK_DISCONNECTED);
                break;
            case NetworkEvent::Connecting: {
                if (data.empty()) {
                    // Cellular network - registering without carrier info yet
                    display->SetStatus(Lang::Strings::REGISTERING_NETWORK);
                } else {
                    // WiFi or cellular with carrier info
                    std::string msg = Lang::Strings::CONNECT_TO;
                    msg += data;
                    msg += "...";
                    display->ShowNotification(msg.c_str(), 30000);
                }
                break;
            }
            case NetworkEvent::Connected: {
                std::string msg = Lang::Strings::CONNECTED_TO;
                msg += data;
                display->ShowNotification(msg.c_str(), 30000);
                xEventGroupSetBits(event_group_, MAIN_EVENT_NETWORK_CONNECTED);
                break;
            }
            case NetworkEvent::Disconnected:
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
                display->ShowNotification("Wi-Fi mất kết nối");
#endif
                xEventGroupSetBits(event_group_, MAIN_EVENT_NETWORK_DISCONNECTED);
                break;
            case NetworkEvent::WifiConfigModeEnter:
                // WiFi config mode enter is handled by WifiBoard internally
                break;
            case NetworkEvent::WifiConfigModeExit:
                // WiFi config mode exit is handled by WifiBoard internally
                break;
            // Cellular modem specific events
            case NetworkEvent::ModemDetecting:
                display->SetStatus(Lang::Strings::DETECTING_MODULE);
                break;
            case NetworkEvent::ModemErrorNoSim:
                Alert(Lang::Strings::ERROR, Lang::Strings::PIN_ERROR, "warning",
                      Lang::Sounds::OGG_ERR_PIN);
                break;
            case NetworkEvent::ModemErrorRegDenied:
                Alert(Lang::Strings::ERROR, Lang::Strings::REG_ERROR, "warning",
                      Lang::Sounds::OGG_ERR_REG);
                break;
            case NetworkEvent::ModemErrorInitFailed:
                Alert(Lang::Strings::ERROR, Lang::Strings::MODEM_INIT_ERROR, "warning",
                      Lang::Sounds::OGG_EXCLAMATION);
                break;
            case NetworkEvent::ModemErrorTimeout:
                display->SetStatus(Lang::Strings::REGISTERING_NETWORK);
                break;
        }
    });

    // Start network asynchronously
    board.StartNetwork();

    // Update the status bar immediately to show the network state
    display->UpdateStatusBar(true);
}

void Application::Run() {
    // Set the priority of the main task to 10
    vTaskPrioritySet(nullptr, 10);

    const EventBits_t ALL_EVENTS =
        MAIN_EVENT_SCHEDULE | MAIN_EVENT_SEND_AUDIO | MAIN_EVENT_WAKE_WORD_DETECTED |
        MAIN_EVENT_VAD_CHANGE | MAIN_EVENT_CLOCK_TICK | MAIN_EVENT_ERROR |
        MAIN_EVENT_NETWORK_CONNECTED | MAIN_EVENT_NETWORK_DISCONNECTED | MAIN_EVENT_TOGGLE_CHAT |
        MAIN_EVENT_START_LISTENING | MAIN_EVENT_STOP_LISTENING | MAIN_EVENT_ACTIVATION_DONE |
        MAIN_EVENT_STATE_CHANGED | MAIN_EVENT_PLAYBACK_DRAINED | MAIN_EVENT_STARTUP_HINT_TIMEOUT |
        MAIN_EVENT_PROTOCOL_PENDING | MAIN_EVENT_TTS_STOP_GRACE | MAIN_EVENT_ACTIVATION_RETRY;

    while (true) {
        auto bits = xEventGroupWaitBits(event_group_, ALL_EVENTS, pdTRUE, pdFALSE, portMAX_DELAY);

        if (bits & MAIN_EVENT_ERROR) {
            if (GetDeviceState() == kDeviceStateNotifying) {
                StopNotification();
            }
            SetDeviceState(kDeviceStateIdle);
            Alert(Lang::Strings::ERROR, last_error_message_.c_str(), "cancel",
                  Lang::Sounds::OGG_EXCLAMATION);
        }

        if (bits & MAIN_EVENT_NETWORK_CONNECTED) {
            HandleNetworkConnectedEvent();
        }

        if (bits & MAIN_EVENT_NETWORK_DISCONNECTED) {
            HandleNetworkDisconnectedEvent();
        }

        if (bits & MAIN_EVENT_ACTIVATION_DONE) {
            HandleActivationDoneEvent();
        }

        if (bits & MAIN_EVENT_ACTIVATION_RETRY) {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            if (!ota_activated_.load(std::memory_order_acquire) &&
                GetDeviceState() == kDeviceStateIdle &&
                activation_task_handle_ == nullptr) {
                ESP_LOGI(TAG, "Retrying network activation silently in background");
                activation_cancel_.store(false, std::memory_order_release);
                xTaskCreate(
                    [](void* arg) {
                        Application* app = static_cast<Application*>(arg);
                        app->ActivationTask();
                        app->activation_task_handle_ = nullptr;
                        if (app->pending_reactivation_.exchange(false, std::memory_order_acq_rel)) {
                            xEventGroupSetBits(app->event_group_, MAIN_EVENT_NETWORK_CONNECTED);
                        }
                        vTaskDelete(NULL);
                    },
                    "activation", 4096 * 2, this, 2, &activation_task_handle_);
            }
#endif
        }

        if (bits & MAIN_EVENT_STATE_CHANGED) {
            HandleStateChangedEvent();
        }

        if (bits & MAIN_EVENT_PLAYBACK_DRAINED) {
            if (audio_service_.IsPlaybackIdle()) {
                notify_player_.OnPlaybackDrained();
            }
            FinishPendingTtsStop();
            // Deferred listening start (auto mode): the playback queue has
            // drained, so it is now safe to enable voice processing.
            if (pending_listening_start_ && GetDeviceState() == kDeviceStateListening &&
                audio_service_.IsPlaybackIdle()) {
                pending_listening_start_ = false;
                StartListeningAudio();
            }
        }

        if (bits & MAIN_EVENT_TTS_STOP_GRACE) {
            if (pending_tts_stop_) {
                tts_stop_grace_elapsed_ = true;
                FinishPendingTtsStop();
            }
        }

        if (bits & MAIN_EVENT_TOGGLE_CHAT) {
            HandleToggleChatEvent();
        }

        if (bits & MAIN_EVENT_START_LISTENING) {
            HandleStartListeningEvent();
        }

        if (bits & MAIN_EVENT_STOP_LISTENING) {
            HandleStopListeningEvent();
        }

        if ((bits & MAIN_EVENT_PROTOCOL_PENDING) && protocol_) {
            protocol_->ProcessPending();
        }

        if (bits & MAIN_EVENT_SEND_AUDIO) {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            const DeviceState cur_state = GetDeviceState();
            const uint32_t cur_gen = active_voice_gen_.load(std::memory_order_acquire);
            while (auto packet = audio_service_.PopPacketFromSendQueue()) {
                const int64_t now_us = esp_timer_get_time();
                {
                    std::lock_guard<std::mutex> lock(wake_sample_mutex_);
                    if (wake_sample_.t_wake_detect_us > 0 &&
                        wake_sample_.t_first_capture_us == 0) {
                        wake_sample_.t_first_capture_us = now_us;
                    }
                }
                if (cur_state == kDeviceStateConnecting) {
                    bool confirmed = false;
                    {
                        std::lock_guard<std::mutex> lock(wake_sample_mutex_);
                        wake_early_speech_.OnVadSample(now_us, audio_service_.IsVoiceDetected());
                        confirmed = wake_early_speech_.confirmed();
                    }
                    if (confirmed) {
                        voice_wake_speech_detected_.store(true, std::memory_order_release);
                    }
                }
                if (voice_io_running_.load(std::memory_order_acquire) && cur_gen != 0U) {
                    // Off-loop transfer preserves first syllables while Connecting and keeps
                    // the main event loop free of blocking EspSsl::Send() calls.
                    if (!voice_net_queue_.PushAudio(std::move(packet), cur_gen, now_us)) {
                        static std::atomic<int64_t> last_drop_log_us{0};
                        int64_t prev_us = last_drop_log_us.load(std::memory_order_relaxed);
                        if (now_us - prev_us >= 1000000LL &&
                            last_drop_log_us.compare_exchange_strong(prev_us, now_us,
                                                                     std::memory_order_relaxed)) {
                            ESP_LOGW(TAG, "voice_io audio queue saturated, dropped oldest frame (drops=%lu)",
                                     static_cast<unsigned long>(voice_net_queue_.audio_drop_count()));
                        }
                    }
                } else if (protocol_ && !protocol_->SendAudio(std::move(packet))) {
                    while (audio_service_.PopPacketFromSendQueue())
                        ;
                    // Bounded liveness check for non-blocking Instant Connect warm resume ACK.
            if (GetDeviceState() == kDeviceStateListening &&
                deskbot_fw::IsNemoPilotTransportActive()) {
                auto proto_copy = GetProtocolCopy();
                if (proto_copy && proto_copy->IsWarmResumeAckTimedOut(esp_timer_get_time(), 4000000LL)) {
                    ESP_LOGW(TAG, "Warm session resume ACK timed out (4s); closing stalled socket");
                    EnqueueCloseChannel(false);
                }
            }

            CheckSpeakingStallWatchdog();
                    break;
                }
            }
#else
            while (auto packet = audio_service_.PopPacketFromSendQueue()) {
                if (protocol_ && !protocol_->SendAudio(std::move(packet))) {
                    // Drop the remaining packets. Leaving them in the queue would
                    // stall the Opus codec task (it waits for queue space), which in
                    // turn deadlocks the whole audio input pipeline, as no new
                    // MAIN_EVENT_SEND_AUDIO event would ever be triggered again.
                    while (audio_service_.PopPacketFromSendQueue())
                        ;
                    break;
                }
            }
#endif
        }

        if (bits & MAIN_EVENT_WAKE_WORD_DETECTED) {
            HandleWakeWordDetectedEvent();
        }

        if (bits & MAIN_EVENT_VAD_CHANGE) {
            if (GetDeviceState() == kDeviceStateListening) {
                auto led = Board::GetInstance().GetLed();
                led->OnStateChanged();
            }
        }

        if (bits & MAIN_EVENT_SCHEDULE) {
            std::unique_lock<std::mutex> lock(mutex_);
            auto tasks = std::move(main_tasks_);
            lock.unlock();
            for (auto& task : tasks) {
                task();
            }
        }

        if (bits & MAIN_EVENT_CLOCK_TICK) {
            clock_ticks_++;
            auto display = Board::GetInstance().GetDisplay();
            display->UpdateStatusBar();

#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            if (GetDeviceState() == kDeviceStateListening &&
                listening_mode_ != kListeningModeManualStop &&
                deskbot_fw::IsNemoPilotTransportActive()) {
                auto proto_copy = GetProtocolCopy();
                const int standby_sec = proto_copy ? proto_copy->server_warm_standby_sec() : 0;
                const int prov_idle_sec =
                    (proto_copy && proto_copy->server_provider_idle_sec() >= 2)
                        ? proto_copy->server_provider_idle_sec()
                        : 12;
                if (audio_service_.IsVoiceDetected()) {
                    listening_silence_ticks_ = 0;
                } else if (standby_sec > 0 && ++listening_silence_ticks_ >= prov_idle_sec) {
                    ESP_LOGI(TAG, "Listening silence (%ds), entering warm WS standby (provider closed)",
                             listening_silence_ticks_);
                    listening_silence_ticks_ = 0;
                    ws_in_standby_.store(true, std::memory_order_release);
                    {
                        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                        instant_connect_policy_.OnEnteredStandby(esp_timer_get_time());
                    }
                    if (voice_io_running_.load(std::memory_order_acquire)) {
                        voice_net_queue_.ClearAudio();
                        deskbot_fw::VoiceNetControlCmd cmd{};
                        cmd.type = deskbot_fw::VoiceNetCmdType::kStandby;
                        cmd.generation = active_voice_gen_.load(std::memory_order_acquire);
                        voice_net_queue_.PushControl(std::move(cmd));
                    } else if (proto_copy) {
                        proto_copy->SendStandby();
                    }
                    Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
                    SetDeviceState(kDeviceStateIdle);
                } else if (standby_sec == 0 && ++listening_silence_ticks_ >= 30) {
                    ESP_LOGI(TAG, "Listening silence safety timeout (%ds), closing audio channel",
                             listening_silence_ticks_);
                    listening_silence_ticks_ = 0;
                    EnqueueCloseChannel(true);
                }
            } else {
                listening_silence_ticks_ = 0;
            }

            // Lightweight Instant Connect idle control channel maintenance (zero paid provider).
            if (GetDeviceState() == kDeviceStateIdle &&
                ota_activated_.load(std::memory_order_acquire) &&
                deskbot_fw::IsNemoPilotConfigured() &&
                voice_io_running_.load(std::memory_order_acquire)) {
                auto proto_copy = GetProtocolCopy();
                const int64_t now_us = esp_timer_get_time();
                if (proto_copy && proto_copy->IsAudioChannelOpened() &&
                    ws_in_standby_.load(std::memory_order_acquire)) {
                    bool need_hb = false;
                    {
                        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                        if (instant_connect_policy_.ShouldHeartbeatNow(now_us)) {
                            instant_connect_policy_.MarkHeartbeatSent(now_us);
                            need_hb = true;
                        }
                    }
                    if (need_hb) {
                        EnqueueHeartbeat();
                    }
                } else if (proto_copy && !proto_copy->IsAudioChannelOpened() &&
                           !ws_in_standby_.load(std::memory_order_acquire)) {
                    bool need_pc = false;
                    {
                        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                        need_pc = instant_connect_policy_.ShouldPreconnectNow(now_us);
                    }
                    if (need_pc) {
                        EnqueuePreconnect();
                    }
                }
            }

            // Bounded liveness check for non-blocking Instant Connect warm resume ACK.
            if (GetDeviceState() == kDeviceStateListening &&
                deskbot_fw::IsNemoPilotTransportActive()) {
                auto proto_copy = GetProtocolCopy();
                if (proto_copy && proto_copy->IsWarmResumeAckTimedOut(esp_timer_get_time(), 4000000LL)) {
                    ESP_LOGW(TAG, "Warm session resume ACK timed out (4s); closing stalled socket");
                    EnqueueCloseChannel(false);
                }
            }

            CheckSpeakingStallWatchdog();
            if (clock_ticks_ % 30 == 0) {
                auto proto_copy = GetProtocolCopy();
                ESP_LOGI(TAG,
                         "MEM_TELEM free_sram=%lu min_sram=%lu free_dma=%lu largest_dma=%lu free_psram=%lu standby=%d ws=%d",
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                         static_cast<unsigned long>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_DMA)),
                         static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA)),
                         static_cast<unsigned long>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                         ws_in_standby_.load(std::memory_order_acquire) ? 1 : 0,
                         (proto_copy && proto_copy->IsAudioChannelOpened()) ? 1 : 0);
            }
#endif

            // Print debug info every 10 seconds
            if (clock_ticks_ % 10 == 0) {
                SystemInfo::PrintHeapStats();
                // SystemInfo::PrintTaskList();
                // SystemInfo::PrintTaskCpuUsage(pdMS_TO_TICKS(1000));
            }
        }
        if (bits & MAIN_EVENT_STARTUP_HINT_TIMEOUT) {
            HideStartupWakeWordHint();
        }
        ShowStartupWakeWordHint();
    }
}

void Application::CancelPendingActivation() {
    activation_cancel_.store(true, std::memory_order_release);
    if (activation_retry_timer_ != nullptr) {
        esp_timer_stop(activation_retry_timer_);
    }
}

void Application::EnterOfflineIdle(const char* notice_msg) {
    std::string msg = notice_msg ? notice_msg : "";
    Schedule([this, msg = std::move(msg)]() {
        const auto state = GetDeviceState();
        if (state == kDeviceStateStarting || state == kDeviceStateActivating) {
            SetDeviceState(kDeviceStateIdle);
        }
        if (!msg.empty()) {
            Board::GetInstance().GetDisplay()->ShowNotification(msg.c_str(), 4500);
        }
    });
}

void Application::HandleNetworkConnectedEvent() {
    ESP_LOGI(TAG, "Network connected");
    if (activation_retry_timer_ != nullptr) {
        esp_timer_stop(activation_retry_timer_);
    }
    captive_portal_detected_.store(false, std::memory_order_release);
    offline_notice_shown_ = false;
    auto state = GetDeviceState();
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    {
        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
        instant_connect_policy_.OnWifiConnected(esp_timer_get_time());
    }
    if (state == kDeviceStateIdle && ota_activated_.load(std::memory_order_acquire) &&
        protocol_ != nullptr && deskbot_fw::IsNemoPilotConfigured()) {
        EnqueuePreconnect();
    }
#endif

    const bool should_activate =
        (state == kDeviceStateStarting || state == kDeviceStateWifiConfiguring ||
         (state == kDeviceStateIdle &&
          (!ota_activated_.load(std::memory_order_acquire) || protocol_ == nullptr)));

    if (should_activate) {
        // Only leave the eyes screen if booting or configuring Wi-Fi; keep Idle smooth.
        if (state == kDeviceStateStarting || state == kDeviceStateWifiConfiguring) {
            SetDeviceState(kDeviceStateActivating);
        }
        if (activation_task_handle_ != nullptr) {
            ESP_LOGW(TAG, "Activation task running; cancelling and queuing reactivation");
            activation_cancel_.store(true, std::memory_order_release);
            pending_reactivation_.store(true, std::memory_order_release);
            return;
        }

        activation_cancel_.store(false, std::memory_order_release);
        xTaskCreate(
            [](void* arg) {
                Application* app = static_cast<Application*>(arg);
                app->ActivationTask();
                app->activation_task_handle_ = nullptr;
                if (app->pending_reactivation_.exchange(false, std::memory_order_acq_rel)) {
                    xEventGroupSetBits(app->event_group_, MAIN_EVENT_NETWORK_CONNECTED);
                }
                vTaskDelete(NULL);
            },
            "activation", 4096 * 2, this, 2, &activation_task_handle_);
    }

    // Update the status bar immediately to show the network state
    auto display = Board::GetInstance().GetDisplay();
    display->UpdateStatusBar(true);
}

void Application::HandleNetworkDisconnectedEvent() {
    CancelPendingActivation();
    captive_portal_detected_.store(false, std::memory_order_release);
    offline_notice_shown_ = false;
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    {
        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
        instant_connect_policy_.OnWifiDisconnected();
    }
    ws_in_standby_.store(false, std::memory_order_release);
    preconnect_in_flight_.store(false, std::memory_order_release);
    if (auto proto = GetProtocolCopy()) {
        proto->CancelPendingIo();
    }
#endif
    // Close current conversation when network disconnected
    auto state = GetDeviceState();
    if (state == kDeviceStateNotifying) {
        StopNotification();
    }
    if (state == kDeviceStateConnecting || state == kDeviceStateListening ||
        state == kDeviceStateSpeaking) {
        ESP_LOGI(TAG, "Closing audio channel due to network disconnection");
        if (protocol_) {
            protocol_->CloseAudioChannel();
        }
    }

    // Update the status bar immediately to show the network state
    auto display = Board::GetInstance().GetDisplay();
    display->UpdateStatusBar(true);
}

void Application::HandleActivationDoneEvent() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (!ota_activated_.load(std::memory_order_acquire)) {
        ota_.reset();
        const auto cur_state = GetDeviceState();
        if (cur_state == kDeviceStateActivating || cur_state == kDeviceStateStarting) {
            SetDeviceState(kDeviceStateIdle);
        }
        if (!offline_notice_shown_ && GetDeviceState() != kDeviceStateWifiConfiguring) {
            offline_notice_shown_ = true;
            const char* msg = captive_portal_detected_.load(std::memory_order_acquire)
                                  ? "Wi-Fi cần xác thực web. Vuốt xuống để đổi Wi-Fi"
                                  : "Wi-Fi chưa có Internet. Vuốt xuống để đổi Wi-Fi";
            Board::GetInstance().GetDisplay()->ShowNotification(msg, 5000);
        }
        if (!activation_cancel_.load(std::memory_order_acquire) &&
            GetDeviceState() != kDeviceStateWifiConfiguring &&
            activation_retry_timer_ != nullptr) {
            esp_timer_stop(activation_retry_timer_);
            esp_timer_start_once(activation_retry_timer_, 30ULL * 1000000ULL);
        }
        Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
        return;
    }
#endif
    ESP_LOGI(TAG, "Activation done");
    offline_notice_shown_ = false;
    Board::GetInstance().GetDisplay()->SetActivationCode(nullptr);

    SystemInfo::PrintHeapStats();
    SetDeviceState(kDeviceStateIdle);

    has_server_time_ = ota_ != nullptr && ota_->HasServerTime();

    // Protocol start may have already raised MAIN_EVENT_ERROR. Do not replace
    // that alert with the "ready" UI/sound — the main loop can process both
    // events back-to-back because the activation task is lower priority.
    const bool has_error = !last_error_message_.empty();
    if (!startup_completed_) {
        startup_completed_ = true;
        pending_startup_wake_word_hint_ = !has_error;
    }
    if (!has_error && ota_ != nullptr) {
        auto display = Board::GetInstance().GetDisplay();
        std::string message = std::string(Lang::Strings::VERSION) + ota_->GetCurrentVersion();
        display->ShowNotification(message.c_str());
        display->SetChatMessage("system", "");
    }

    // Release OTA object after activation is complete
    ota_.reset();
    auto& board = Board::GetInstance();
    board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);

    #if !CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (!has_error) {
        Schedule([this]() {
            // Play the success sound to indicate the device is ready
            audio_service_.PlaySound(Lang::Sounds::OGG_SUCCESS);
        });
    }
    #endif
}

void Application::ActivationTask() {
    // Create OTA object for activation process
    ota_ = std::make_unique<Ota>();

    // Check for new assets version
    CheckAssetsVersion();

    // Check for new firmware version
    const bool ok = CheckNewVersion();

#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (ok && !activation_cancel_.load(std::memory_order_acquire)) {
        InitializeProtocol();
        ota_activated_.store(true, std::memory_order_release);
        captive_portal_detected_.store(false, std::memory_order_release);
    } else {
        ota_activated_.store(false, std::memory_order_release);
        ESP_LOGW(TAG, "Activation incomplete (ok=%d, captive=%d, cancelled=%d); skipping protocol init",
                 ok ? 1 : 0,
                 captive_portal_detected_.load(std::memory_order_acquire) ? 1 : 0,
                 activation_cancel_.load(std::memory_order_acquire) ? 1 : 0);
    }
#else
    (void)ok;
    // Initialize the protocol
    InitializeProtocol();
    ota_activated_.store(true, std::memory_order_release);
#endif

    // Signal completion to main loop
    xEventGroupSetBits(event_group_, MAIN_EVENT_ACTIVATION_DONE);
}

void Application::CheckAssetsVersion() {
    // Only allow CheckAssetsVersion to be called once
    if (assets_version_checked_) {
        return;
    }
    assets_version_checked_ = true;

    auto& board = Board::GetInstance();
    auto display = board.GetDisplay();
    auto& assets = Assets::GetInstance();

    if (!assets.partition_valid()) {
        ESP_LOGW(TAG, "Assets partition is disabled for board %s", BOARD_NAME);
        return;
    }

    Settings settings("assets", true);
    // Check if there is a new assets need to be downloaded
    std::string download_url = settings.GetString("download_url");

#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (!download_url.empty()) {
        settings.EraseKey("download_url");
        download_url.clear();
    }
#endif
    if (!download_url.empty()) {
        settings.EraseKey("download_url");

        char message[256];
        snprintf(message, sizeof(message), Lang::Strings::FOUND_NEW_ASSETS, download_url.c_str());
        Alert(Lang::Strings::LOADING_ASSETS, message, "cloud_download", Lang::Sounds::OGG_UPGRADE);

        // Wait for the audio service to be idle for 3 seconds
        vTaskDelay(pdMS_TO_TICKS(3000));
        SetDeviceState(kDeviceStateUpgrading);
        board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
        display->SetChatMessage("system", Lang::Strings::PLEASE_WAIT);

        bool success =
            assets.Download(download_url, [this, display](int progress, size_t speed) -> void {
                char buffer[32];
                snprintf(buffer, sizeof(buffer), "%d%% %uKB/s", progress, speed / 1024);
                Schedule([display, message = std::string(buffer)]() {
                    display->SetChatMessage("system", message.c_str());
                });
            });

        board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
        vTaskDelay(pdMS_TO_TICKS(1000));

        if (!success) {
            Alert(Lang::Strings::ERROR, Lang::Strings::DOWNLOAD_ASSETS_FAILED, "cancel",
                  Lang::Sounds::OGG_EXCLAMATION);
            vTaskDelay(pdMS_TO_TICKS(2000));
            SetDeviceState(kDeviceStateActivating);
            return;
        }
    }

    // Apply assets
    assets.Apply();
    display->SetChatMessage("system", "");
    // "robot_2" is declared only by a board shipping its own pack: esp-vocat maps it to
    // neutral.eaf, and the rgb-matrix display special-cases the string. None of the shared
    // esp_emote_assets packs (320_240, 360_360, 1024_600) declares it, so on every board that
    // uses one this call fails, logs two errors and leaves whatever face was already up.
    // Fall back to an emotion all three packs do declare.
    if (!display->SetEmotion("robot_2")) {
        display->SetEmotion("neutral");
    }
}

bool Application::CheckNewVersion() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    const int MAX_RETRY = 2;
    int retry_count = 0;
    int retry_delay = 2;  // Fast fail on offline/captive-portal networks
#else
    const int MAX_RETRY = 10;
    int retry_count = 0;
    int retry_delay = 10;  // Initial retry delay in seconds
#endif

    auto& board = Board::GetInstance();
    while (true) {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        if (activation_cancel_.load(std::memory_order_acquire) ||
            GetDeviceState() == kDeviceStateWifiConfiguring) {
            return false;
        }
#endif
        auto display = board.GetDisplay();
        display->SetStatus(Lang::Strings::CHECKING_NEW_VERSION);

        auto check = ota_->CheckVersion();
        if (!check) {
            retry_count++;
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            const bool captive = ota_->IsCaptivePortalDetected();
            captive_portal_detected_.store(captive, std::memory_order_release);
            if (captive || retry_count >= MAX_RETRY) {
                ESP_LOGW(TAG, "OTA check stopped (captive=%d, retry=%d/%d)",
                         captive ? 1 : 0, retry_count, MAX_RETRY);
                return false;
            }
            for (int i = 0; i < retry_delay * 10; i++) {
                vTaskDelay(pdMS_TO_TICKS(100));
                if (activation_cancel_.load(std::memory_order_acquire) ||
                    GetDeviceState() == kDeviceStateWifiConfiguring) {
                    return false;
                }
            }
            retry_delay *= 2;
            continue;
#else
            if (retry_count >= MAX_RETRY) {
                ESP_LOGE(TAG, "Too many retries, exit version check");
                return false;
            }

            const auto& err = check.error();
            char error_message[160];
            int error_message_length =
                snprintf(error_message, sizeof(error_message), "%s", err.ToString().c_str());
            if (error_message_length < 0 ||
                error_message_length >= static_cast<int>(sizeof(error_message))) {
                snprintf(error_message, sizeof(error_message), "%s", err.Message());
            }

            char buffer[320];
            int alert_message_length =
                snprintf(buffer, sizeof(buffer), Lang::Strings::CHECK_NEW_VERSION_FAILED,
                         retry_delay, error_message);
            if (alert_message_length < 0 ||
                alert_message_length >= static_cast<int>(sizeof(buffer))) {
                snprintf(buffer, sizeof(buffer), "%s", err.Message());
            }
            Alert(Lang::Strings::ERROR, buffer, "cloud_off", Lang::Sounds::OGG_EXCLAMATION);

            ESP_LOGW(TAG, "Check new version failed, retry in %d seconds (%d/%d)", retry_delay,
                     retry_count, MAX_RETRY);
            for (int i = 0; i < retry_delay; i++) {
                vTaskDelay(pdMS_TO_TICKS(1000));
                if (GetDeviceState() == kDeviceStateIdle) {
                    break;
                }
            }
            retry_delay *= 2;  // Double the retry delay
            continue;
#endif
        }
        retry_count = 0;
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        retry_delay = 2;
#else
        retry_delay = 10;  // Reset retry delay
#endif

#if !CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        if (ota_->HasNewVersion()) {
            if (UpgradeFirmware(ota_->GetFirmwareUrl(), ota_->GetFirmwareVersion())) {
                return true;  // This line will never be reached after reboot
            }
            // If upgrade failed, continue to normal operation
        }

        // No new version, mark the current version as valid
        ota_->MarkCurrentVersionValid();
#endif
        if (!ota_->HasActivationCode()) {
            display->SetActivationCode(nullptr);
        }
        if (!ota_->HasActivationCode() && !ota_->HasActivationChallenge()) {
            // Exit the loop if done checking new version
            break;
        }

        display->SetStatus(Lang::Strings::ACTIVATION);
        // Activation code is shown to the user and waiting for the user to input
        if (ota_->HasActivationCode()) {
            ShowActivationCode(ota_->GetActivationCode(), ota_->GetActivationMessage());
        }

        // This will block the loop until the activation is done or timeout
        for (int i = 0; i < 10; ++i) {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            if (activation_cancel_.load(std::memory_order_acquire) ||
                GetDeviceState() == kDeviceStateWifiConfiguring) {
                return false;
            }
#endif
            ESP_LOGI(TAG, "Activating... %d/%d", i + 1, 10);
            esp_err_t err = ota_->Activate();
            if (err == ESP_OK) {
                break;
            } else if (err == ESP_ERR_TIMEOUT) {
                vTaskDelay(pdMS_TO_TICKS(3000));
            } else {
                vTaskDelay(pdMS_TO_TICKS(10000));
            }
            if (GetDeviceState() == kDeviceStateIdle) {
                break;
            }
        }
    }
    return true;
}

void Application::InitializeProtocol() {
    auto& board = Board::GetInstance();
    auto display = board.GetDisplay();

    display->SetStatus(Lang::Strings::LOADING_PROTOCOL);

    ota_has_mqtt_config_ = ota_ != nullptr && ota_->HasMqttConfig();
    ota_has_websocket_config_ = ota_ != nullptr && ota_->HasWebsocketConfig();

#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    protocol_ = deskbot_fw::CreateDeskbotVoiceProtocol(ota_has_mqtt_config_,
                                                       ota_has_websocket_config_);
#else
    if (ota_has_mqtt_config_) {
        protocol_ = std::make_unique<MqttProtocol>();
    } else if (ota_has_websocket_config_) {
        protocol_ = std::make_unique<WebsocketProtocol>();
    } else {
        ESP_LOGW(TAG, "No protocol specified in the OTA config, using MQTT");
        protocol_ = std::make_unique<MqttProtocol>();
    }
#endif

    ConfigureProtocolCallbacks();
    protocol_->Start();
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    StartVoiceNetWorker();
#endif
}

void Application::ConfigureProtocolCallbacks() {
    auto& board = Board::GetInstance();
    auto display = board.GetDisplay();
    auto codec = board.GetAudioCodec();

    protocol_->OnConnected([this]() { DismissAlert(); });

    protocol_->OnNetworkError([this](const std::string& message) {
        last_error_message_ = message;
        xEventGroupSetBits(event_group_, MAIN_EVENT_ERROR);
    });

    protocol_->OnIncomingAudio([this](std::unique_ptr<AudioStreamPacket> packet) {
        if (GetDeviceState() == kDeviceStateSpeaking && !aborted_) {
            speaking_watchdog_.Touch(esp_timer_get_time());
            if (!audio_service_.PushPacketToDecodeQueue(std::move(packet))) {
                static std::atomic<int64_t> last_drop_log_us{0};
                const int64_t now_us = esp_timer_get_time();
                int64_t prev_us = last_drop_log_us.load(std::memory_order_relaxed);
                if (now_us - prev_us >= 1000000LL &&
                    last_drop_log_us.compare_exchange_strong(prev_us, now_us,
                                                             std::memory_order_relaxed)) {
                    ESP_LOGW(TAG, "Decode queue full, dropped incoming Opus frame");
                }
            }
        }
    });

    protocol_->OnAudioChannelOpened([this, codec, &board]() {
        if (!preconnect_in_flight_.load(std::memory_order_acquire) &&
            !ws_in_standby_.load(std::memory_order_acquire)) {
            board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
        }
        if (protocol_->server_sample_rate() != codec->output_sample_rate()) {
            ESP_LOGW(TAG,
                     "Server sample rate %d does not match device output sample rate %d, "
                     "resampling may cause distortion",
                     protocol_->server_sample_rate(), codec->output_sample_rate());
        }
    });

    protocol_->OnAudioChannelClosed([this, &board]() {
        const uint32_t closed_gen = active_channel_gen_.load(std::memory_order_acquire);
        const bool was_idle_standby = ws_in_standby_.exchange(false, std::memory_order_acq_rel);
        board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        {
            std::lock_guard<std::mutex> lock(instant_connect_mutex_);
            if (instant_connect_policy_.wifi_connected()) {
                instant_connect_policy_.OnChannelClosed(esp_timer_get_time());
            }
        }
#endif
        Schedule([this, closed_gen, was_idle_standby]() {
            const uint32_t cur_gen = active_voice_gen_.load(std::memory_order_acquire);
            // Ignore late close callbacks belonging to a superseded generation so a fresh
            // Connecting/Listening wake is never clobbered back to Idle.
            if (closed_gen != 0U && cur_gen > closed_gen &&
                (GetDeviceState() == kDeviceStateConnecting ||
                 GetDeviceState() == kDeviceStateListening)) {
                ESP_LOGI(TAG, "Ignoring stale channel close (closed_gen=%lu, cur_gen=%lu)",
                         static_cast<unsigned long>(closed_gen),
                         static_cast<unsigned long>(cur_gen));
                return;
            }
            if (was_idle_standby && GetDeviceState() == kDeviceStateIdle) {
                return;
            }
            ClearPendingTtsStop();
            speaking_watchdog_.Clear();
            audio_service_.ResetDecoder();
            while (audio_service_.PopPacketFromSendQueue()) {
            }
            auto display = Board::GetInstance().GetDisplay();
            display->SetChatMessage("system", "");
            SetDeviceState(kDeviceStateIdle);
        });
    });

    protocol_->OnIncomingJson([this, display](const cJSON* root) {
        // Parse JSON data
        auto type = cJSON_GetObjectItem(root, "type");
        if (!cJSON_IsString(type)) {
            ESP_LOGW(TAG, "Incoming JSON message has no type");
            return;
        }
        if (strcmp(type->valuestring, "notify") == 0) {
            auto audio_url = cJSON_GetObjectItem(root, "audio_url");
            if (!cJSON_IsString(audio_url) || audio_url->valuestring[0] == '\0') {
                ESP_LOGW(TAG, "Notify message requires audio_url");
                return;
            }

            std::vector<NotifySubtitle> subtitles;
            auto subtitles_json = cJSON_GetObjectItem(root, "subtitles");
            if (subtitles_json != nullptr && !cJSON_IsArray(subtitles_json)) {
                ESP_LOGW(TAG, "Notify subtitles must be an array");
                return;
            }
            if (cJSON_IsArray(subtitles_json)) {
                cJSON* item = nullptr;
                cJSON_ArrayForEach (item, subtitles_json) {
                    auto start_ms = cJSON_GetObjectItem(item, "start_ms");
                    auto text = cJSON_GetObjectItem(item, "text");
                    if (!cJSON_IsNumber(start_ms) || start_ms->valuedouble < 0 ||
                        start_ms->valuedouble > std::numeric_limits<uint32_t>::max() ||
                        !cJSON_IsString(text)) {
                        ESP_LOGW(TAG, "Ignoring invalid notify subtitle");
                        continue;
                    }
                    subtitles.push_back({.start_ms = static_cast<uint32_t>(start_ms->valuedouble),
                                         .text = text->valuestring});
                }
            }

            Schedule([this, url = std::string(audio_url->valuestring),
                      subtitles = std::move(subtitles)]() mutable {
                StartNotification(std::move(url), std::move(subtitles));
            });
        } else if (strcmp(type->valuestring, "tts") == 0) {
            auto state = cJSON_GetObjectItem(root, "state");
            if (!cJSON_IsString(state)) {
                return;
            }
            if (strcmp(state->valuestring, "start") == 0) {
                Schedule([this]() {
                    ClearPendingTtsStop();
                    speaking_watchdog_.Reset(esp_timer_get_time());
                    aborted_ = false;
                    if (GetDeviceState() != kDeviceStateSpeaking) {
                        SetDeviceState(kDeviceStateSpeaking);
                    }
                });
            } else if (strcmp(state->valuestring, "stop") == 0) {
                const bool is_interrupted = cJSON_IsTrue(cJSON_GetObjectItem(root, "interrupted"));
                Schedule([this, is_interrupted]() {
                    if (GetDeviceState() != kDeviceStateSpeaking) {
                        return;
                    }
                    if (aborted_ || is_interrupted) {
                        ClearPendingTtsStop();
                        if (is_interrupted) {
                            ESP_LOGI(TAG, "Server barge-in interrupt received, flushing speaker immediately");
                            audio_service_.ResetDecoder();
                        }
                        if (listening_mode_ == kListeningModeManualStop) {
                            SetDeviceState(kDeviceStateIdle);
                        } else {
                            SetDeviceState(kDeviceStateListening);
                        }
                        return;
                    }
                    ESP_LOGI(TAG, "TTS stop received (playback_idle=%d), draining audio before listening",
                             audio_service_.IsPlaybackIdle() ? 1 : 0);
                    pending_tts_stop_ = true;
                    tts_stop_grace_elapsed_ = false;
                    if (tts_stop_grace_timer_ != nullptr) {
                        esp_timer_stop(tts_stop_grace_timer_);
                        // 180 ms grace window lets in-flight UDP Opus tail frames arrive before transitioning
                        esp_timer_start_once(tts_stop_grace_timer_, 180000);
                    } else {
                        tts_stop_grace_elapsed_ = true;
                        FinishPendingTtsStop();
                    }
                });
            } else if (strcmp(state->valuestring, "sentence_start") == 0) {
                speaking_watchdog_.Touch(esp_timer_get_time());
                auto text = cJSON_GetObjectItem(root, "text");
                if (cJSON_IsString(text)) {
                    std::vector<TextGlyph> glyphs;
                    uint8_t bpp = 0;
                    if (!TextGlyphPayload::Parse(root, glyphs, bpp)) {
                        glyphs.clear();
                    }
                    ESP_LOGI(TAG, "<< %s", text->valuestring);
                    Schedule([display, message = std::string(text->valuestring),
                              glyphs = std::move(glyphs), bpp]() {
                        display->AddTextGlyphs(glyphs, bpp);
                        display->SetChatMessage("assistant", message.c_str());
                    });
                }
            }
        } else if (strcmp(type->valuestring, "stt") == 0) {
            auto text = cJSON_GetObjectItem(root, "text");
            if (cJSON_IsString(text)) {
                std::vector<TextGlyph> glyphs;
                uint8_t bpp = 0;
                if (!TextGlyphPayload::Parse(root, glyphs, bpp)) {
                    glyphs.clear();
                }
                ESP_LOGI(TAG, ">> %s", text->valuestring);
                Schedule([display, message = std::string(text->valuestring),
                          glyphs = std::move(glyphs), bpp]() {
                    display->AddTextGlyphs(glyphs, bpp);
                    display->SetChatMessage("user", message.c_str());
                });
            }
        } else if (strcmp(type->valuestring, "session") == 0) {
            auto state = cJSON_GetObjectItem(root, "state");
            if (cJSON_IsString(state) && strcmp(state->valuestring, "standby") == 0) {
                ws_in_standby_.store(true, std::memory_order_release);
                {
                    std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                    instant_connect_policy_.OnEnteredStandby(esp_timer_get_time());
                }
                voice_net_queue_.ClearAudio();
                Schedule([this]() {
                    if (GetDeviceState() == kDeviceStateListening) {
                        ESP_LOGI(TAG, "Server entered warm WS standby; retaining authenticated WS");
                        Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
                        SetDeviceState(kDeviceStateIdle);
                    }
                });
            }
        } else if (strcmp(type->valuestring, "llm") == 0) {
            auto emotion = cJSON_GetObjectItem(root, "emotion");
            if (cJSON_IsString(emotion)) {
                Schedule([display, emotion_str = std::string(emotion->valuestring)]() {
                    display->SetEmotion(emotion_str.c_str());
                });
            }
        } else if (strcmp(type->valuestring, "mcp") == 0) {
            auto payload = cJSON_GetObjectItem(root, "payload");
            if (cJSON_IsObject(payload)) {
                McpServer::GetInstance().ParseMessage(payload);
            }
        } else if (strcmp(type->valuestring, "system") == 0) {
            auto command = cJSON_GetObjectItem(root, "command");
            if (cJSON_IsString(command)) {
                ESP_LOGI(TAG, "System command: %s", command->valuestring);
                if (strcmp(command->valuestring, "reboot") == 0) {
                    // Do a reboot if user requests a OTA update
                    Schedule([this]() { Reboot(); });
                } else {
                    ESP_LOGW(TAG, "Unknown system command: %s", command->valuestring);
                }
            }
        } else if (strcmp(type->valuestring, "alert") == 0) {
            auto status = cJSON_GetObjectItem(root, "status");
            auto message = cJSON_GetObjectItem(root, "message");
            auto emotion = cJSON_GetObjectItem(root, "emotion");
            if (cJSON_IsString(status) && cJSON_IsString(message) && cJSON_IsString(emotion)) {
                Alert(status->valuestring, message->valuestring, emotion->valuestring,
                      Lang::Sounds::OGG_VIBRATION);
            } else {
                ESP_LOGW(TAG, "Alert command requires status, message and emotion");
            }
#if CONFIG_RECEIVE_CUSTOM_MESSAGE
        } else if (strcmp(type->valuestring, "custom") == 0) {
            auto payload = cJSON_GetObjectItem(root, "payload");
            CJsonStringUniquePtr root_json(cJSON_PrintUnformatted(root));
            ESP_LOGI(TAG, "Received custom message: %s", root_json ? root_json.get() : "");
            if (cJSON_IsObject(payload)) {
                CJsonStringUniquePtr payload_json(cJSON_PrintUnformatted(payload));
                if (payload_json) {
                    Schedule([this, display, payload_str = std::string(payload_json.get())]() {
                        display->SetChatMessage("system", payload_str.c_str());
                    });
                }
            } else {
                ESP_LOGW(TAG, "Invalid custom message format: missing payload");
            }
#endif
        } else {
            ESP_LOGW(TAG, "Unknown message type: %s", type->valuestring);
        }
    });
}

void Application::ShowActivationCode(const std::string& code, const std::string& message) {
    struct digit_sound {
        char digit;
        const std::string_view& sound;
    };
    static const std::array<digit_sound, 10> digit_sounds{
        {digit_sound{'0', Lang::Sounds::OGG_0}, digit_sound{'1', Lang::Sounds::OGG_1},
         digit_sound{'2', Lang::Sounds::OGG_2}, digit_sound{'3', Lang::Sounds::OGG_3},
         digit_sound{'4', Lang::Sounds::OGG_4}, digit_sound{'5', Lang::Sounds::OGG_5},
         digit_sound{'6', Lang::Sounds::OGG_6}, digit_sound{'7', Lang::Sounds::OGG_7},
         digit_sound{'8', Lang::Sounds::OGG_8}, digit_sound{'9', Lang::Sounds::OGG_9}}};

    Board::GetInstance().GetDisplay()->SetActivationCode(code.c_str());
    // This sentence uses 9KB of SRAM, so we need to wait for it to finish
    Alert(Lang::Strings::ACTIVATION, message.c_str(), "link", Lang::Sounds::OGG_ACTIVATION);

    for (const auto& digit : code) {
        auto it = std::find_if(digit_sounds.begin(), digit_sounds.end(),
                               [digit](const digit_sound& ds) { return ds.digit == digit; });
        if (it != digit_sounds.end()) {
            audio_service_.PlaySound(it->sound);
        }
    }
}

void Application::Alert(const char* status, const char* message, const char* emotion,
                        const std::string_view& sound) {
    ESP_LOGW(TAG, "Alert [%s] %s: %s", emotion, status, message);
    auto display = Board::GetInstance().GetDisplay();
    display->SetStatus(status);
    display->SetEmotion(emotion);
    display->SetChatMessage("system", message);
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    display->ShowNotification(message);
#endif
    if (!sound.empty()) {
        audio_service_.PlaySound(sound);
    }
}

void Application::DismissAlert() {
    last_error_message_.clear();
    if (GetDeviceState() == kDeviceStateIdle) {
        auto display = Board::GetInstance().GetDisplay();
        display->SetStatus(Lang::Strings::STANDBY);
        display->SetEmotion("neutral");
        display->SetChatMessage("system", "");
    }
}

void Application::ToggleChatState() { xEventGroupSetBits(event_group_, MAIN_EVENT_TOGGLE_CHAT); }

void Application::StartListening() { xEventGroupSetBits(event_group_, MAIN_EVENT_START_LISTENING); }

void Application::StopListening() { xEventGroupSetBits(event_group_, MAIN_EVENT_STOP_LISTENING); }

void Application::HandleToggleChatEvent() {
    auto state = GetDeviceState();

    if (state == kDeviceStateNotifying) {
        StopNotification();
        state = kDeviceStateIdle;
    }

    if (state == kDeviceStateActivating) {
        SetDeviceState(kDeviceStateIdle);
        return;
    } else if (state == kDeviceStateWifiConfiguring) {
        audio_service_.EnableAudioTesting(true);
        SetDeviceState(kDeviceStateAudioTesting);
        return;
    } else if (state == kDeviceStateAudioTesting) {
        audio_service_.EnableAudioTesting(false);
        SetDeviceState(kDeviceStateWifiConfiguring);
        return;
    }

    if (!protocol_) {
        ESP_LOGE(TAG, "Protocol not initialized");
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        if (state == kDeviceStateIdle) {
            const char* msg = captive_portal_detected_.load(std::memory_order_acquire)
                                  ? "Wi-Fi cần xác thực web. Vuốt xuống để đổi Wi-Fi"
                                  : "Chưa có Internet. Vuốt xuống để kết nối Wi-Fi";
            Board::GetInstance().GetDisplay()->ShowNotification(msg, 4000);
        }
#endif
        return;
    }

    if (state == kDeviceStateIdle) {
        ListeningMode mode = GetDefaultListeningMode();
        if (!protocol_->IsAudioChannelOpened()) {
            SetDeviceState(kDeviceStateConnecting);
            // Schedule to let the state change be processed first (UI update)
            Schedule([this, mode]() { ContinueOpenAudioChannel(mode); });
            return;
        }
        SetListeningMode(mode);
    } else if (state == kDeviceStateSpeaking) {
        AbortSpeaking(kAbortReasonNone);
    } else if (state == kDeviceStateListening) {
        EnqueueCloseChannel(true);
    }
}

void Application::ContinueOpenAudioChannel(ListeningMode mode) {
    // Check state again in case it was changed during scheduling
    if (GetDeviceState() != kDeviceStateConnecting) {
        return;
    }

    // Switch to performance mode before connecting to reduce latency
    auto& board = Board::GetInstance();
    board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);

#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (voice_io_running_.load(std::memory_order_acquire)) {
        const uint32_t gen = voice_net_queue_.BeginGeneration();
        active_voice_gen_.store(gen, std::memory_order_release);
        deskbot_fw::VoiceNetControlCmd cmd{};
        cmd.type = deskbot_fw::VoiceNetCmdType::kOpen;
        cmd.generation = gen;
        cmd.listen_mode = mode;
        cmd.greeting_enabled = false;
        cmd.created_us = esp_timer_get_time();
        voice_net_queue_.PushControl(std::move(cmd));
        return;
    }
#endif

    if (!protocol_->IsAudioChannelOpened()) {
        if (!protocol_->OpenAudioChannel()) {
            // Return to idle so the device is not stuck in the connecting
            // state (not every failure path reports a network error)
            SetDeviceState(kDeviceStateIdle);
            return;
        }
    }

    SetListeningMode(mode);
}

void Application::HandleStartListeningEvent() {
    auto state = GetDeviceState();

    if (state == kDeviceStateNotifying) {
        StopNotification();
        state = kDeviceStateIdle;
    }

    if (state == kDeviceStateActivating) {
        SetDeviceState(kDeviceStateIdle);
        return;
    } else if (state == kDeviceStateWifiConfiguring) {
        audio_service_.EnableAudioTesting(true);
        SetDeviceState(kDeviceStateAudioTesting);
        return;
    }

    if (!protocol_) {
        ESP_LOGE(TAG, "Protocol not initialized");
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        if (state == kDeviceStateIdle) {
            const char* msg = captive_portal_detected_.load(std::memory_order_acquire)
                                  ? "Wi-Fi cần xác thực web. Vuốt xuống để đổi Wi-Fi"
                                  : "Chưa có Internet. Vuốt xuống để kết nối Wi-Fi";
            Board::GetInstance().GetDisplay()->ShowNotification(msg, 4000);
        }
#endif
        return;
    }

    if (state == kDeviceStateIdle) {
        if (!protocol_->IsAudioChannelOpened()) {
            SetDeviceState(kDeviceStateConnecting);
            // Schedule to let the state change be processed first (UI update)
            Schedule([this]() { ContinueOpenAudioChannel(kListeningModeManualStop); });
            return;
        }
        SetListeningMode(kListeningModeManualStop);
    } else if (state == kDeviceStateSpeaking) {
        AbortSpeaking(kAbortReasonNone);
        SetListeningMode(kListeningModeManualStop);
    }
}

void Application::HandleStopListeningEvent() {
    auto state = GetDeviceState();

    if (state == kDeviceStateNotifying) {
        StopNotification();
    } else if (state == kDeviceStateAudioTesting) {
        audio_service_.EnableAudioTesting(false);
        SetDeviceState(kDeviceStateWifiConfiguring);
        return;
    } else if (state == kDeviceStateListening) {
        if (voice_io_running_.load(std::memory_order_acquire)) {
            deskbot_fw::VoiceNetControlCmd cmd{};
            cmd.type = deskbot_fw::VoiceNetCmdType::kStopListening;
            cmd.generation = active_voice_gen_.load(std::memory_order_acquire);
            voice_net_queue_.PushControl(std::move(cmd));
        } else if (protocol_) {
            protocol_->SendStopListening();
        }
        SetDeviceState(kDeviceStateIdle);
    }
}

void Application::HandleWakeWordDetectedEvent() {
    if (!protocol_) {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        // Re-enable WakeNet because detection automatically paused it.
        audio_service_.EnableWakeWordDetection(true);
        const char* msg = captive_portal_detected_.load(std::memory_order_acquire)
                              ? "Wi-Fi cần xác thực web. Vuốt xuống để đổi Wi-Fi"
                              : "Chưa có Internet. Vuốt xuống để kết nối Wi-Fi";
        Board::GetInstance().GetDisplay()->ShowNotification(msg, 4000);
#endif
        return;
    }

    auto state = GetDeviceState();
    auto wake_word = audio_service_.GetLastWakeWord();
    ESP_LOGI(TAG, "Wake word detected: %s (state: %d)", wake_word.c_str(), (int)state);

    if (state == kDeviceStateIdle) {
        BeginWakeWordInvoke(wake_word);
    } else if (state == kDeviceStateNotifying) {
        StopNotification();
        BeginWakeWordInvoke(wake_word);
    } else if (state == kDeviceStateSpeaking || state == kDeviceStateListening) {
        AbortSpeaking(kAbortReasonWakeWordDetected);
        // Clear send queue to avoid sending residues to server
        while (audio_service_.PopPacketFromSendQueue())
            ;

        if (state == kDeviceStateListening) {
            if (voice_io_running_.load(std::memory_order_acquire)) {
                deskbot_fw::VoiceNetControlCmd cmd{};
                cmd.type = deskbot_fw::VoiceNetCmdType::kStartListening;
                cmd.generation = active_voice_gen_.load(std::memory_order_acquire);
                cmd.listen_mode = GetDefaultListeningMode();
                voice_net_queue_.PushControl(std::move(cmd));
            } else {
                protocol_->SendStartListening(GetDefaultListeningMode());
            }
            audio_service_.ResetDecoder();
#if !CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            audio_service_.PlaySound(Lang::Sounds::OGG_POPUP);
#endif
            // Re-enable wake word detection as it was stopped by the detection itself
            audio_service_.EnableWakeWordDetection(true);
        } else {
            // Play popup sound and start listening again
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            audio_service_.ResetDecoder();
            play_popup_on_listening_ = false;
#else
            play_popup_on_listening_ = true;
#endif
            SetListeningMode(GetDefaultListeningMode());
        }
    } else if (state == kDeviceStateActivating) {
        // Restart the activation check if the wake word is detected during activation
        SetDeviceState(kDeviceStateIdle);
    }
}

void Application::BeginWakeWordInvoke(const std::string& wake_word) {
    // Deskbot treats the wake word as a local trigger only.
#if !CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    audio_service_.EncodeWakeWord();
#endif

    // Always pass through the connecting state, even if the audio channel is
    // already opened. ContinueWakeWordInvoke() rejects any other state, so
    // skipping this transition would silently drop the wake word invocation.
    if (!SetDeviceState(kDeviceStateConnecting)) {
        // Wake word detection was stopped by the detection itself; restore it
        // so the device does not become unresponsive to wake words.
        audio_service_.EnableWakeWordDetection(true);
        return;
    }

#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    const int64_t t_wake_us = esp_timer_get_time();
    char wake_id_buf[32]{};
    deskbot_fw::FormatWakeId(static_cast<uint64_t>(t_wake_us),
                             wake_seq_.fetch_add(1U, std::memory_order_relaxed) + 1U,
                             wake_id_buf, sizeof(wake_id_buf));
    const bool greeting_cfg = deskbot_fw::IsWakeGreetingEnabled();
    {
        std::lock_guard<std::mutex> lock(wake_sample_mutex_);
        wake_sample_.Reset(wake_id_buf, t_wake_us,
                           !has_opened_voice_once_.load(std::memory_order_acquire),
                           greeting_cfg);
        wake_early_speech_.Reset(t_wake_us);
    }
    voice_wake_speech_detected_.store(false, std::memory_order_release);

    // Immediate local eye + audio acknowledgment (<150ms target) before any network work.
    auto& board = Board::GetInstance();
    board.NotifyWakeDetectedFeedback();
    const int64_t t_ack_us = esp_timer_get_time();

    // Exit Wi-Fi modem sleep early so the radio is awake while voice processing spins up.
    board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
    const int64_t t_radio_us = esp_timer_get_time();
    {
        std::lock_guard<std::mutex> lock(wake_sample_mutex_);
        wake_sample_.t_local_ack_us = t_ack_us;
        wake_sample_.t_radio_wake_us = t_radio_us;
    }

    // Start capturing the utterance immediately; bounded voice_io queue retains first syllables
    // during channel negotiation so nothing spoken right after "Hi Nemo" is lost.
    play_popup_on_listening_ = false;
    audio_service_.EnableWakeWordDetection(false);
    audio_service_.EnableVoiceProcessing(true, true);
    ContinueWakeWordInvoke(wake_word);
#else
    if (!protocol_->IsAudioChannelOpened()) {
        // Schedule to let the state change be processed first (UI update),
        // then continue with OpenAudioChannel which may block for ~1 second
        Schedule([this, wake_word]() { ContinueWakeWordInvoke(wake_word); });
        return;
    }
    // Channel already opened, continue directly
    ContinueWakeWordInvoke(wake_word);
#endif
}

void Application::ContinueWakeWordInvoke(const std::string& wake_word) {
    // Check state again in case it was changed during scheduling
    if (GetDeviceState() != kDeviceStateConnecting) {
        return;
    }

    // Switch to performance mode before connecting to reduce latency
    auto& board = Board::GetInstance();
    board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);

#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (voice_io_running_.load(std::memory_order_acquire)) {
        // Never block wake behind an obsolete slow preconnect handshake.
        if (preconnect_in_flight_.load(std::memory_order_acquire)) {
            if (auto proto = GetProtocolCopy()) {
                proto->CancelPendingIo();
            }
        }
        std::string wake_id;
        bool greeting_cfg = false;
        {
            std::lock_guard<std::mutex> lock(wake_sample_mutex_);
            wake_id = wake_sample_.wake_id;
            greeting_cfg = wake_sample_.greeting_enabled;
        }
        const uint32_t gen = voice_net_queue_.BeginGeneration();
        active_voice_gen_.store(gen, std::memory_order_release);
        deskbot_fw::VoiceNetControlCmd cmd{};
        cmd.type = deskbot_fw::VoiceNetCmdType::kOpen;
        cmd.generation = gen;
        cmd.listen_mode = GetDefaultListeningMode();
        cmd.greeting_enabled = greeting_cfg;
        cmd.created_us = esp_timer_get_time();
        const std::string wake_id_log = wake_id;
        cmd.wake_id = std::move(wake_id);
        cmd.wake_word = wake_word;
        voice_net_queue_.PushControl(std::move(cmd));
        ESP_LOGI(TAG, "Queued async voice open (gen=%lu, wake_id=%s, greet_cfg=%d)",
                 static_cast<unsigned long>(gen), wake_id_log.c_str(), greeting_cfg ? 1 : 0);
        return;
    }
#endif

    if (!protocol_->IsAudioChannelOpened()) {
        if (!protocol_->OpenAudioChannel()) {
            // Return to idle so the device is not stuck in the connecting
            // state (not every failure path reports a network error), and
            // wake word detection is re-enabled by the idle state handler.
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
            audio_service_.EnableVoiceProcessing(false);
            while (audio_service_.PopPacketFromSendQueue()) {}
#endif
            SetDeviceState(kDeviceStateIdle);
            return;
        }
    }

    ESP_LOGI(TAG, "Wake word detected: %s", wake_word.c_str());
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    play_popup_on_listening_ = false;
    SetListeningMode(GetDefaultListeningMode());
    if (audio_service_.IsAudioProcessorRunning()) {
        protocol_->SendStartListening(listening_mode_);
        ConfigureWakeWordForListening();
        // The normal send event drains captured speech only after this call returns.
        ESP_LOGI(TAG, "Nemo microphone ready (local wake)");
    }
#elif CONFIG_SEND_WAKE_WORD_DATA
    // Encode and send the wake word data to the server
    unsigned sent = 0;
    unsigned failed = 0;
    while (auto packet = audio_service_.PopWakeWordPacket()) {
        if (protocol_->SendAudio(std::move(packet))) {
            ++sent;
        } else {
            ++failed;
        }
    }
    ESP_LOGI(TAG, "Wake audio sent=%u failed=%u", sent, failed);
    SystemInfo::PrintHeapStats();
    // Set the chat state to wake word detected
    protocol_->SendWakeWordDetected(wake_word);
    SetListeningMode(GetDefaultListeningMode());
#else
    // Set flag to play popup sound after state changes to listening
    // (PlaySound here would be cleared by ResetDecoder in EnableVoiceProcessing)
    play_popup_on_listening_ = true;
    SetListeningMode(GetDefaultListeningMode());
#endif
}

void Application::HandleStateChangedEvent() {
    DeviceState new_state = state_machine_.GetState();
    clock_ticks_ = 0;
    listening_silence_ticks_ = 0;
    // Any state change invalidates a pending deferred listening start;
    // the Listening case below re-arms it when needed.
    pending_listening_start_ = false;
    if (new_state != kDeviceStateSpeaking) {
        ClearPendingTtsStop();
        speaking_watchdog_.Clear();
    } else {
        speaking_watchdog_.Reset(esp_timer_get_time());
    }

    auto& board = Board::GetInstance();
    auto display = board.GetDisplay();
    auto led = board.GetLed();
    led->OnStateChanged();

    switch (new_state) {
        case kDeviceStateUnknown:
        case kDeviceStateIdle:
            // Keep a just-raised network error visible. SetDeviceState(idle)
            // queues STATE_CHANGED after Alert(), and the idle handler would
            // otherwise wipe the status, emotion, and chat message.
            if (last_error_message_.empty()) {
                display->SetStatus(Lang::Strings::STANDBY);
                display->ClearChatMessages();  // Clear messages first
                display->SetEmotion(
                    "neutral");  // Then set emotion (wechat mode checks child count)
            }
            audio_service_.EnableVoiceProcessing(false);
            audio_service_.EnableWakeWordDetection(true);
            break;
        case kDeviceStateConnecting:
            display->SetStatus(Lang::Strings::CONNECTING);
            display->SetEmotion("neutral");
            display->SetChatMessage("system", "");
            break;
        case kDeviceStateListening:
            display->SetStatus(Lang::Strings::LISTENING);
            display->SetEmotion("neutral");

            // Make sure the audio processor is running
            if (play_popup_on_listening_ || !audio_service_.IsAudioProcessorRunning()) {
                // For auto mode, wait for the playback queue to drain before enabling
                // voice processing. This prevents audio truncation when STOP arrives
                // late due to network jitter. Instead of blocking the main loop here,
                // defer the start until MAIN_EVENT_PLAYBACK_DRAINED arrives.
                if (listening_mode_ == kListeningModeAutoStop && !audio_service_.IsPlaybackIdle()) {
                    pending_listening_start_ = true;
                } else {
                    StartListeningAudio();
                }
            } else {
                ConfigureWakeWordForListening();
            }
            break;
        case kDeviceStateSpeaking:
            display->SetStatus(Lang::Strings::SPEAKING);

            if (listening_mode_ != kListeningModeRealtime) {
                audio_service_.EnableVoiceProcessing(false);
                while (audio_service_.PopPacketFromSendQueue()) {
                }
                // Only AFE wake word can be detected in speaking mode
                audio_service_.EnableWakeWordDetection(audio_service_.IsAfeWakeWord());
            }
            audio_service_.ResetDecoder();
            break;
        case kDeviceStateNotifying:
            display->SetStatus(Lang::Strings::SPEAKING);
            audio_service_.EnableVoiceProcessing(false);
            audio_service_.EnableWakeWordDetection(audio_service_.IsAfeWakeWord());
            break;
        case kDeviceStateWifiConfiguring:
            audio_service_.EnableVoiceProcessing(false);
            audio_service_.EnableWakeWordDetection(false);
            break;
        default:
            // Do nothing
            break;
    }
}

void Application::ShowStartupWakeWordHint() {
    // A coalesced activation/state event can queue another idle UI cleanup.
    // Wait for it before adding the hint, or ClearChatMessages() would erase it.
    if (!pending_startup_wake_word_hint_ ||
        (xEventGroupGetBits(event_group_) & MAIN_EVENT_STATE_CHANGED)) {
        return;
    }
    pending_startup_wake_word_hint_ = false;
    const auto state = GetDeviceState();
    const bool wake_word_running = audio_service_.IsWakeWordRunning();
    if (state != kDeviceStateIdle || !last_error_message_.empty() || !wake_word_running) {
        ESP_LOGI(TAG, "Startup wake word hint skipped (state=%d, wake word running=%d, error=%d)",
                 static_cast<int>(state), wake_word_running, !last_error_message_.empty());
        return;
    }

    const auto wake_words = audio_service_.GetWakeWords();
    std::string words;
    for (auto it = wake_words.begin(); it != wake_words.end(); ++it) {
        if (it->empty() || std::find(wake_words.begin(), it, *it) != it) {
            continue;
        }
        if (!words.empty()) {
            words += " / ";
        }
        words += *it;
    }
    if (words.empty()) {
        ESP_LOGW(TAG, "Startup wake word hint skipped: no available wake words");
        return;
    }
    std::string message = Lang::Strings::WAKE_WORD_HINT;
    const auto placeholder = message.find("%s");
    if (placeholder == std::string::npos) {
        ESP_LOGE(TAG, "Startup wake word hint skipped: invalid message template");
        return;
    }
    message.replace(placeholder, 2, words);
    if (startup_wake_word_hint_timer_ == nullptr) {
        esp_timer_create_args_t timer_args = {
            .callback =
                [](void* arg) {
                    auto app = static_cast<Application*>(arg);
                    xEventGroupSetBits(app->event_group_, MAIN_EVENT_STARTUP_HINT_TIMEOUT);
                },
            .arg = this,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "startup_hint",
            .skip_unhandled_events = false,
        };
        ESP_ERROR_CHECK(esp_timer_create(&timer_args, &startup_wake_word_hint_timer_));
    }
    ESP_LOGI(TAG, "Startup wake word hint: %s", message.c_str());
    Board::GetInstance().GetDisplay()->SetChatMessage("assistant", message.c_str());
    startup_wake_word_hint_message_ = std::move(message);
    ESP_ERROR_CHECK(esp_timer_start_once(startup_wake_word_hint_timer_, 5000 * 1000));
}

void Application::HideStartupWakeWordHint() {
    if (startup_wake_word_hint_message_.empty()) {
        return;
    }
    // A conversation or alert may have replaced the hint while its timer was running.
    Board::GetInstance().GetDisplay()->RemoveChatMessage("assistant",
                                                         startup_wake_word_hint_message_.c_str());
    startup_wake_word_hint_message_.clear();
}

void Application::StartListeningAudio() {
    // Runs in the main loop, either directly from HandleStateChangedEvent or
    // deferred via MAIN_EVENT_PLAYBACK_DRAINED once the playback queue drains.
    if (GetDeviceState() != kDeviceStateListening) {
        return;
    }

    // Send the start listening command
    if (voice_io_running_.load(std::memory_order_acquire)) {
        deskbot_fw::VoiceNetControlCmd cmd{};
        cmd.type = deskbot_fw::VoiceNetCmdType::kStartListening;
        cmd.generation = active_voice_gen_.load(std::memory_order_acquire);
        cmd.listen_mode = listening_mode_;
        voice_net_queue_.PushControl(std::move(cmd));
    } else if (protocol_) {
        protocol_->SendStartListening(listening_mode_);
    }
    audio_service_.EnableVoiceProcessing(true);

    ConfigureWakeWordForListening();

    // Play popup sound after ResetDecoder (in EnableVoiceProcessing) has been called
    if (play_popup_on_listening_) {
        play_popup_on_listening_ = false;
        audio_service_.PlaySound(Lang::Sounds::OGG_POPUP);
    }
}

void Application::ConfigureWakeWordForListening() {
#ifdef CONFIG_WAKE_WORD_DETECTION_IN_LISTENING
    // Enable wake word detection in listening mode (configured via Kconfig)
    audio_service_.EnableWakeWordDetection(audio_service_.IsAfeWakeWord());
#else
    // Disable wake word detection in listening mode
    audio_service_.EnableWakeWordDetection(false);
#endif
}

void Application::StartNotification(std::string audio_url, std::vector<NotifySubtitle> subtitles) {
    if (GetDeviceState() != kDeviceStateIdle || notify_player_.IsBusy()) {
        ESP_LOGW(TAG, "Ignoring notify message while device is busy");
        return;
    }

    auto& board = Board::GetInstance();
    board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
    audio_service_.EnableVoiceProcessing(false);
    audio_service_.EnableWakeWordDetection(audio_service_.IsAfeWakeWord());
    audio_service_.ReleaseWakeWordResources();
    while (audio_service_.PopPacketFromSendQueue()) {
        // Discard microphone audio left over from a previous conversation.
    }

    if (!SetDeviceState(kDeviceStateNotifying)) {
        board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
        return;
    }

    audio_service_.ResetDecoder();
    uint32_t playback_id = ++notification_playback_id_;
    if (playback_id == 0) {
        playback_id = ++notification_playback_id_;
    }
    audio_service_.PlaySound(Lang::Sounds::OGG_POPUP);

    bool started = notify_player_.Start(
        std::move(audio_url), std::move(subtitles), playback_id,
        [this](uint32_t id, const std::string& text) {
            Schedule([this, id, text]() {
                if (GetDeviceState() == kDeviceStateNotifying && notification_playback_id_ == id) {
                    Board::GetInstance().GetDisplay()->SetChatMessage("assistant", text.c_str());
                }
            });
        },
        [this](uint32_t id, bool success) {
            Schedule([this, id, success]() { HandleNotificationFinished(id, success); });
        });

    if (!started) {
        ESP_LOGE(TAG, "Failed to start notification playback");
        StopNotification();
    }
}

void Application::StopNotification() {
    notify_player_.Stop();
    audio_service_.ResetDecoder();
    auto& board = Board::GetInstance();
    board.GetDisplay()->SetChatMessage("assistant", "");
    board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
    if (GetDeviceState() == kDeviceStateNotifying) {
        SetDeviceState(kDeviceStateIdle);
    }
}

void Application::HandleNotificationFinished(uint32_t playback_id, bool success) {
    if (GetDeviceState() != kDeviceStateNotifying || notification_playback_id_ != playback_id) {
        return;
    }
    ESP_LOGI(TAG, "Notification playback %lu %s", static_cast<unsigned long>(playback_id),
             success ? "completed" : "failed");
    StopNotification();
}

void Application::Schedule(std::function<void()>&& callback) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        main_tasks_.push_back(std::move(callback));
    }
    xEventGroupSetBits(event_group_, MAIN_EVENT_SCHEDULE);
}

void Application::ClearPendingTtsStop() {
    pending_tts_stop_ = false;
    tts_stop_grace_elapsed_ = false;
    if (tts_stop_grace_timer_ != nullptr) {
        esp_timer_stop(tts_stop_grace_timer_);
    }
}

void Application::FinishPendingTtsStop() {
    if (!pending_tts_stop_ || GetDeviceState() != kDeviceStateSpeaking) {
        return;
    }
    if (!tts_stop_grace_elapsed_ || !audio_service_.IsPlaybackIdle()) {
        return;
    }
    ClearPendingTtsStop();
    if (listening_mode_ == kListeningModeManualStop) {
        SetDeviceState(kDeviceStateIdle);
    } else {
        SetDeviceState(kDeviceStateListening);
    }
}

void Application::CheckSpeakingStallWatchdog() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (GetDeviceState() == kDeviceStateSpeaking &&
        deskbot_fw::IsNemoPilotTransportActive()) {
        if (speaking_watchdog_.CheckExpired(esp_timer_get_time(), audio_service_.IsPlaybackIdle(),
                                            aborted_)) {
            RecoverFromStalledSpeaking(aborted_ ? "abort_timeout" : "speaking_stall");
        }
    } else {
        speaking_watchdog_.Clear();
    }
#endif
}

void Application::RecoverFromStalledSpeaking(const char* reason) {
    ESP_LOGW(TAG, "Recovering from stalled speaking (%s), flushing queues and closing audio channel",
             reason != nullptr ? reason : "unknown");
    speaking_watchdog_.Clear();
    ClearPendingTtsStop();
    audio_service_.ResetDecoder();
    while (audio_service_.PopPacketFromSendQueue()) {
    }
    EnqueueCloseChannel(false);
    if (GetDeviceState() == kDeviceStateSpeaking) {
        SetDeviceState(kDeviceStateIdle);
    }
}

void Application::AbortSpeaking(AbortReason reason) {
    ESP_LOGI(TAG, "Abort speaking (reason=%d, state=%d)",
             static_cast<int>(reason), static_cast<int>(GetDeviceState()));
    aborted_ = true;
    ClearPendingTtsStop();
    speaking_watchdog_.Reset(esp_timer_get_time());
    // Immediately flush queued Opus/PCM so tap and wake-word barge-in silence speaker fast.
    audio_service_.ResetDecoder();
    if (auto proto = GetProtocolCopy()) {
        proto->CancelPendingIo();
    }
    if (voice_io_running_.load(std::memory_order_acquire)) {
        deskbot_fw::VoiceNetControlCmd cmd{};
        cmd.type = deskbot_fw::VoiceNetCmdType::kAbort;
        cmd.generation = active_voice_gen_.load(std::memory_order_acquire);
        cmd.abort_reason = reason;
        voice_net_queue_.PushControl(std::move(cmd));
    } else if (auto proto = GetProtocolCopy()) {
        proto->SendAbortSpeaking(reason);
    }
    if (auto proto = GetProtocolCopy();
        (!proto || !proto->IsAudioChannelOpened()) && GetDeviceState() == kDeviceStateSpeaking) {
        SetDeviceState(kDeviceStateIdle);
    }
}

void Application::LogWakeSummaryIfReady(const char* reason) {
    char line[320]{};
    {
        std::lock_guard<std::mutex> lock(wake_sample_mutex_);
        if (wake_sample_.t_wake_detect_us == 0 || wake_sample_.logged) {
            return;
        }
        wake_sample_.logged = true;
        wake_sample_.FormatSummaryLine(line, sizeof(line));
    }
    ESP_LOGI(TAG, "%s trigger=%s", line, reason != nullptr ? reason : "-");
}

void Application::EnqueuePreconnect() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (!voice_io_running_.load(std::memory_order_acquire) ||
        GetDeviceState() != kDeviceStateIdle ||
        ws_in_standby_.load(std::memory_order_acquire) ||
        preconnect_in_flight_.load(std::memory_order_acquire)) {
        return;
    }
    auto proto = GetProtocolCopy();
    if (proto == nullptr || proto->IsAudioChannelOpened()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
        if (!instant_connect_policy_.wifi_connected()) {
            return;
        }
        instant_connect_policy_.OnPreconnectStarted();
    }
    preconnect_in_flight_.store(true, std::memory_order_release);
    deskbot_fw::VoiceNetControlCmd cmd{};
    cmd.type = deskbot_fw::VoiceNetCmdType::kPreconnect;
    cmd.created_us = esp_timer_get_time();
    if (!voice_net_queue_.PushControl(std::move(cmd))) {
        preconnect_in_flight_.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
        instant_connect_policy_.OnPreconnectFailure(esp_timer_get_time());
    }
#endif
}

void Application::EnqueueHeartbeat() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (!voice_io_running_.load(std::memory_order_acquire) ||
        GetDeviceState() != kDeviceStateIdle ||
        !ws_in_standby_.load(std::memory_order_acquire)) {
        return;
    }
    deskbot_fw::VoiceNetControlCmd cmd{};
    cmd.type = deskbot_fw::VoiceNetCmdType::kHeartbeat;
    cmd.created_us = esp_timer_get_time();
    voice_net_queue_.PushControl(std::move(cmd));
#endif
}

void Application::RequestProtocolClose(bool send_goodbye) {
    EnqueueCloseChannel(send_goodbye);
}

void Application::SuspendVoiceChannelForOta() {
    ESP_LOGI(TAG, "Suspending voice standby channel for OTA");
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    ws_in_standby_.store(false, std::memory_order_release);
#endif
    EnqueueCloseChannel(false);
}

void Application::EnqueueCloseChannel(bool send_goodbye) {
    ws_in_standby_.store(false, std::memory_order_release);
    const uint32_t gen = active_voice_gen_.load(std::memory_order_acquire);
    if (auto proto = GetProtocolCopy()) {
        proto->CancelPendingIo();
    }
    if (voice_io_running_.load(std::memory_order_acquire)) {
        if (gen != 0U) {
            voice_net_queue_.CancelGeneration(gen);
        }
        deskbot_fw::VoiceNetControlCmd cmd{};
        cmd.type = deskbot_fw::VoiceNetCmdType::kClose;
        cmd.generation = gen;
        cmd.send_goodbye = send_goodbye;
        voice_net_queue_.PushControl(std::move(cmd));
        return;
    }
    if (auto proto = GetProtocolCopy()) {
        proto->CloseAudioChannel(send_goodbye);
    }
}

void Application::StartVoiceNetWorker() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (voice_io_running_.load(std::memory_order_acquire) || GetProtocolCopy() == nullptr) {
        return;
    }
    voice_net_queue_.Reset();
    if (voice_io_exit_group_ != nullptr) {
        xEventGroupClearBits(voice_io_exit_group_, (1 << 0));
    }
    voice_io_running_.store(true, std::memory_order_release);
    BaseType_t rc = pdFAIL;
    voice_io_stack_in_psram_.store(false, std::memory_order_release);
#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY
    voice_io_stack_in_psram_.store(true, std::memory_order_release);
    rc = xTaskCreatePinnedToCoreWithCaps(
        [](void* arg) {
            static_cast<Application*>(arg)->VoiceNetWorkerLoop();
            vTaskDeleteWithCaps(nullptr);
        },
        "voice_io", 6144, this, 4, &voice_io_task_handle_, 0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (rc != pdPASS) {
        voice_io_stack_in_psram_.store(false, std::memory_order_release);
    }
#endif
    if (rc != pdPASS) {
        ESP_LOGW(TAG, "PSRAM voice_io task creation unavailable/failed; using internal SRAM");
        rc = xTaskCreatePinnedToCore(
            [](void* arg) {
                static_cast<Application*>(arg)->VoiceNetWorkerLoop();
                vTaskDelete(nullptr);
            },
            "voice_io", 6144, this, 4, &voice_io_task_handle_, 0);
    }
    if (rc != pdPASS) {
        voice_io_running_.store(false, std::memory_order_release);
        voice_io_task_handle_ = nullptr;
        ESP_LOGE(TAG, "Failed to start voice_io worker task; falling back to inline path");
    } else {
        ESP_LOGI(TAG, "Started voice_io worker (stack=%s, core=0)",
                 voice_io_stack_in_psram_.load(std::memory_order_acquire) ? "psram" : "sram");
        if (ota_activated_.load(std::memory_order_acquire) &&
            deskbot_fw::IsNemoPilotConfigured()) {
            {
                std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                instant_connect_policy_.OnWifiConnected(esp_timer_get_time());
            }
            if (GetDeviceState() == kDeviceStateIdle) {
                EnqueuePreconnect();
            }
        }
    }
#endif
}

void Application::StopVoiceNetWorker() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    if (!voice_io_running_.load(std::memory_order_acquire)) {
        return;
    }
    if (auto proto = GetProtocolCopy()) {
        proto->CancelPendingIo();
    }
    deskbot_fw::VoiceNetControlCmd shutdown{};
    shutdown.type = deskbot_fw::VoiceNetCmdType::kShutdown;
    voice_net_queue_.PushControl(std::move(shutdown));
    voice_net_queue_.Stop();
    if (voice_io_exit_group_ != nullptr) {
        // Bounded join; shared_ptr<Protocol> prevents use-after-free even if network teardown is slow.
        xEventGroupWaitBits(voice_io_exit_group_, (1 << 0), pdTRUE, pdFALSE, pdMS_TO_TICKS(15000));
    } else {
        for (int i = 0; i < 150 && voice_io_running_.load(std::memory_order_acquire); ++i) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    voice_io_task_handle_ = nullptr;
#endif
}

void Application::VoiceNetWorkerLoop() {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    deskbot_fw::VoiceNetWorkItem item{};
    while (voice_net_queue_.WaitPop(item)) {
        auto proto = GetProtocolCopy();
        if (item.is_control) {
            const auto& cmd = item.control;
            if (cmd.type == deskbot_fw::VoiceNetCmdType::kShutdown) {
                if (proto) {
                    proto->CloseAudioChannel(false);
                }
                break;
            }
            if (proto == nullptr) {
                continue;
            }
            switch (cmd.type) {
                case deskbot_fw::VoiceNetCmdType::kOpen: {
                    if (!voice_net_queue_.IsCurrent(cmd.generation)) {
                        break;
                    }
                    proto->ClearCancelPendingIo();
                    proto->SetWakeTraceId(cmd.wake_id);
                    const bool was_standby = ws_in_standby_.exchange(false, std::memory_order_acq_rel);
                    bool used_preconnect = false;
                    bool already_open = false;
                    bool opened = false;
                    {
                        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                        instant_connect_policy_.OnExitedStandby();
                    }
                    if (proto->IsAudioChannelOpened()) {
                        if (was_standby) {
                            const bool resumed_ok =
                                proto->server_instant_connect()
                                    ? proto->BeginWarmSessionResume(cmd.wake_id)
                                    : proto->ResumeWarmSession(cmd.wake_id, 4500);
                            if (resumed_ok) {
                                used_preconnect = proto->server_instant_connect();
                                already_open = true;
                                opened = true;
                            } else {
                                ESP_LOGI(TAG, "Warm WS resume rejected/expired; reopening fresh channel");
                                proto->CloseAudioChannel(false);
                            }
                        } else {
                            already_open = true;
                            opened = true;
                        }
                    }
                    if (!opened && voice_net_queue_.IsCurrent(cmd.generation)) {
                        opened = proto->OpenAudioChannel();
                    }
                    if (!voice_net_queue_.IsCurrent(cmd.generation)) {
                        if (opened && !already_open) {
                            proto->CloseAudioChannel(false);
                        }
                        break;
                    }
                    const auto metrics = proto->GetLastOpenMetrics();
                    if (!opened) {
                        Schedule([this, gen = cmd.generation, metrics]() {
                            if (active_voice_gen_.load(std::memory_order_acquire) != gen) {
                                return;
                            }
                            {
                                std::lock_guard<std::mutex> lock(wake_sample_mutex_);
                                wake_sample_.open_dns_ms = metrics.dns_ms;
                                wake_sample_.dns_cache_hit = metrics.dns_hit;
                                wake_sample_.open_ws_ms = metrics.ws_connect_ms;
                                wake_sample_.open_hello_ms = metrics.hello_ms;
                                wake_sample_.open_fallback_ms = metrics.fallback_ms;
                                wake_sample_.fault = metrics.used_fallback
                                                         ? deskbot_fw::VoiceFaultDomain::kTunnelEdge
                                                         : deskbot_fw::VoiceFaultDomain::kWifiTls;
                            }
                            LogWakeSummaryIfReady("open_failed");
                            audio_service_.EnableVoiceProcessing(false);
                            while (audio_service_.PopPacketFromSendQueue()) {
                            }
                            if (GetDeviceState() == kDeviceStateConnecting) {
                                SetDeviceState(kDeviceStateIdle);
                            }
                        });
                        break;
                    }
                    active_channel_gen_.store(cmd.generation, std::memory_order_release);
                    has_opened_voice_once_.store(true, std::memory_order_release);
                    const ListeningMode eff_mode =
                        cmd.wake_id.empty() ? cmd.listen_mode : GetDefaultListeningMode();
                    proto->SendStartListening(eff_mode);
                    const bool server_flag_known = proto->HasServerWakeGreetingFlag();
                    const bool greet_enabled = server_flag_known
                                                   ? proto->IsWakeGreetingServerEnabled()
                                                   : cmd.greeting_enabled;
                    bool greet_sent = false;
                    bool greet_suppressed = false;
                    if (!cmd.wake_id.empty()) {
                        bool early_vad = false;
                        const int64_t check_us = esp_timer_get_time();
                        const bool vad_now = audio_service_.IsVoiceDetected();
                        {
                            std::lock_guard<std::mutex> lock(wake_sample_mutex_);
                            early_vad =
                                wake_early_speech_.IsEarlySpeechConfirmed(check_us, vad_now);
                        }
                        early_vad = early_vad ||
                                    voice_wake_speech_detected_.load(std::memory_order_acquire);
                        // Do not suppress listen.detect locally on uncalibrated WebRTC VAD_MODE_1;
                        // Gateway performs authoritative post-AEC PCM RMS suppression + barge-in
                        // while preserving all buffered Connecting speech frames.
                        if (greet_enabled && last_greeting_wake_id_ != cmd.wake_id) {
                            last_greeting_wake_id_ = cmd.wake_id;
                            proto->SendWakeWordDetectedEx(cmd.wake_word, cmd.wake_id, true);
                            greet_sent = true;
                        }
                        ESP_LOGI(TAG,
                                 "Wake greeting check (wake_id=%s, srv_known=%d, enabled=%d, "
                                 "early_vad=%d, sent=%d, sup=%d)",
                                 cmd.wake_id.c_str(), server_flag_known ? 1 : 0,
                                 greet_enabled ? 1 : 0, early_vad ? 1 : 0, greet_sent ? 1 : 0,
                                 greet_suppressed ? 1 : 0);
                    }
                    const std::string sess_id = proto->session_id();
                    const bool is_nemo = deskbot_fw::IsNemoPilotTransportActive();
                    Schedule([this, gen = cmd.generation, eff_mode, sess_id, metrics,
                              already_open, used_preconnect, greet_enabled, greet_sent,
                              greet_suppressed, is_nemo]() {
                        if (active_voice_gen_.load(std::memory_order_acquire) != gen ||
                            GetDeviceState() != kDeviceStateConnecting) {
                            return;
                        }
                        const int64_t ready_us = esp_timer_get_time();
                        char wake_id_log[32]{};
                        int32_t ready_ms_log = -1;
                        {
                            std::lock_guard<std::mutex> lock(wake_sample_mutex_);
                            std::snprintf(wake_sample_.session_id,
                                          sizeof(wake_sample_.session_id), "%s", sess_id.c_str());
                            std::snprintf(wake_sample_.transport,
                                          sizeof(wake_sample_.transport), "%s",
                                          metrics.used_fallback ? "xiaozhi_fallback"
                                          : is_nemo             ? "nemo_pilot"
                                                                : "xiaozhi");
                            wake_sample_.preconnected = used_preconnect;
                            wake_sample_.warm_session_reused = already_open || metrics.reused;
                            wake_sample_.dns_cache_hit = metrics.dns_hit;
                            wake_sample_.open_dns_ms = metrics.dns_ms;
                            wake_sample_.open_ws_ms = metrics.ws_connect_ms;
                            wake_sample_.open_hello_ms = metrics.hello_ms;
                            wake_sample_.open_fallback_ms = metrics.fallback_ms;
                            wake_sample_.greeting_enabled = greet_enabled;
                            wake_sample_.greeting_sent = greet_sent;
                            wake_sample_.greeting_suppressed = greet_suppressed;
                            wake_sample_.t_ready_us = ready_us;
                            std::snprintf(wake_id_log, sizeof(wake_id_log), "%s",
                                          wake_sample_.wake_id);
                            ready_ms_log = wake_sample_.wake_to_ready_ms();
                        }
                        play_popup_on_listening_ = false;
                        SetListeningMode(eff_mode);
                        ConfigureWakeWordForListening();
                        ESP_LOGI(TAG, "Nemo microphone ready (async wake_id=%s, ready_ms=%ld, reused=%d)",
                                 wake_id_log, static_cast<long>(ready_ms_log),
                                 (already_open || metrics.reused) ? 1 : 0);
                        if (!greet_sent) {
                            LogWakeSummaryIfReady("ready_no_greeting");
                        }
                    });
                    break;
                }
                case deskbot_fw::VoiceNetCmdType::kStandby:
                    voice_net_queue_.ClearAudio();
                    if (proto->IsAudioChannelOpened()) {
                        proto->SendStandby();
                    }
                    break;
                case deskbot_fw::VoiceNetCmdType::kPreconnect: {
                    const bool skip = (GetDeviceState() != kDeviceStateIdle ||
                                       proto->IsAudioChannelOpened());
                    if (skip) {
                        preconnect_in_flight_.store(false, std::memory_order_release);
                        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                        if (proto->IsAudioChannelOpened()) {
                            instant_connect_policy_.OnPreconnectSuccess(
                                esp_timer_get_time(), proto->server_heartbeat_sec());
                        } else {
                            instant_connect_policy_.OnPreconnectFailure(esp_timer_get_time());
                        }
                        break;
                    }
                    proto->ClearCancelPendingIo();
                    const bool ok = proto->OpenPreconnectChannel();
                    const auto m = proto->GetLastOpenMetrics();
                    preconnect_in_flight_.store(false, std::memory_order_release);
                    const int64_t now_us = esp_timer_get_time();
                    if (ok && !proto->server_instant_connect()) {
                        // Never hold an unintended idle socket against a non-scoped device or legacy Gateway.
                        proto->CloseAudioChannel(false);
                        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                        instant_connect_policy_.OnPreconnectFailure(now_us);
                        break;
                    }
                    if (ok && GetDeviceState() == kDeviceStateIdle) {
                        ws_in_standby_.store(true, std::memory_order_release);
                        {
                            std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                            instant_connect_policy_.OnPreconnectSuccess(
                                now_us, proto->server_heartbeat_sec());
                        }
                        Board::GetInstance().SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
                        ESP_LOGI(TAG,
                                 "Preconnected idle control channel (instant=%d, hb_s=%d, dns_ms=%ld, dns_hit=%d, ws_ms=%ld, hello_ms=%ld)",
                                 proto->server_instant_connect() ? 1 : 0,
                                 proto->server_heartbeat_sec(),
                                 static_cast<long>(m.dns_ms), m.dns_hit ? 1 : 0,
                                 static_cast<long>(m.ws_connect_ms),
                                 static_cast<long>(m.hello_ms));
                    } else if (ok) {
                        // Device left Idle during preconnect handshake; keep socket for active wake or close cleanly.
                        if (GetDeviceState() == kDeviceStateConnecting) {
                            ws_in_standby_.store(true, std::memory_order_release);
                        } else {
                            proto->CloseAudioChannel(false);
                        }
                        std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                        instant_connect_policy_.OnExitedStandby();
                    } else {
                        uint32_t streak = 0U;
                        {
                            std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                            instant_connect_policy_.OnPreconnectFailure(now_us);
                            streak = instant_connect_policy_.fail_streak();
                        }
                        ESP_LOGW(TAG, "Preconnect failed (backoff streak=%lu)",
                                 static_cast<unsigned long>(streak));
                    }
                    break;
                }
                case deskbot_fw::VoiceNetCmdType::kHeartbeat:
                    if (GetDeviceState() == kDeviceStateIdle &&
                        ws_in_standby_.load(std::memory_order_acquire) &&
                        proto->IsAudioChannelOpened()) {
                        if (!proto->SendHeartbeat()) {
                            ws_in_standby_.store(false, std::memory_order_release);
                            std::lock_guard<std::mutex> lock(instant_connect_mutex_);
                            instant_connect_policy_.OnChannelClosed(esp_timer_get_time());
                        }
                    }
                    break;
                case deskbot_fw::VoiceNetCmdType::kClose:
                    proto->CloseAudioChannel(cmd.send_goodbye);
                    break;
                case deskbot_fw::VoiceNetCmdType::kStartListening:
                    if (voice_net_queue_.IsCurrent(cmd.generation) &&
                        proto->IsAudioChannelOpened()) {
                        proto->SendStartListening(cmd.listen_mode);
                    }
                    break;
                case deskbot_fw::VoiceNetCmdType::kWakeDetected:
                    if (voice_net_queue_.IsCurrent(cmd.generation) &&
                        proto->IsAudioChannelOpened()) {
                        proto->SendWakeWordDetectedEx(cmd.wake_word, cmd.wake_id,
                                                      cmd.greeting_enabled);
                    }
                    break;
                case deskbot_fw::VoiceNetCmdType::kStopListening:
                    if (proto->IsAudioChannelOpened()) {
                        proto->SendStopListening();
                    }
                    break;
                case deskbot_fw::VoiceNetCmdType::kAbort:
                    if (proto->IsAudioChannelOpened()) {
                        proto->SendAbortSpeaking(cmd.abort_reason);
                    }
                    break;
                case deskbot_fw::VoiceNetCmdType::kMcp:
                    if (!cmd.payload.empty()) {
                        proto->SendMcpMessage(cmd.payload);
                    }
                    break;
                case deskbot_fw::VoiceNetCmdType::kNone:
                case deskbot_fw::VoiceNetCmdType::kShutdown:
                    break;
            }
        } else {
            if (proto == nullptr || !voice_net_queue_.IsCurrent(item.audio.generation) ||
                ws_in_standby_.load(std::memory_order_acquire)) {
                continue;
            }
            if (!proto->SendAudio(std::move(item.audio.packet))) {
                voice_net_queue_.ClearAudio();
                Schedule([this]() { CheckSpeakingStallWatchdog(); });
                continue;
            }
            const int64_t up_us = esp_timer_get_time();
            voice_net_queue_.RecordAudioUploaded(up_us);
            std::lock_guard<std::mutex> lock(wake_sample_mutex_);
            if (wake_sample_.t_wake_detect_us > 0 && wake_sample_.t_first_upload_us == 0) {
                wake_sample_.t_first_upload_us = up_us;
            }
        }
    }
#endif
    voice_io_running_.store(false, std::memory_order_release);
    if (voice_io_exit_group_ != nullptr) {
        xEventGroupSetBits(voice_io_exit_group_, (1 << 0));
    }
}

void Application::SetListeningMode(ListeningMode mode) {
    listening_mode_ = mode;
    SetDeviceState(kDeviceStateListening);
}

ListeningMode Application::GetDefaultListeningMode() const {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    // Enable full-duplex realtime barge-in only on Nemo Voice Gateway with Device AEC active;
    // preserve half-duplex AutoStop on XiaoZhi (default or fallback).
    if (aec_mode_ == kAecOnDeviceSide && deskbot_fw::IsNemoPilotTransportActive()) {
        return kListeningModeRealtime;
    }
    return kListeningModeAutoStop;
#else
    return aec_mode_ == kAecOff ? kListeningModeAutoStop : kListeningModeRealtime;
#endif
}

void Application::Reboot() {
    ESP_LOGI(TAG, "Rebooting...");
    if (GetDeviceState() == kDeviceStateNotifying) {
        StopNotification();
    }
    StopVoiceNetWorker();
    // Disconnect the audio channel
    if (protocol_ && protocol_->IsAudioChannelOpened()) {
        protocol_->CloseAudioChannel();
    }
    protocol_.reset();
    audio_service_.Stop();

    vTaskDelay(pdMS_TO_TICKS(1000));
    esp_restart();
}

bool Application::UpgradeFirmware(const std::string& url, const std::string& version) {
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
    ESP_LOGW(TAG, "Direct firmware URL disabled for Nemo");
    return false;
#endif
    auto& board = Board::GetInstance();
    auto display = board.GetDisplay();

    std::string upgrade_url = url;
    std::string version_info = version.empty() ? "(Manual upgrade)" : version;

    if (GetDeviceState() == kDeviceStateNotifying) {
        StopNotification();
    }

    // Close audio channel if it's open
    if (protocol_ && protocol_->IsAudioChannelOpened()) {
        ESP_LOGI(TAG, "Closing audio channel before firmware upgrade");
        protocol_->CloseAudioChannel();
    }
    ESP_LOGI(TAG, "Starting firmware upgrade from URL: %s", upgrade_url.c_str());

    Alert(Lang::Strings::OTA_UPGRADE, Lang::Strings::UPGRADING, "download",
          Lang::Sounds::OGG_UPGRADE);
    vTaskDelay(pdMS_TO_TICKS(3000));

    SetDeviceState(kDeviceStateUpgrading);

    std::string message = std::string(Lang::Strings::NEW_VERSION) + version_info;
    display->SetChatMessage("system", message.c_str());

    board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
    audio_service_.Stop();
    vTaskDelay(pdMS_TO_TICKS(1000));

    bool upgrade_success = Ota::Upgrade(upgrade_url, [this, display](int progress, size_t speed) {
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%d%% %uKB/s", progress, speed / 1024);
        Schedule([display, message = std::string(buffer)]() {
            display->SetChatMessage("system", message.c_str());
        });
    });

    if (!upgrade_success) {
        // Upgrade failed, restart audio service and continue running
        ESP_LOGE(TAG,
                 "Firmware upgrade failed, restarting audio service and continuing operation...");
        audio_service_.Start();                              // Restart audio service
        board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);  // Restore power save level
        Alert(Lang::Strings::ERROR, Lang::Strings::UPGRADE_FAILED, "cancel",
              Lang::Sounds::OGG_EXCLAMATION);
        vTaskDelay(pdMS_TO_TICKS(3000));
        return false;
    } else {
        // Upgrade success, reboot immediately
        ESP_LOGI(TAG, "Firmware upgrade successful, rebooting...");
        display->SetChatMessage("system", "Upgrade successful, rebooting...");
        vTaskDelay(pdMS_TO_TICKS(1000));  // Brief pause to show message
        Reboot();
        return true;
    }
}

void Application::WakeWordInvoke(const std::string& wake_word) {
    if (!protocol_) {
        return;
    }

    auto state = GetDeviceState();

    if (state == kDeviceStateIdle) {
        // May be called from outside the main task (e.g. board button
        // callbacks), so schedule the invocation instead of running it here
        Schedule([this, wake_word]() {
            if (GetDeviceState() == kDeviceStateIdle) {
                BeginWakeWordInvoke(wake_word);
            }
        });
    } else if (state == kDeviceStateNotifying) {
        Schedule([this, wake_word]() {
            if (GetDeviceState() == kDeviceStateNotifying) {
                StopNotification();
                BeginWakeWordInvoke(wake_word);
            }
        });
    } else if (state == kDeviceStateSpeaking) {
        Schedule([this]() { AbortSpeaking(kAbortReasonNone); });
    } else if (state == kDeviceStateListening) {
        Schedule([this]() { EnqueueCloseChannel(true); });
    }
}

bool Application::CanEnterSleepMode() {
    if (GetDeviceState() != kDeviceStateIdle) {
        return false;
    }

    if (protocol_ && protocol_->IsAudioChannelOpened()) {
        return false;
    }

    if (!audio_service_.IsIdle()) {
        return false;
    }

    // Now it is safe to enter sleep mode
    return true;
}

void Application::RegisterMcpBroadcastCallback(std::function<void(const std::string&)> callback) {
    mcp_broadcast_callback_ = std::move(callback);
}

void Application::SendMcpMessage(const std::string& payload) {
    // Always schedule to run in main task for thread safety
    Schedule([this, payload]() {
        if (voice_io_running_.load(std::memory_order_acquire)) {
            deskbot_fw::VoiceNetControlCmd cmd{};
            cmd.type = deskbot_fw::VoiceNetCmdType::kMcp;
            cmd.generation = active_voice_gen_.load(std::memory_order_acquire);
            cmd.payload = payload;
            voice_net_queue_.PushControl(std::move(cmd));
        } else if (protocol_) {
            protocol_->SendMcpMessage(payload);
        }
        if (mcp_broadcast_callback_) {
            mcp_broadcast_callback_(payload);
        }
    });
}

void Application::SetAecMode(AecMode mode) {
    aec_mode_ = mode;
    Schedule([this]() {
        auto& board = Board::GetInstance();
        auto display = board.GetDisplay();
        switch (aec_mode_) {
            case kAecOff:
                audio_service_.EnableDeviceAec(false);
                display->ShowNotification(Lang::Strings::RTC_MODE_OFF);
                break;
            case kAecOnServerSide:
                audio_service_.EnableDeviceAec(false);
                display->ShowNotification(Lang::Strings::RTC_MODE_ON);
                break;
            case kAecOnDeviceSide:
                audio_service_.EnableDeviceAec(true);
                display->ShowNotification(Lang::Strings::RTC_MODE_ON);
                break;
        }

        // If the AEC mode is changed, close the audio channel
        if (voice_io_running_.load(std::memory_order_acquire) ||
            (protocol_ && protocol_->IsAudioChannelOpened())) {
            EnqueueCloseChannel(true);
        }
    });
}

void Application::PlaySound(const std::string_view& sound) { audio_service_.PlaySound(sound); }

void Application::ResetProtocol() {
    Schedule([this]() {
        if (GetDeviceState() == kDeviceStateNotifying) {
            StopNotification();
        }
        StopVoiceNetWorker();
        // Close audio channel if opened
        if (protocol_ && protocol_->IsAudioChannelOpened()) {
            protocol_->CloseAudioChannel();
        }
        // Reset protocol safely (drop reference outside protocol_mutex_).
        std::shared_ptr<Protocol> old_proto;
        {
            std::lock_guard<std::mutex> lock(protocol_mutex_);
            old_proto = std::move(protocol_);
        }
        old_proto.reset();
    });
}

void Application::ReloadProtocol() {
    Schedule([this]() {
        if (!startup_completed_) {
            // Boot activation has not finished; InitializeProtocol() will read latest NVS.
            return;
        }
        if (GetDeviceState() == kDeviceStateNotifying) {
            StopNotification();
        }
        StopVoiceNetWorker();
        std::shared_ptr<Protocol> old_proto;
        {
            std::lock_guard<std::mutex> lock(protocol_mutex_);
            old_proto = std::move(protocol_);
        }
        if (old_proto && old_proto->IsAudioChannelOpened()) {
            old_proto->CloseAudioChannel();
        }
        old_proto.reset();
        while (audio_service_.PopPacketFromSendQueue()) {
        }
        ws_in_standby_.store(false, std::memory_order_release);
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        SetProtocolPtr(deskbot_fw::CreateDeskbotVoiceProtocol(ota_has_mqtt_config_,
                                                              ota_has_websocket_config_));
#else
        if (ota_has_mqtt_config_) {
            SetProtocolPtr(std::make_shared<MqttProtocol>());
        } else if (ota_has_websocket_config_) {
            SetProtocolPtr(std::make_shared<WebsocketProtocol>());
        } else {
            ESP_LOGW(TAG, "No protocol specified in cached OTA config, using MQTT");
            SetProtocolPtr(std::make_shared<MqttProtocol>());
        }
#endif
        ConfigureProtocolCallbacks();
        protocol_->Start();
#if CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT
        StartVoiceNetWorker();
#endif
        if (GetDeviceState() != kDeviceStateIdle) {
            SetDeviceState(kDeviceStateIdle);
        }
    });
}
