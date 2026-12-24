#pragma once

#include "deskbot_sd_storage.h"
#include "deskbot_cloud_health.h"
#include "deskbot_cloud_frames.h"

#include <atomic>
#include <cJSON.h>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <functional>
#include <string>

namespace deskbot_fw {

struct CloudConfigNvs {
    uint32_t magic = 0x4442434CU; // "DBCL"
    uint16_t version = 1U;
    uint8_t  enabled = 0U;
    uint8_t  reserved = 0U;
    char     ws_url[96]{};
    char     pull_base_url[96]{};
    char     device_id[24]{};
    char     device_secret[48]{};
    uint32_t crc32 = 0U;
};

// Outbound TLS WebSocket + HTTPS R2/DO Pull bridge connecting Deskbot-2 to deskbot.chotdiy.store.
// Runs on Core 0 at low priority with atomic .tmp -> SHA-256 -> rename() SD writes.
class DeskbotCloudBridge {
public:
    using TelemetryFn = std::function<std::string()>;
    using RpcFn = std::function<bool(const char* cmd, const cJSON* params, std::string& out_data_json, std::string& out_err)>;
    using SdPathHookFn = std::function<void(const char* sd_rel_path)>;
    using TranslateResultFn = std::function<void(uint32_t req_id, const std::string& translated_text)>;
    using PairingResultFn = std::function<void(bool ok, const std::string& code, const std::string& device_id, const std::string& err)>;

    DeskbotCloudBridge() = default;
    ~DeskbotCloudBridge();

    DeskbotCloudBridge(const DeskbotCloudBridge&) = delete;
    DeskbotCloudBridge& operator=(const DeskbotCloudBridge&) = delete;

    bool Init(DeskbotSdStorage* sd,
              TelemetryFn telemetry_cb,
              RpcFn rpc_cb,
              SdPathHookFn before_write_cb = nullptr,
              SdPathHookFn after_change_cb = nullptr);

    static void ProvisionUsb();
    void SetEnabled(bool enabled);
    void RequestReconnect();
    // Installed before Init. Called only by the Cloud task.
    void SetMusicLookup(TelemetryFn cb) { music_lookup_ = std::move(cb); }
    void SetTranslateCallback(TranslateResultFn cb) { translate_cb_ = std::move(cb); }
    void RequestTranslate(uint32_t req_id, const std::string& text, const char* target_lang = "vi");
    bool RequestPairingCode(std::string& out_code, std::string& out_device_id, std::string& out_err);
    void RequestPairingCodeAsync(PairingResultFn cb);
    void SendDeviceEvent(const char* event_name, const char* params_json);

    bool IsConnected() const { return connected_.load(std::memory_order_acquire); }
    CloudConfigNvs GetConfig() const;
    std::string GetStatusJson() const;

private:
    static void TaskEntry(void* arg);
    void RunTaskLoop();
    void ProcessIncomingMessage(const std::string& msg_text);
    bool HandleBuiltinSdRpc(const char* cmd,
                            const cJSON* params,
                            std::string& out_data_json,
                            std::string& out_err);
    bool ExecuteSdPull(const char* file_id,
                       const char* dst_path,
                       const char* expected_sha256,
                       size_t expected_size,
                       std::string& out_err);
    bool ExecuteSdPullBundle(const char* file_id,
                             const char* dst_path,
                             const char* expected_sha256,
                             size_t expected_size,
                             uint32_t& out_extracted,
                             uint32_t& out_bytes,
                             std::string& out_err);
    bool ExecuteSdPush(const char* src_path,
                       const char* file_id,
                       size_t& out_size,
                       std::string& out_err);
    bool ExecuteSdHash(const char* src_path, std::string& out_data, std::string& out_err);

    static bool IsSafeRelPath(const char* raw, char* out_clean, size_t out_sz);
    static void EnsureParentDirs(const char* sd_rel_path);
    static CloudConfigNvs MakeDefaultConfig();
    static bool ValidateConfig(const CloudConfigNvs& cfg);
    static CloudConfigNvs LoadConfigFromNvs();
    static bool SaveConfigToNvs(CloudConfigNvs cfg);

    DeskbotSdStorage* sd_ = nullptr;
    CloudHeartbeat heartbeat_;
    portMUX_TYPE pong_mux_ = portMUX_INITIALIZER_UNLOCKED;
    DeferredCloudPong pending_pong_;
    TelemetryFn       telemetry_cb_{};
    TelemetryFn       music_lookup_{};
    RpcFn             rpc_cb_{};
    SdPathHookFn      before_write_cb_{};
    SdPathHookFn      after_change_cb_{};
    TranslateResultFn translate_cb_{};

    struct PendingTranslate {
        bool        has_pending = false;
        uint32_t    req_id = 0U;
        std::string text{};
        char        target[12] = "vi";
    };
    PendingTranslate  pending_translate_{};

    static constexpr size_t kEventQueueCap = 4U;
    std::string event_queue_[kEventQueueCap]{};
    size_t      event_head_ = 0U;
    size_t      event_count_ = 0U;

    struct PendingPairingReq {
        bool            has_pending = false;
        PairingResultFn cb{};
    };
    PendingPairingReq pending_pairing_{};

    mutable SemaphoreHandle_t mutex_ = nullptr;
    QueueHandle_t     rx_queue_ = nullptr;
    TaskHandle_t      task_ = nullptr;
    CloudConfigNvs    cfg_{};
    std::atomic<bool> connected_{false};
    std::atomic<bool> reconnect_req_{false};
    std::atomic<uint32_t> stack_hwm_{0U};
    uint32_t          pull_ok_count_ = 0U;
    uint32_t          pull_fail_count_ = 0U;
    bool              initialized_ = false;
};

} // namespace deskbot_fw
