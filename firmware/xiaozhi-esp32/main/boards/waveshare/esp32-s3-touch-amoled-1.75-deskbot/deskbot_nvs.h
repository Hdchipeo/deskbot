#pragma once

#include <cstring>
#include <esp_log.h>
#include <nvs.h>

namespace deskbot_fw {
// Called only by configuration commands, never by a render/audio hot path.
// Reopen after commit so ACK confirms the stored blob, not merely RAM state.
template <typename T>
bool SaveVerifiedNvsBlob(const char* ns, const char* key, const T& cfg) {
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(ns, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, key, &cfg, sizeof(cfg));
        if (err == ESP_OK) err = nvs_commit(handle);
        nvs_close(handle);
    }
    if (err == ESP_OK) {
        err = nvs_open(ns, NVS_READONLY, &handle);
        if (err == ESP_OK) {
            T stored{};
            size_t len = sizeof(stored);
            err = nvs_get_blob(handle, key, &stored, &len);
            nvs_close(handle);
            if (err == ESP_OK && (len != sizeof(cfg) || std::memcmp(&stored, &cfg, sizeof(cfg)) != 0)) {
                err = ESP_FAIL;
            }
        }
    }
    if (err != ESP_OK) ESP_LOGE("DeskbotNvs", "%s/%s save failed: %s", ns, key, esp_err_to_name(err));
    return err == ESP_OK;
}
} // namespace deskbot_fw
