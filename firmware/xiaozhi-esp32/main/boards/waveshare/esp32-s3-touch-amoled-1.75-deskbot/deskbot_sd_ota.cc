#include "deskbot_sd_ota.h"

#include "assets.h"
#include "config.h"
#include "deskbot_nvs.h"
#include "deskbot_ota_manifest.h"

#include <driver/gpio.h>
#include <esp_app_desc.h>
#include <esp_app_format.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <psa/crypto.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <new>
#include <string_view>

namespace deskbot_fw {
namespace {
constexpr char kTag[] = "DeskbotSdOta";
constexpr char kUpdate[] = DESKBOT_SD_MOUNT_POINT "/firmware/update.bin";
constexpr char kLayout[] = "Deskbot-S3-AMOLED-175/580000/4e0000/v1";
constexpr size_t kChunk = 4096;
constexpr size_t kSlot = 0x580000;
constexpr size_t kDescOffset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
constexpr char kNamespace[] = "deskbot_sd";
constexpr char kPending[] = "ota_elf_v1";

bool ConfirmButton() {
    ESP_LOGI(kTag, "Hold BOOT for 1 second, then release to install SD update");
    unsigned held = 0;
    for (int i = 0; i < 120; ++i) {
        vTaskDelay(pdMS_TO_TICKS(50));
        if (gpio_get_level(BOOT_BUTTON_GPIO) == 0) {
            ++held;
        } else if (held >= 20) {
            return true;
        } else {
            held = 0;
        }
    }
    return false;
}

// Verify the ESP image's appended digest and board/layout before erasing the spare slot.
// The digest is also bound to the signed release before writing.
bool Preflight(FILE* f, size_t size, uint8_t* buf, uint8_t (&hash)[32]) {
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&op, PSA_ALG_SHA_256) != PSA_SUCCESS) return false;
    bool match = false;
    size_t carry = 0;
    for (size_t left = size - sizeof(hash); left;) {
        size_t n = std::min(left, kChunk);
        if (std::fread(buf + carry, 1, n, f) != n ||
            psa_hash_update(&op, buf + carry, n) != PSA_SUCCESS) {
            psa_hash_abort(&op);
            return false;
        }
        const auto bytes = std::string_view(reinterpret_cast<char*>(buf), n + carry);
        match |= bytes.find(kLayout) != std::string_view::npos;
        carry = std::min(bytes.size(), sizeof(kLayout) - 2);
        std::memmove(buf, bytes.data() + bytes.size() - carry, carry);
        left -= n;
    }
    size_t len = 0;
    if (psa_hash_finish(&op, hash, sizeof(hash), &len) != PSA_SUCCESS) {
        psa_hash_abort(&op);
        return false;
    }
    return match && len == sizeof(hash) && std::fread(buf, 1, len, f) == len &&
           std::memcmp(hash, buf, len) == 0 && std::fseek(f, 0, SEEK_SET) == 0;
}

// Manifest bytes are reconstructed from the image, then verified with the pinned key.
bool VerifyRelease(FILE* f, size_t size, uint8_t* buf, const esp_app_desc_t& desc, uint8_t (&signed_image_hash)[32]) {
    if (!std::memchr(desc.version, 0, sizeof(desc.version))) return false;
    uint32_t build = BuildNumber(desc.version);
    if (!build || build <= BuildNumber(esp_app_get_description()->version)) return false;

    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&op, PSA_ALG_SHA_256) != PSA_SUCCESS) return false;
    for (size_t left = size - sizeof(signed_image_hash); left;) {
        const size_t n = std::min(left, kChunk);
        if (std::fread(buf, 1, n, f) != n || psa_hash_update(&op, buf, n) != PSA_SUCCESS) {
            psa_hash_abort(&op);
            return false;
        }
        left -= n;
    }
    if (std::fread(signed_image_hash, 1, sizeof(signed_image_hash), f) != sizeof(signed_image_hash) ||
        psa_hash_update(&op, signed_image_hash, sizeof(signed_image_hash)) != PSA_SUCCESS) {
        psa_hash_abort(&op);
        return false;
    }
    uint8_t digest[32];
    size_t len = 0;
    if (psa_hash_finish(&op, digest, sizeof(digest), &len) != PSA_SUCCESS || len != sizeof(digest)) {
        psa_hash_abort(&op);
        return false;
    }
    char hex[65]{};
    for (size_t i = 0; i < sizeof(digest); ++i) std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
    char manifest[384];
    int length = FormatNemoManifest(manifest, sizeof(manifest), build, desc.version, size, hex);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(manifest)) return false;
    std::unique_ptr<FILE, decltype(&std::fclose)> metadata(
        std::fopen(DESKBOT_SD_MOUNT_POINT "/firmware/update.manifest", "rb"), std::fclose);
    std::unique_ptr<FILE, decltype(&std::fclose)> signature_file(
        std::fopen(DESKBOT_SD_MOUNT_POINT "/firmware/update.sig", "rb"), std::fclose);
    uint8_t signature[64];
    if (!metadata || !signature_file ||
        std::fread(buf, 1, length, metadata.get()) != static_cast<size_t>(length) ||
        std::fgetc(metadata.get()) != EOF || std::memcmp(buf, manifest, length) ||
        std::fread(signature, 1, sizeof(signature), signature_file.get()) != sizeof(signature) ||
        std::fgetc(signature_file.get()) != EOF) return false;

    return VerifyNemoManifest(manifest, length, signature) && std::fseek(f, 0, SEEK_SET) == 0;
}

