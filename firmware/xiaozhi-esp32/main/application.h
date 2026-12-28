#ifndef _APPLICATION_H_
#define _APPLICATION_H_

#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/task.h>
#include <esp_timer.h>

#include <atomic>
#include <string>
#include <mutex>
#include <deque>
#include <memory>
#include <functional>
#include <cstdint>
#include <vector>

#include "protocol.h"
#include "protocols/voice_net_worker.h"
#include "protocols/voice_stall_guard.h"
#include "protocols/voice_wake_telemetry.h"
#include "ota.h"
#include "audio_service.h"
#include "device_state.h"
#include "device_state_machine.h"
#include "notify/notify_player.h"

// Main event bits
#define MAIN_EVENT_SCHEDULE             (1 << 0)
#define MAIN_EVENT_SEND_AUDIO           (1 << 1)
#define MAIN_EVENT_WAKE_WORD_DETECTED   (1 << 2)
#define MAIN_EVENT_VAD_CHANGE           (1 << 3)
#define MAIN_EVENT_ERROR                (1 << 4)
#define MAIN_EVENT_ACTIVATION_DONE      (1 << 5)
#define MAIN_EVENT_CLOCK_TICK           (1 << 6)
#define MAIN_EVENT_NETWORK_CONNECTED    (1 << 7)
#define MAIN_EVENT_NETWORK_DISCONNECTED (1 << 8)
#define MAIN_EVENT_TOGGLE_CHAT          (1 << 9)
#define MAIN_EVENT_START_LISTENING      (1 << 10)
#define MAIN_EVENT_STOP_LISTENING       (1 << 11)
#define MAIN_EVENT_STATE_CHANGED        (1 << 12)
#define MAIN_EVENT_PLAYBACK_DRAINED     (1 << 13)
#define MAIN_EVENT_STARTUP_HINT_TIMEOUT (1 << 14)
#define MAIN_EVENT_PROTOCOL_PENDING (1 << 15)
#define MAIN_EVENT_TTS_STOP_GRACE   (1 << 16)
#define MAIN_EVENT_ACTIVATION_RETRY (1 << 17)

enum AecMode {
    kAecOff,
    kAecOnDeviceSide,
    kAecOnServerSide,
};

class Application {
public:
    static Application& GetInstance() {
        static Application instance;
        return instance;
    }
    // Delete copy constructor and assignment operator
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    /**
     * Initialize the application
     * This sets up display, audio, network callbacks, etc.
     * Network connection starts asynchronously.
     */
    void Initialize();

    /**
     * Run the main event loop
     * This function runs in the main task and never returns.
     * It handles all events including network, state changes, and user interactions.
     */
    void Run();

    DeviceState GetDeviceState() const { return state_machine_.GetState(); }
    bool IsVoiceDetected() const { return audio_service_.IsVoiceDetected(); }
    
    /**
     * Request state transition
     * Returns true if transition was successful
     */
    bool SetDeviceState(DeviceState state);

    /**
     * Schedule a callback to be executed in the main task
     */
    void Schedule(std::function<void()>&& callback);
    void NotifyProtocolPending() { xEventGroupSetBits(event_group_, MAIN_EVENT_PROTOCOL_PENDING); }

    /**
     * Alert with status, message, emotion and optional sound
     */
    void Alert(const char* status, const char* message, const char* emotion = "", const std::string_view& sound = "");
    void DismissAlert();

    void AbortSpeaking(AbortReason reason);
    void SuspendVoiceChannelForOta();

    /**
     * Toggle chat state (event-based, thread-safe)
     * Sends MAIN_EVENT_TOGGLE_CHAT to be handled in Run()
     */
    void ToggleChatState();

    /**
     * Start listening (event-based, thread-safe)
     * Sends MAIN_EVENT_START_LISTENING to be handled in Run()
     */
    void StartListening();

    /**
     * Stop listening (event-based, thread-safe)
     * Sends MAIN_EVENT_STOP_LISTENING to be handled in Run()
     */
    void StopListening();

    void Reboot();
    void WakeWordInvoke(const std::string& wake_word);
    bool UpgradeFirmware(const std::string& url, const std::string& version = "");
    bool CanEnterSleepMode();
    void SendMcpMessage(const std::string& payload);
    void RegisterMcpBroadcastCallback(std::function<void(const std::string&)> callback);
    void SetAecMode(AecMode mode);
    AecMode GetAecMode() const { return aec_mode_; }
    void PlaySound(const std::string_view& sound);
    AudioService& GetAudioService() { return audio_service_; }
    
    /**
     * Reset protocol resources (thread-safe)
     * Can be called from any task to release resources allocated after network connected
     * This includes closing audio channel, resetting protocol and ota objects
     */
    void ResetProtocol();
    void ReloadProtocol();
    void RequestProtocolClose(bool send_goodbye = false);
    void EnterOfflineIdle(const char* notice_msg = nullptr);
    void CancelPendingActivation();
    bool IsNetworkActivated() const { return ota_activated_.load(std::memory_order_acquire); }
    bool IsCaptivePortalDetected() const { return captive_portal_detected_.load(std::memory_order_acquire); }

private:
    Application();
    ~Application();

