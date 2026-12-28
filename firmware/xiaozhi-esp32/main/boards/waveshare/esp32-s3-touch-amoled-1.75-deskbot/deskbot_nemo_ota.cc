#include "deskbot_nemo_ota.h"
#include "deskbot_ota_manifest.h"
#include "deskbot_ota_retry.h"
#include "deskbot_power_policy.h"
#include "deskbot_sd_http.h"
#include "deskbot_nvs.h"
#include "application.h"
#include "board.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <cJSON.h>
#include <algorithm>
#include <atomic>
#include <memory>

namespace deskbot_fw {
namespace {
constexpr char kTag[] = "NemoOta";
constexpr char kNamespace[] = "nemo_ota";
constexpr char kRecord[] = "job_v1";
constexpr char kApi[] = "https://deskbot-api.chotdiy.store/device/ota/";
constexpr size_t kBlock = 4096;
std::atomic<uint32_t> g_ota_defer_count{0U};
struct Record {
    char job[37]{};
    uint32_t target = 0;
    // 1: accepted, 2: boot selection intended. Cleared only after server ACK.
    uint8_t phase = 0;
};
using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

const char* Field(cJSON* object, const char* field) {
    const auto* node = cJSON_GetObjectItemCaseSensitive(object, field);
    return cJSON_IsString(node) ? node->valuestring : "";
}
bool SafeId(const char* value, size_t limit) {
    size_t n = std::strlen(value);
    if (!n || n > limit) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = value[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}
int Hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}
bool Decode(const char* hex, uint8_t* out, size_t len) {
    if (std::strlen(hex) != len * 2) return false;
    for (size_t i = 0; i < len; ++i) {
        int hi = Hex(hex[2*i]), lo = Hex(hex[2*i+1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}
Record LoadRecord() {
    Record record{};
    nvs_handle_t handle;
    if (nvs_open(kNamespace, NVS_READONLY, &handle) == ESP_OK) {
        size_t size = sizeof(record);
        if (nvs_get_blob(handle, kRecord, &record, &size) != ESP_OK || size != sizeof(record) ||
            !std::memchr(record.job, 0, sizeof(record.job))) record = {};
        nvs_close(handle);
    }
    return record;
}
bool PendingBoot() {
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

class Worker {
public:
    Worker(DeskbotCloudBridge& cloud, std::function<bool()> prepare, std::function<void()> finish,
           std::function<void(OtaUiPhase,uint8_t)> progress, std::function<bool()> should_defer_poll)
        : cloud_(cloud), prepare_(std::move(prepare)), finish_(std::move(finish)),
          progress_(std::move(progress)), should_defer_poll_(std::move(should_defer_poll)) {}
    void Run() {
        uint32_t wait_ms = 30000U;
        uint32_t status_400_backoff_ms = 30000U;
        while (true) {
            vTaskDelay(pdMS_TO_TICKS(wait_ms));
            wait_ms = 30000U;
            if (!cloud_.IsConnected() || PendingBoot()) continue;
            auto config = cloud_.GetConfig();
            if (!config.enabled || !SafeId(config.device_id, 23) || !config.device_secret[0]) continue;
            base_ = std::string(kApi) + config.device_id;
            secret_ = config.device_secret;
            auto pending = LoadRecord();
            if (pending.phase && SafeId(pending.job, 36)) {
                uint32_t current = BuildNumber(esp_app_get_description()->version);
                const char* state = pending.phase == 2 ? (current == pending.target ? "valid" : "rolled_back") : "failed";
                std::string detail;
                if (pending.phase == 1) detail = "interrupted";
                else if (current != pending.target) {
                    detail = std::string("rollback_reset:") + Board::ResetReasonName(esp_reset_reason());
                }
                if (Report(pending.job, state, current == pending.target ? 100 : 0,
                           detail.c_str()) ||
                    last_http_status_ == 404) {
                    SaveVerifiedNvsBlob(kNamespace, kRecord, Record{});
                }
                continue;
            }
            if (Application::GetInstance().GetDeviceState() != kDeviceStateIdle) continue;
            const bool v2_busy = (should_defer_poll_ && should_defer_poll_());
            const size_t psram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
            const bool was_deferred = ota_defer_.IsDeferred();
            const auto decision = ota_defer_.Evaluate(esp_timer_get_time(), v2_busy, psram_largest);
            if (decision.action == OtaDeferAction::kDeferBusy) {
                if (decision.first_defer) {
                    ESP_LOGI(kTag, "Deferring OTA poll while Graphics V2 active (cap=180s)");
                }
                g_ota_defer_count.fetch_add(1U, std::memory_order_relaxed);
                wait_ms = decision.wait_ms;
                continue;
            }
            if (decision.action == OtaDeferAction::kDebounceIdle) {
                wait_ms = decision.wait_ms;
                continue;
            }
            if (decision.action == OtaDeferAction::kDeferLowPsram) {
                ESP_LOGI(kTag, "Deferring OTA poll: PSRAM largest %lu < 160 KiB",
                         static_cast<unsigned long>(psram_largest));
                g_ota_defer_count.fetch_add(1U, std::memory_order_relaxed);
                wait_ms = decision.wait_ms;
                continue;
            }
            if (decision.action == OtaDeferAction::kCapReachedPollNow) {
                ESP_LOGI(kTag, "OTA defer cap (180s) reached; polling now");
            } else if (was_deferred) {
                ESP_LOGI(kTag, "V2 idle >=2s; running deferred OTA poll");
            }
            auto response = Post("/poll", "");
            if (last_http_status_ == 400) {
                wait_ms = status_400_backoff_ms;
                status_400_backoff_ms = std::min<uint32_t>(status_400_backoff_ms * 2U, 300000U);
            } else if (last_http_status_ != 0) {
                status_400_backoff_ms = 30000U;
            }
            auto* job = response ? cJSON_GetObjectItemCaseSensitive(response.get(), "job") : nullptr;
            if (cJSON_IsObject(job)) Process(job);
        }
    }
private:
    void Auth(SdTransferHttp& http) {
        http.SetHeader("Authorization", "Bearer " + secret_);
    }
    Json Post(const std::string& path, const std::string& fields) {
        std::string url = base_ + path;
        SdTransferHttp http(url);
        last_http_status_ = 0;
        Auth(http);
        std::string body = std::string("{\"version\":\"") + esp_app_get_description()->version + "\"" + fields + "}";
        http.SetHeader("Content-Type", "application/json");
        http.SetHeader("Content-Length", std::to_string(body.size()));
        if (!http.Open("POST",url) || !http.Write(body.data(),body.size())) {
            ESP_LOGW(kTag,"OTA request transport failed");
            return Json(nullptr,cJSON_Delete);
        }
        auto status = http.GetStatusCode();
        last_http_status_ = status ? *status : 0;
        if (!status || *status != 200) {
            const size_t dma_before = heap_caps_get_free_size(MALLOC_CAP_DMA);
            char drain[128];
            size_t drained = 0U;
            while (drained < 512U && !http.Complete()) {
                auto n = http.Read(drain, sizeof(drain));
                if (!n || *n <= 0) break;
                drained += static_cast<size_t>(*n);
            }
            http.Close();
            const size_t dma_after = heap_caps_get_free_size(MALLOC_CAP_DMA);
            ESP_LOGW(kTag, "OTA request status %d (drained=%u B, dma=%lu->%lu)",
                     status ? *status : 0,
                     static_cast<unsigned>(drained),
                     static_cast<unsigned long>(dma_before),
                     static_cast<unsigned long>(dma_after));
            return Json(nullptr,cJSON_Delete);
        }
        std::string result;
        char buf[512];
        for (;;) {
            auto n = http.Read(buf,sizeof(buf));
            if (!n || result.size()+*n > 4096) return Json(nullptr,cJSON_Delete);
            if (*n == 0) break;
            result.append(buf,*n);
            if (http.Complete()) break;
        }
        return Json(cJSON_Parse(result.c_str()),cJSON_Delete);
    }
    bool Report(const char* job, const char* state, int progress, const char* error = "") {
        auto body = std::string(",\"state\":\"") + state + "\",\"progress\":" +
            std::to_string(progress) + ",\"error\":\"" + error + "\"";
        auto response = Post(std::string("/report/")+job,body);
        return response && cJSON_IsTrue(cJSON_GetObjectItem(response.get(),"ok"));
    }
    bool OnApplication(const std::function<bool()>& callback) {
        // The main task owns device state. The waiting worker never holds a board lock.
        SemaphoreHandle_t done = xSemaphoreCreateBinary();
        if (!done) return false;
        bool result = false;
        Application::GetInstance().Schedule([&]() { result = callback(); xSemaphoreGive(done); });
        xSemaphoreTake(done,portMAX_DELAY);
        vSemaphoreDelete(done);
        return result;
    }
    void Process(cJSON* job) {
        const char* id = Field(job,"job_id");
        const char* version = Field(job,"version");
        const char* digest = Field(job,"sha256");
        std::string manifest = Field(job,"manifest");
        uint8_t signature[64], expected[32];
        auto* bytes = cJSON_GetObjectItem(job,"size");
        if (!SafeId(id,36) || !cJSON_IsNumber(bytes) || bytes->valuedouble != bytes->valueint ||
            bytes->valueint < 4096 || bytes->valueint > static_cast<int>(kNemoOtaSlotSize)) return;
        size_t size = bytes->valueint;
        uint32_t build = BuildNumber(version);
        char canonical[384];
        int length = FormatNemoManifest(canonical,sizeof(canonical),build,version,size,digest);
        if (!build || build <= BuildNumber(esp_app_get_description()->version) ||
            !Decode(digest,expected,sizeof(expected)) || !Decode(Field(job,"signature"),signature,sizeof(signature)) ||
            length <= 0 || length >= static_cast<int>(sizeof(canonical)) || manifest != canonical ||
            !VerifyNemoManifest(canonical,length,signature)) {
            Report(id,"failed",0,"manifest_invalid");
            return;
        }
        if (!OnApplication(prepare_)) return;
        progress_(OtaUiPhase::kPreparing,0);
        ESP_LOGI(kTag,"Preparing OTA build %lu",static_cast<unsigned long>(build));
        Record record{};
        std::memcpy(record.job,id,std::strlen(id)+1);
        record.target=build;
        record.phase=1;
        bool installed=false;
        if (SaveVerifiedNvsBlob(kNamespace,kRecord,record) && Report(id,"downloading",0)) {
            installed=Download(record,size,version,expected);
        }
        if (installed) {
            ESP_LOGI(kTag,"Verified OTA, rebooting");
            esp_restart();
        }
        progress_(OtaUiPhase::kFailed,0);
        ESP_LOGW(kTag,"OTA installation failed");
        if (Report(id,"failed",0,"install_failed")) SaveVerifiedNvsBlob(kNamespace,kRecord,Record{});
        OnApplication([this]() { finish_(); return true; });
    }
    bool Download(Record& record, size_t size, const char* version, const uint8_t (&expected)[32]) {
        const auto* running=esp_ota_get_running_partition();
        const auto* target=esp_ota_get_next_update_partition(nullptr);
        if (!running || !target || target==running || target->size!=kNemoOtaSlotSize ||
            running->size!=kNemoOtaSlotSize || esp_ota_get_boot_partition()!=running || PendingBoot()) return false;
        auto buffer=std::unique_ptr<uint8_t[]>(new(std::nothrow) uint8_t[kBlock]);
        if (!buffer) return false;
        psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
        esp_ota_handle_t handle=0;
        bool open=false, ok=false;
        size_t received=0;
        OtaReadRetryPolicy retry{};
        for (uint8_t attempt = 0; attempt < OtaReadRetryPolicy::kMaxStreamAttempts; ++attempt) {
            if (attempt > 0) {
                if (open) {
                    esp_ota_abort(handle);
                    handle = 0;
                    open = false;
                }
                psa_hash_abort(&hash);
                hash = PSA_HASH_OPERATION_INIT;
                received = 0;
                ok = false;
                ESP_LOGW(kTag, "Retrying artifact HTTPS download (attempt %u/%u)",
                         static_cast<unsigned>(attempt + 1U),
                         static_cast<unsigned>(OtaReadRetryPolicy::kMaxStreamAttempts));
                vTaskDelay(pdMS_TO_TICKS(OtaReadRetryPolicy::kStreamRetryDelayMs));
            }
            retry.ResetStream();
            // Keep TLS socket scoped separately from verification and report requests.
            {
                const auto url=base_+"/artifact/"+record.job;
                SdTransferHttp http(url, 4096);
                http.SetTimeout(30000);
                Auth(http);
                if (!http.Open("GET",url)) {
                    ESP_LOGW(kTag,"Artifact HTTPS open failed (attempt %u/%u)",
                             static_cast<unsigned>(attempt + 1U),
                             static_cast<unsigned>(OtaReadRetryPolicy::kMaxStreamAttempts));
                    continue;
                }
                auto status=http.GetStatusCode();
                if (!status || *status!=200 || http.ContentLength()!=static_cast<int64_t>(size) ||
                    psa_hash_setup(&hash,PSA_ALG_SHA_256)!=PSA_SUCCESS) {
                    ESP_LOGW(kTag,"Artifact status/length check failed: %d, %lld (attempt %u/%u)",
                             status?*status:0,static_cast<long long>(http.ContentLength()),
                             static_cast<unsigned>(attempt + 1U),
                             static_cast<unsigned>(OtaReadRetryPolicy::kMaxStreamAttempts));
                    continue;
                }
                progress_(OtaUiPhase::kDownloading,0);
                ESP_LOGI(kTag,"Artifact download started: %u bytes (attempt %u/%u)",
                         static_cast<unsigned>(size),
                         static_cast<unsigned>(attempt + 1U),
                         static_cast<unsigned>(OtaReadRetryPolicy::kMaxStreamAttempts));
                const int64_t deadline=esp_timer_get_time()+900000000LL;
                while (received<size && esp_timer_get_time()<deadline) {
                    size_t want=std::min(kBlock,size-received);
                    size_t got=0;
                    while (got<want && esp_timer_get_time()<deadline) {
                        auto n=http.Read(reinterpret_cast<char*>(buffer.get()+got),want-got);
                        if (!n) {
                            const bool is_eagain = http.LastReadWasAgain();
                            if (retry.OnReadError(is_eagain) == OtaReadAction::kRetryRead) {
                                ESP_LOGW(kTag, "Artifact read EAGAIN at %u B (retry %u/%u, attempt %u/%u)",
                                         static_cast<unsigned>(received + got),
                                         static_cast<unsigned>(retry.consecutive_eagain),
                                         static_cast<unsigned>(OtaReadRetryPolicy::kMaxConsecutiveEagain),
                                         static_cast<unsigned>(attempt + 1U),
                                         static_cast<unsigned>(OtaReadRetryPolicy::kMaxStreamAttempts));
                                vTaskDelay(pdMS_TO_TICKS(OtaReadRetryPolicy::kEagainDelayMs));
                                continue;
                            }
                            ESP_LOGW(kTag, "Artifact read error at %u B (eagain=%d, attempt %u/%u)",
                                     static_cast<unsigned>(received + got),
                                     is_eagain ? 1 : 0,
                                     static_cast<unsigned>(attempt + 1U),
                                     static_cast<unsigned>(OtaReadRetryPolicy::kMaxStreamAttempts));
                            break;
                        }
                        if (*n <= 0) break;
                        retry.OnReadBytes(static_cast<size_t>(*n));
                        got += static_cast<size_t>(*n);
                    }
                    if (got!=want) break;
                    if (!received) {
                        esp_image_header_t image{};
                        esp_app_desc_t desc{};
                        std::memcpy(&image,buffer.get(),sizeof(image));
                        std::memcpy(&desc,buffer.get()+sizeof(image)+sizeof(esp_image_segment_header_t),sizeof(desc));
                        if (image.magic!=ESP_IMAGE_HEADER_MAGIC || image.chip_id!=ESP_CHIP_ID_ESP32S3 ||
                            desc.magic_word!=ESP_APP_DESC_MAGIC_WORD ||
                            std::strncmp(desc.version,version,sizeof(desc.version)) ||
                            std::memcmp(desc.project_name,esp_app_get_description()->project_name,sizeof(desc.project_name)) ||
                            esp_ota_begin(target,OTA_WITH_SEQUENTIAL_WRITES,&handle)!=ESP_OK) break;
                        open=true;
                    }
                    if (psa_hash_update(&hash,buffer.get(),got)!=PSA_SUCCESS ||
                        esp_ota_write(handle,buffer.get(),got)!=ESP_OK) break;
                    received+=got;
                    progress_(OtaUiPhase::kDownloading,static_cast<uint8_t>(received*90/size));
                    if (received % (256*1024)==0) {
                        ESP_LOGI(kTag,"Downloaded %u/%u bytes",static_cast<unsigned>(received),static_cast<unsigned>(size));
                        char payload[96];
                        std::snprintf(payload,sizeof(payload),"{\"job_id\":\"%s\",\"progress\":%u}",
                            record.job,static_cast<unsigned>(received*90/size));
                        cloud_.SendDeviceEvent("ota_progress",payload);
                    }
                    vTaskDelay(1);
                }
                if (received==size) {
                    uint8_t digest[32]; size_t n=0;
                    ok=http.Complete() && psa_hash_finish(&hash,digest,sizeof(digest),&n)==PSA_SUCCESS &&
                        n==sizeof(digest) && !std::memcmp(digest,expected,n);
                }
                psa_hash_abort(&hash);
                hash = PSA_HASH_OPERATION_INIT;
            }
            if (ok && open) break;
            ESP_LOGW(kTag,"Artifact attempt %u/%u incomplete at %u bytes",
                     static_cast<unsigned>(attempt + 1U),
                     static_cast<unsigned>(OtaReadRetryPolicy::kMaxStreamAttempts),
                     static_cast<unsigned>(received));
            if (!OtaReadRetryPolicy::CanRestartStream(attempt)) break;
        }
        if (!ok || !open) {
            ESP_LOGW(kTag,"Artifact read/validation failed at %u bytes",static_cast<unsigned>(received));
            if (open) esp_ota_abort(handle);
            return false;
        }
        progress_(OtaUiPhase::kVerifying,95);
        if (esp_ota_end(handle)!=ESP_OK || !Report(record.job,"verifying",95)) return false;
        if (psa_hash_setup(&hash,PSA_ALG_SHA_256)!=PSA_SUCCESS) return false;
        for (size_t offset=0; offset<size;) {
            size_t n=std::min(kBlock,size-offset);
            if (esp_partition_read(target,offset,buffer.get(),n)!=ESP_OK ||
                psa_hash_update(&hash,buffer.get(),n)!=PSA_SUCCESS) {
                psa_hash_abort(&hash);
                return false;
            }
            offset+=n;
            vTaskDelay(1);
        }
        uint8_t digest[32]; size_t n=0;
        ok=psa_hash_finish(&hash,digest,sizeof(digest),&n)==PSA_SUCCESS &&
            n==sizeof(digest) && !std::memcmp(digest,expected,n);
        psa_hash_abort(&hash);
        if (!ok) return false;
        progress_(OtaUiPhase::kRebooting,99);
        if (!Report(record.job,"rebooting",99)) return false;
        record.phase=2;
        return SaveVerifiedNvsBlob(kNamespace,kRecord,record) && esp_ota_set_boot_partition(target)==ESP_OK;
    }
    DeskbotCloudBridge& cloud_;
    std::function<bool()> prepare_;
    std::function<void()> finish_;
    std::function<void(OtaUiPhase,uint8_t)> progress_;
    std::function<bool()> should_defer_poll_;
    std::string base_,secret_;
    int last_http_status_ = 0;
    OtaDeferController ota_defer_{};
};
}
uint32_t GetNemoOtaDeferCount() {
    return g_ota_defer_count.load(std::memory_order_relaxed);
}
void StartNemoOta(DeskbotCloudBridge& cloud, std::function<bool()> prepare, std::function<void()> finish,
                  std::function<void(OtaUiPhase,uint8_t)> progress,
                  std::function<bool()> should_defer_poll) {
    auto* worker = new(std::nothrow) Worker(cloud,std::move(prepare),std::move(finish),
                                            std::move(progress),std::move(should_defer_poll));
    if (!worker) return;
    if (xTaskCreatePinnedToCore([](void* arg) { static_cast<Worker*>(arg)->Run(); },
        "nemo_ota",8192,worker,2,nullptr,tskNO_AFFINITY)!=pdPASS) {
        delete worker;
        ESP_LOGE(kTag,"OTA worker unavailable");
    }
}
}
