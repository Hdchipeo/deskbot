#pragma once

#include "deskbot_ota_key.h"
#include <psa/crypto.h>
#include <stdint.h>
#include <cstring>
#include <cstdio>

namespace deskbot_fw {
inline constexpr char kNemoOtaLayout[] = "Deskbot-S3-AMOLED-175/580000/4e0000/v1";
inline constexpr size_t kNemoOtaSlotSize = 0x580000;

inline uint32_t BuildNumber(const char* version) {
    constexpr char prefix[] = "2.6.0-nemo.";
    if (std::strncmp(version, prefix, sizeof(prefix) - 1) != 0) return 0;
    uint32_t number = 0;
    const char* p = version + sizeof(prefix) - 1;
    if (*p < '1' || *p > '9') return 0;
    for (; *p; ++p) {
        if (*p < '0' || *p > '9' || number > 99999999) return 0;
        number = number * 10 + (*p - '0');
    }
    return number;
}

inline int FormatNemoManifest(char* manifest, size_t capacity, uint32_t build,
                              const char* version, size_t size, const char* digest) {
    return std::snprintf(manifest, capacity,
        "nemo-ota-v1\nkey=pilot-p256\nboard=%s\nchip=esp32s3\nassets_abi=1\n"
        "release=nemo-%lu\nbuild=%lu\nversion=%s\nsize=%lu\nsha256=%s\nartifact=firmware/update.bin\n",
        kNemoOtaLayout, static_cast<unsigned long>(build), static_cast<unsigned long>(build),
        version, static_cast<unsigned long>(size), digest);
}

inline bool VerifyNemoManifest(const char* manifest, size_t length, const uint8_t (&signature)[64]) {
    if (psa_crypto_init() != PSA_SUCCESS) return false;
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attributes, 256);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    mbedtls_svc_key_id_t key;
    auto status = psa_import_key(&attributes, kDeskbotPilotKey, sizeof(kDeskbotPilotKey), &key);
    psa_reset_key_attributes(&attributes);
    if (status != PSA_SUCCESS) return false;
    status = psa_verify_message(key, PSA_ALG_ECDSA(PSA_ALG_SHA_256),
        reinterpret_cast<const uint8_t*>(manifest), length, signature, sizeof(signature));
    psa_destroy_key(key);
    return status == PSA_SUCCESS;
}
}  // namespace deskbot_fw