    std::mutex mutex_;
    std::deque<std::function<void()>> main_tasks_;
    mutable std::mutex protocol_mutex_;
    std::shared_ptr<Protocol> protocol_;
    EventGroupHandle_t event_group_ = nullptr;
    EventGroupHandle_t voice_io_exit_group_ = nullptr;
    esp_timer_handle_t clock_timer_handle_ = nullptr;
    esp_timer_handle_t startup_wake_word_hint_timer_ = nullptr;
    esp_timer_handle_t tts_stop_grace_timer_ = nullptr;
    esp_timer_handle_t activation_retry_timer_ = nullptr;
    DeviceStateMachine state_machine_;
    ListeningMode listening_mode_ = kListeningModeAutoStop;
    AecMode aec_mode_ = kAecOff;
    std::string last_error_message_;
    std::string startup_wake_word_hint_message_;
    AudioService audio_service_;
    NotifyPlayer notify_player_;
    uint32_t notification_playback_id_ = 0;
    std::unique_ptr<Ota> ota_;

    std::function<void(const std::string&)> mcp_broadcast_callback_;

    bool has_server_time_ = false;
    bool startup_completed_ = false;
    bool pending_startup_wake_word_hint_ = false;
    bool aborted_ = false;
    bool assets_version_checked_ = false;
    bool play_popup_on_listening_ = false;  // Flag to play popup sound after state changes to listening
    bool pending_listening_start_ = false;  // Waiting for playback to drain before starting listening (auto mode)
    bool pending_tts_stop_ = false;
    bool tts_stop_grace_elapsed_ = false;
    bool ota_has_mqtt_config_ = false;
    bool ota_has_websocket_config_ = false;
    bool offline_notice_shown_ = false;
    std::atomic<bool> activation_cancel_{false};
    std::atomic<bool> pending_reactivation_{false};
    std::atomic<bool> ota_activated_{false};
    std::atomic<bool> captive_portal_detected_{false};
    int clock_ticks_ = 0;
    int listening_silence_ticks_ = 0;
    deskbot_fw::SpeakingStallWatchdog speaking_watchdog_;
    deskbot_fw::VoiceNetQueue voice_net_queue_;
    deskbot_fw::InstantConnectPolicy instant_connect_policy_;
    std::mutex instant_connect_mutex_;
    deskbot_fw::WakeLatencySample wake_sample_;
    deskbot_fw::WakeEarlySpeechTracker wake_early_speech_;
    std::mutex wake_sample_mutex_;
    std::atomic<uint32_t> active_voice_gen_{0};
    std::atomic<uint32_t> active_channel_gen_{0};
    std::atomic<uint32_t> wake_seq_{0};
    std::atomic<bool> has_opened_voice_once_{false};
    std::atomic<bool> voice_wake_speech_detected_{false};
    std::atomic<bool> voice_io_running_{false};
    std::atomic<bool> voice_io_stack_in_psram_{false};
    std::atomic<bool> ws_in_standby_{false};
    std::atomic<bool> preconnect_in_flight_{false};
    std::string last_greeting_wake_id_;
    TaskHandle_t voice_io_task_handle_ = nullptr;
    TaskHandle_t activation_task_handle_ = nullptr;

    std::shared_ptr<Protocol> GetProtocolCopy() const;
    void SetProtocolPtr(std::shared_ptr<Protocol> proto);


    // Event handlers
    void HandleStateChangedEvent();
    void HandleToggleChatEvent();
    void HandleStartListeningEvent();
    void HandleStopListeningEvent();
    void HandleNetworkConnectedEvent();
    void HandleNetworkDisconnectedEvent();
    void HandleActivationDoneEvent();
    void HandleWakeWordDetectedEvent();
    void ContinueOpenAudioChannel(ListeningMode mode);
    void BeginWakeWordInvoke(const std::string& wake_word);
    void ContinueWakeWordInvoke(const std::string& wake_word);
    void StartVoiceNetWorker();
    void StopVoiceNetWorker();
    void VoiceNetWorkerLoop();
    void EnqueueCloseChannel(bool send_goodbye = true);
    void EnqueuePreconnect();
    void EnqueueHeartbeat();
    void LogWakeSummaryIfReady(const char* reason);
    void StartListeningAudio();
    void ConfigureWakeWordForListening();
    void ShowStartupWakeWordHint();
    void HideStartupWakeWordHint();
    void ClearPendingTtsStop();
    void FinishPendingTtsStop();
    void CheckSpeakingStallWatchdog();
    void RecoverFromStalledSpeaking(const char* reason);
    void StartNotification(std::string audio_url, std::vector<NotifySubtitle> subtitles);
    void StopNotification();
    void HandleNotificationFinished(uint32_t playback_id, bool success);

    // Activation task (runs in background)
    void ActivationTask();

    // Helper methods
    void CheckAssetsVersion();
    bool CheckNewVersion();
    void InitializeProtocol();
    void ConfigureProtocolCallbacks();
    void ShowActivationCode(const std::string& code, const std::string& message);
    void SetListeningMode(ListeningMode mode);
    ListeningMode GetDefaultListeningMode() const;
    
    // State change handler called by state machine
    void OnStateChanged(DeviceState old_state, DeviceState new_state);
};


class TaskPriorityReset {
public:
    TaskPriorityReset(BaseType_t priority) {
        original_priority_ = uxTaskPriorityGet(NULL);
        vTaskPrioritySet(NULL, priority);
    }
    ~TaskPriorityReset() {
        vTaskPrioritySet(NULL, original_priority_);
    }

private:
    BaseType_t original_priority_;
};

#endif // _APPLICATION_H_