bool Install(FILE* f, size_t size, const esp_partition_t* target, const esp_app_desc_t& desc) {
    std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[kChunk + sizeof(kLayout)]);
    if (!buf) return false;
    uint8_t expected[32];
    uint8_t signed_hash[32];
    if (!VerifyRelease(f, size, buf.get(), desc, signed_hash) ||
        !Preflight(f, size, buf.get(), expected) ||
        std::memcmp(signed_hash, expected, sizeof(expected))) return false;
    esp_ota_handle_t handle;
    if (esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) return false;
    for (size_t left = size; left;) {
        size_t n = std::min(left, kChunk);
        if (std::fread(buf.get(), 1, n, f) != n || esp_ota_write(handle, buf.get(), n) != ESP_OK) {
            esp_ota_abort(handle);
            return false;
        }
        left -= n;
    }
    uint8_t actual[32];
    return esp_ota_end(handle) == ESP_OK &&
           esp_partition_get_sha256(target, actual) == ESP_OK &&
           std::memcmp(expected, actual, sizeof(actual)) == 0 &&
           SaveVerifiedNvsBlob(kNamespace, kPending, desc.app_elf_sha256) &&
           esp_ota_set_boot_partition(target) == ESP_OK;
}
}  // namespace

void CheckSdUpdate() {
    struct stat st{};
    if (stat(kUpdate, &st) || !S_ISREG(st.st_mode) || st.st_size < 4096 || st.st_size > kSlot) return;
    const auto* running = esp_ota_get_running_partition();
    const auto* next = esp_ota_get_next_update_partition(nullptr);
    esp_ota_img_states_t state;
    if (!running || !next || running == next || running->size != kSlot || next->size != kSlot ||
        esp_ota_get_boot_partition() != running ||
        (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)) return;

    std::unique_ptr<FILE, decltype(&std::fclose)> f(std::fopen(kUpdate, "rb"), std::fclose);
    esp_image_header_t image{};
    esp_app_desc_t desc{};
    auto current = esp_app_get_description();
    if (!f || std::fread(&image, 1, sizeof(image), f.get()) != sizeof(image) ||
        image.magic != ESP_IMAGE_HEADER_MAGIC || image.chip_id != ESP_CHIP_ID_ESP32S3 ||
        image.hash_appended != 1 || std::fseek(f.get(), kDescOffset, SEEK_SET) ||
        std::fread(&desc, 1, sizeof(desc), f.get()) != sizeof(desc) ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        std::memcmp(desc.project_name, current->project_name, sizeof(desc.project_name)) ||
        !std::memcmp(desc.app_elf_sha256, current->app_elf_sha256, sizeof(desc.app_elf_sha256)) ||
        std::fseek(f.get(), 0, SEEK_SET) || !ConfirmButton()) return;
    ESP_LOGI(kTag, "Checking signed SD firmware for %s", next->label);
    if (!Install(f.get(), st.st_size, next, desc)) {
        ESP_LOGE(kTag, "SD update failed, keeping running firmware");
        return;
    }
    f.reset();
    ESP_LOGI(kTag, "Verified %s, restarting", next->label);
    esp_restart();
}

void ConfirmSdUpdate() {
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) return;
    void* data = nullptr;
    size_t bytes = 0;
    auto& assets = Assets::GetInstance();
    const bool assets_valid = assets.partition_valid();
    const bool model_valid = assets_valid && assets.GetAssetData("srmodels.bin", data, bytes) && data && bytes;
    const esp_err_t confirmation = model_valid ? esp_ota_mark_app_valid_cancel_rollback() : ESP_ERR_INVALID_STATE;
    if (confirmation == ESP_OK) {
        ESP_LOGI(kTag, "Confirmed Nemo update after local startup checks (model=%u bytes)",
                 static_cast<unsigned>(bytes));
    } else {
        ESP_LOGE(kTag, "Local health check failed: assets=%d model=%d bytes=%u confirm=%s; rolling back",
                 assets_valid, model_valid, static_cast<unsigned>(bytes), esp_err_to_name(confirmation));
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
}
}  // namespace deskbot_fw
