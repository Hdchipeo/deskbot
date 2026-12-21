#include "deskbot_ble_apple.h"

#include "deskbot_nvs.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "store/config/ble_store_config.h"

extern "C" void ble_store_config_init(void);
#endif

#define TAG "DeskbotBleApple"

namespace deskbot_fw {

namespace {

constexpr const char* kNvsNs = "deskbot";
constexpr const char* kNvsKeyCfg = "ble_ios_cfg";

struct BleIosPersistedCfg {
    uint8_t magic = 0xB4U;
    uint8_t enabled = 1U;
    uint8_t hide_otp = 1U;
    uint8_t reserved = 0U;
};

constexpr uint8_t kAncsEventAdded = 0U;
constexpr uint8_t kAncsEventFlagPreExisting = (1U << 2);

constexpr uint8_t kAncsCategoryIncomingCall = 1U;
constexpr uint8_t kAncsCategoryMissedCall = 2U;
constexpr uint8_t kAncsCategorySocial = 4U;
constexpr uint8_t kAncsCategorySchedule = 5U;
constexpr uint8_t kAncsCategoryEmail = 6U;
constexpr uint8_t kAncsCategoryEntertainment = 11U;

constexpr uint8_t kAncsCmdGetNotifAttrs = 0U;
constexpr uint8_t kAncsAttrAppId = 0U;
constexpr uint8_t kAncsAttrTitle = 1U;
constexpr uint8_t kAncsAttrMessage = 3U;

constexpr uint8_t kAmsEntityPlayer = 0U;
constexpr uint8_t kAmsEntityTrack = 2U;
constexpr uint8_t kAmsPlayerAttrName = 0U;
constexpr uint8_t kAmsPlayerAttrPlaybackInfo = 1U;
constexpr uint8_t kAmsTrackAttrArtist = 0U;
constexpr uint8_t kAmsTrackAttrAlbum = 1U;
constexpr uint8_t kAmsTrackAttrTitle = 2U;
constexpr uint8_t kAmsTrackAttrDuration = 3U;

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
// ANCS Service UUID: 7905F431-B5CE-4E99-A40F-4B1E122D00D0
const ble_uuid128_t kAncsSvcUuid = BLE_UUID128_INIT(
    0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4,
    0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79);
// Notification Source: 9FBF120D-6301-42D9-8C58-25E699A21DBD
const ble_uuid128_t kAncsNotifSrcUuid = BLE_UUID128_INIT(
    0xBD, 0x1D, 0xA2, 0x99, 0xE6, 0x25, 0x58, 0x8C,
    0xD9, 0x42, 0x01, 0x63, 0x0D, 0x12, 0xBF, 0x9F);
// Control Point: 69D1D8F3-45E1-49A8-9821-9BBDFDAAD9D9
const ble_uuid128_t kAncsCtrlPtUuid = BLE_UUID128_INIT(
    0xD9, 0xD9, 0xAA, 0xFD, 0xBD, 0x9B, 0x21, 0x98,
    0xA8, 0x49, 0xE1, 0x45, 0xF3, 0xD8, 0xD1, 0x69);
// Data Source: 22EAC6E9-24D6-4BB5-BE44-B36ACE7C7BFB
const ble_uuid128_t kAncsDataSrcUuid = BLE_UUID128_INIT(
    0xFB, 0x7B, 0x7C, 0xCE, 0x6A, 0xB3, 0x44, 0xBE,
    0xB5, 0x4B, 0xD6, 0x24, 0xE9, 0xC6, 0xEA, 0x22);

// AMS Service UUID: 89D3502B-0F36-433A-8EF4-C502AD55F8DC
const ble_uuid128_t kAmsSvcUuid = BLE_UUID128_INIT(
    0xDC, 0xF8, 0x55, 0xAD, 0x02, 0xC5, 0xF4, 0x8E,
    0x3A, 0x43, 0x36, 0x0F, 0x2B, 0x50, 0xD3, 0x89);
// Remote Command: 9B3C81D8-57B1-4A8A-B8DF-0E56F7CA51C2
const ble_uuid128_t kAmsRemoteCmdUuid = BLE_UUID128_INIT(
    0xC2, 0x51, 0xCA, 0xF7, 0x56, 0x0E, 0xDF, 0xB8,
    0x8A, 0x4A, 0xB1, 0x57, 0xD8, 0x81, 0x3C, 0x9B);
// Entity Update: 2F7CABCE-808D-411F-9A0C-BB92BA96C102
const ble_uuid128_t kAmsEntityUpdUuid = BLE_UUID128_INIT(
    0x02, 0xC1, 0x96, 0xBA, 0x92, 0xBB, 0x0C, 0x9A,
    0x1F, 0x41, 0x8D, 0x80, 0xCE, 0xAB, 0x7C, 0x2F);
const ble_uuid16_t kCccdUuid = BLE_UUID16_INIT(BLE_GATT_DSC_CLT_CFG_UUID16);

bool ContainsCaseInsensitive(const char* haystack, const char* needle) {
    if (!haystack || !needle || !*needle) return false;
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               std::tolower(static_cast<unsigned char>(p[i])) ==
                   std::tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}
#else
bool ContainsCaseInsensitive(const char* haystack, const char* needle) {
    (void)haystack;
    (void)needle;
    return false;
}
#endif

void CopySliceBounded(const uint8_t* src, size_t src_len, char* dst, size_t dst_cap) {
    if (dst == nullptr || dst_cap == 0U) return;
    if (src == nullptr || src_len == 0U) {
        dst[0] = '\0';
        return;
    }
    size_t n = std::min(src_len, dst_cap - 1U);
    while (n && n < src_len && (src[n] & 0xc0) == 0x80) --n;
    std::memcpy(dst, src, n);
    dst[n] = '\0';
}

} // namespace

DeskbotBleApple* DeskbotBleApple::s_instance_ = nullptr;

NotifySvgId DeskbotBleApple::MapIosBundleIdToNotifySvg(const char* bundle_id, uint8_t ancs_category_id) {
    const auto icon = NotifySvgIdFromAppId(bundle_id);
    if (icon != NotifySvgId::kGeneric) return icon;

    switch (ancs_category_id) {
        case kAncsCategoryIncomingCall:
        case kAncsCategoryMissedCall:
            return NotifySvgId::kPhone;
        case kAncsCategorySchedule:
            return NotifySvgId::kCalendar;
        case kAncsCategoryEmail:
            return NotifySvgId::kGmail;
        case kAncsCategoryEntertainment:
            return NotifySvgId::kMusic;
        case kAncsCategorySocial:
            return NotifySvgId::kSms;
        default:
            return NotifySvgId::kGeneric;
    }
}

bool DeskbotBleApple::ContainsOtpKeyword(const char* text) {
    if (text == nullptr || text[0] == '\0') return false;
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    return ContainsCaseInsensitive(text, "otp") ||
           ContainsCaseInsensitive(text, "passcode") ||
           ContainsCaseInsensitive(text, "verification code") ||
           ContainsCaseInsensitive(text, "one-time") ||
           ContainsCaseInsensitive(text, "mã xác") ||
           ContainsCaseInsensitive(text, "ma xac") ||
           ContainsCaseInsensitive(text, "mã bảo mật") ||
           ContainsCaseInsensitive(text, "pin ");
#else
    return false;
#endif
}

void DeskbotBleApple::LoadConfigFromNvs() {
    BleIosPersistedCfg cfg{};
    nvs_handle_t h = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(cfg);
        if (nvs_get_blob(h, kNvsKeyCfg, &cfg, &len) == ESP_OK &&
            len == sizeof(cfg) && cfg.magic == 0xB4U) {
            enabled_ = (cfg.enabled != 0U);
            hide_otp_ = (cfg.hide_otp != 0U);
        }
        nvs_close(h);
    }
}

bool DeskbotBleApple::SaveConfigToNvs() const {
    BleIosPersistedCfg cfg{};
    cfg.magic = 0xB4U;
    cfg.enabled = enabled_ ? 1U : 0U;
    cfg.hide_otp = hide_otp_ ? 1U : 0U;
    return SaveVerifiedNvsBlob(kNvsNs, kNvsKeyCfg, cfg);
}

void DeskbotBleApple::Init(NotifyCallback notify_cb, MediaCallback media_cb, const char* adv_name) {
    if (initialized_) return;
    s_instance_ = this;
    notify_cb_ = std::move(notify_cb);
    media_cb_ = std::move(media_cb);
    if (adv_name != nullptr && adv_name[0] != '\0') {
        std::snprintf(adv_name_, sizeof(adv_name_), "%.23s", adv_name);
    }

    LoadConfigFromNvs();
    initialized_ = true;

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    const esp_timer_create_args_t timer_args = {
        .callback = [](void* arg) {
            auto* self = static_cast<DeskbotBleApple*>(arg);
            if (self != nullptr) {
                self->FlushAncsDataBuffer();
            }
        },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "ble_ancs_flush",
        .skip_unhandled_events = true,
    };
    esp_timer_handle_t th = nullptr;
    if (esp_timer_create(&timer_args, &th) == ESP_OK) {
        ancs_flush_timer_ = th;
    }

    const esp_err_t ret = nimble_port_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(ret));
        return;
    }

    ble_hs_cfg.reset_cb = &DeskbotBleApple::OnNimbleReset;
    ble_hs_cfg.sync_cb = &DeskbotBleApple::OnNimbleSync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_att_set_preferred_mtu(247);
    ble_svc_gap_init();
    ble_svc_gap_device_name_set(adv_name_);
    ble_store_config_init();

    nimble_started_ = true;
    nimble_port_freertos_init(&DeskbotBleApple::HostTask);
    ESP_LOGI(TAG, "BLE iOS bridge initialized (name=%s, enabled=%d, hide_otp=%d)",
             adv_name_, enabled_ ? 1 : 0, hide_otp_ ? 1 : 0);
#else
    ESP_LOGW(TAG, "Bluetooth disabled in sdkconfig; DeskbotBleApple running in stub mode");
#endif
}

bool DeskbotBleApple::SetEnabled(bool enabled) {
    enabled_ = enabled;
    const bool saved = SaveConfigToNvs();
    if (enabled_) {
        StartAdvertisingIfEnabled();
    } else {
        StopAdvertisingAndDisconnect();
    }
    return saved;
}

bool DeskbotBleApple::SetHideOtp(bool hide_otp) {
    hide_otp_ = hide_otp;
    return SaveConfigToNvs();
}

bool DeskbotBleApple::ClearBonds() {
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    StopAdvertisingAndDisconnect();
    const int rc = ble_store_clear();
    ESP_LOGI(TAG, "Cleared BLE iOS bonds (rc=%d)", rc);
    if (enabled_) {
        StartAdvertisingIfEnabled();
    }
    return rc == 0;
#else
    return false;
#endif
}

bool DeskbotBleApple::SendMediaCommand(const char* action) {
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    if (!nimble_started_ || !connected_ || !ams_ready_ ||
        conn_handle_ == 0xFFFFU || ams_remote_cmd_val_ == 0U || action == nullptr) {
        return false;
    }

    uint8_t cmd_id = 0xFFU;
    if (std::strcmp(action, "play") == 0) cmd_id = 0U;
    else if (std::strcmp(action, "pause") == 0) cmd_id = 1U;
    else if (std::strcmp(action, "toggle") == 0) cmd_id = 2U;
    else if (std::strcmp(action, "next") == 0) cmd_id = 3U;
    else if (std::strcmp(action, "prev") == 0) cmd_id = 4U;

    if (cmd_id == 0xFFU) return false;

    const int rc = ble_gattc_write_flat(conn_handle_, ams_remote_cmd_val_, &cmd_id, 1U, nullptr, nullptr);
    if (rc != 0) {
        ESP_LOGW(TAG, "AMS RemoteCmd '%s' write failed: rc=%d", action, rc);
        return false;
    }
    return true;
#else
    (void)action;
    return false;
#endif
}

BleAppleStatus DeskbotBleApple::GetStatus() const {
    BleAppleStatus st{};
    st.enabled = enabled_;
    st.connected = connected_;
    st.encrypted = encrypted_;
    st.ancs_ready = ancs_ready_;
    st.ams_ready = ams_ready_;
    st.hide_otp = hide_otp_;
    std::snprintf(st.adv_name, sizeof(st.adv_name), "%.23s", adv_name_);
    return st;
}

void DeskbotBleApple::ResetConnectionState() {
    connected_ = false;
    encrypted_ = false;
    ancs_ready_ = false;
    ams_ready_ = false;
    conn_handle_ = 0xFFFFU;
    mtu_size_ = 23U;
    setup_step_ = SetupStep::kIdle;

    ancs_svc_start_ = 0U;
    ancs_svc_end_ = 0U;
    ancs_notif_src_val_ = 0U;
    ancs_notif_src_cccd_ = 0U;
    ancs_ctrl_point_val_ = 0U;
    ancs_data_src_val_ = 0U;
    ancs_data_src_cccd_ = 0U;

    ams_svc_start_ = 0U;
    ams_svc_end_ = 0U;
    ams_remote_cmd_val_ = 0U;
    ams_entity_upd_val_ = 0U;
    ams_entity_upd_cccd_ = 0U;

    ancs_data_len_ = 0U;
    std::memset(&media_state_, 0, sizeof(media_state_));
    media_state_.accent_rgb = 0xFA243CU;

    if (ancs_flush_timer_ != nullptr) {
        esp_timer_stop(static_cast<esp_timer_handle_t>(ancs_flush_timer_));
    }
}

void DeskbotBleApple::StartAdvertisingIfEnabled() {
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    if (!nimble_started_ || !enabled_ || !ble_hs_synced()) return;
    if (ble_gap_adv_active()) return;

    struct ble_hs_adv_fields fields{};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.sol_uuids128 = &kAncsSvcUuid;
    fields.sol_num_uuids128 = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields failed: rc=%d", rc);
        return;
    }

    struct ble_hs_adv_fields rsp_fields{};
    rsp_fields.name = reinterpret_cast<const uint8_t*>(adv_name_);
    rsp_fields.name_len = static_cast<uint8_t>(std::strlen(adv_name_));
    rsp_fields.name_is_complete = 1;
    rsp_fields.tx_pwr_lvl_is_present = 1;
    rsp_fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    rc = ble_gap_adv_rsp_set_fields(&rsp_fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_rsp_set_fields failed: rc=%d", rc);
        return;
    }

    struct ble_gap_adv_params adv_params{};
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(own_addr_type_, nullptr, BLE_HS_FOREVER,
                           &adv_params, &DeskbotBleApple::GapEventCb, this);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "ble_gap_adv_start failed: rc=%d", rc);
    } else {
        ESP_LOGI(TAG, "BLE advertising active as '%s'", adv_name_);
    }
#endif
}

void DeskbotBleApple::StopAdvertisingAndDisconnect() {
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    if (!nimble_started_) return;
    if (ble_gap_adv_active()) {
        ble_gap_adv_stop();
    }
    if (connected_ && conn_handle_ != 0xFFFFU) {
        ble_gap_terminate(conn_handle_, BLE_ERR_REM_USER_CONN_TERM);
    }
    if (media_state_.active && media_cb_) {
        media_state_.active = false;
        media_state_.playing = false;
        media_cb_(media_state_);
    }
    ResetConnectionState();
#endif
}

void DeskbotBleApple::RunNextSetupStep() {
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    if (!connected_ || conn_handle_ == 0xFFFFU) return;

    while (setup_step_ != SetupStep::kDone && setup_step_ != SetupStep::kIdle) {
        int rc = 0;
        switch (setup_step_) {
            case SetupStep::kExchangeMtu:
                rc = ble_gattc_exchange_mtu(conn_handle_, &DeskbotBleApple::GattMtuCb, this);
                if (rc == 0) return;
                setup_step_ = SetupStep::kDiscAncsSvc;
                break;

            case SetupStep::kDiscAncsSvc:
                rc = ble_gattc_disc_svc_by_uuid(conn_handle_, &kAncsSvcUuid.u,
                                                &DeskbotBleApple::GattDiscSvcCb, this);
                if (rc == 0) return;
                setup_step_ = SetupStep::kDiscAmsSvc;
                break;

            case SetupStep::kDiscAncsChrs:
                if (ancs_svc_start_ != 0U && ancs_svc_end_ >= ancs_svc_start_) {
                    rc = ble_gattc_disc_all_chrs(conn_handle_, ancs_svc_start_, ancs_svc_end_,
                                                 &DeskbotBleApple::GattDiscChrCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDiscAmsSvc;
                break;

            case SetupStep::kDiscAncsNotifSrcDsc:
                if (ancs_notif_src_val_ != 0U && ancs_notif_src_val_ < ancs_svc_end_) {
                    rc = ble_gattc_disc_all_dscs(conn_handle_, ancs_notif_src_val_, ancs_svc_end_,
                                                 &DeskbotBleApple::GattDiscDscCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDiscAncsDataSrcDsc;
                break;

            case SetupStep::kWriteAncsNotifSrcCccd:
                if (ancs_notif_src_cccd_ != 0U) {
                    const uint8_t cccd[2] = {0x01, 0x00};
                    rc = ble_gattc_write_flat(conn_handle_, ancs_notif_src_cccd_, cccd, sizeof(cccd),
                                              &DeskbotBleApple::GattWriteDoneCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDiscAncsDataSrcDsc;
                break;

            case SetupStep::kDiscAncsDataSrcDsc:
                if (ancs_data_src_val_ != 0U && ancs_data_src_val_ < ancs_svc_end_) {
                    rc = ble_gattc_disc_all_dscs(conn_handle_, ancs_data_src_val_, ancs_svc_end_,
                                                 &DeskbotBleApple::GattDiscDscCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDiscAmsSvc;
                break;

            case SetupStep::kWriteAncsDataSrcCccd:
                if (ancs_data_src_cccd_ != 0U) {
                    const uint8_t cccd[2] = {0x01, 0x00};
                    rc = ble_gattc_write_flat(conn_handle_, ancs_data_src_cccd_, cccd, sizeof(cccd),
                                              &DeskbotBleApple::GattWriteDoneCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDiscAmsSvc;
                break;

            case SetupStep::kDiscAmsSvc:
                rc = ble_gattc_disc_svc_by_uuid(conn_handle_, &kAmsSvcUuid.u,
                                                &DeskbotBleApple::GattDiscSvcCb, this);
                if (rc == 0) return;
                setup_step_ = SetupStep::kDone;
                break;

            case SetupStep::kDiscAmsChrs:
                if (ams_svc_start_ != 0U && ams_svc_end_ >= ams_svc_start_) {
                    rc = ble_gattc_disc_all_chrs(conn_handle_, ams_svc_start_, ams_svc_end_,
                                                 &DeskbotBleApple::GattDiscChrCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDone;
                break;

            case SetupStep::kDiscAmsEntityDsc:
                if (ams_entity_upd_val_ != 0U && ams_entity_upd_val_ < ams_svc_end_) {
                    rc = ble_gattc_disc_all_dscs(conn_handle_, ams_entity_upd_val_, ams_svc_end_,
                                                 &DeskbotBleApple::GattDiscDscCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDone;
                break;

            case SetupStep::kWriteAmsEntityCccd:
                if (ams_entity_upd_cccd_ != 0U) {
                    const uint8_t cccd[2] = {0x01, 0x00};
                    rc = ble_gattc_write_flat(conn_handle_, ams_entity_upd_cccd_, cccd, sizeof(cccd),
                                              &DeskbotBleApple::GattWriteDoneCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDone;
                break;

            case SetupStep::kRegAmsPlayer:
                if (ams_entity_upd_val_ != 0U) {
                    const uint8_t reg_player[3] = {
                        kAmsEntityPlayer,
                        kAmsPlayerAttrName,
                        kAmsPlayerAttrPlaybackInfo,
                    };
                    rc = ble_gattc_write_flat(conn_handle_, ams_entity_upd_val_, reg_player,
                                              sizeof(reg_player), &DeskbotBleApple::GattWriteDoneCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kRegAmsTrack;
                break;

            case SetupStep::kRegAmsTrack:
                if (ams_entity_upd_val_ != 0U) {
                    const uint8_t reg_track[5] = {
                        kAmsEntityTrack,
                        kAmsTrackAttrArtist,
                        kAmsTrackAttrAlbum,
                        kAmsTrackAttrTitle,
                        kAmsTrackAttrDuration,
                    };
                    rc = ble_gattc_write_flat(conn_handle_, ams_entity_upd_val_, reg_track,
                                              sizeof(reg_track), &DeskbotBleApple::GattWriteDoneCb, this);
                    if (rc == 0) return;
                }
                setup_step_ = SetupStep::kDone;
                break;

            default:
                setup_step_ = SetupStep::kDone;
                break;
        }
    }

    ESP_LOGI(TAG, "GATT setup finished (ancs=%d, ams=%d)",
             ancs_ready_ ? 1 : 0, ams_ready_ ? 1 : 0);
#endif
}

void DeskbotBleApple::RequestAncsAttributes(const uint8_t uid[4]) {
#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
    if (ancs_ctrl_point_val_ == 0U || conn_handle_ == 0xFFFFU) return;

    uint8_t cmd[16]{};
    size_t idx = 0U;
    cmd[idx++] = kAncsCmdGetNotifAttrs;
    std::memcpy(&cmd[idx], uid, 4U);
    idx += 4U;

    // 1) AppIdentifier (no length bytes)
    cmd[idx++] = kAncsAttrAppId;
    // 2) Title (max 47 bytes LE16)
    cmd[idx++] = kAncsAttrTitle;
    cmd[idx++] = 47U;
    cmd[idx++] = 0U;
    // 3) Message (max 159 bytes LE16)
    cmd[idx++] = kAncsAttrMessage;
    cmd[idx++] = 159U;
    cmd[idx++] = 0U;

    const int rc = ble_gattc_write_flat(conn_handle_, ancs_ctrl_point_val_, cmd,
                                        static_cast<uint16_t>(idx), nullptr, nullptr);
    if (rc != 0) {
        ESP_LOGW(TAG, "ANCS GetNotificationAttributes failed: rc=%d", rc);
    }
#else
    (void)uid;
#endif
}

void DeskbotBleApple::HandleAncsNotificationSource(const uint8_t* data, uint16_t len) {
    if (data == nullptr || len < 8U || !enabled_) return;
    const uint8_t event_id = data[0];
    const uint8_t event_flags = data[1];
    const uint8_t category_id = data[2];

    // Ignore removed/modified or pre-existing queued notifications from before BLE connect.
    if (event_id != kAncsEventAdded || (event_flags & kAncsEventFlagPreExisting) != 0U) {
        return;
    }

    last_category_id_ = category_id;
    std::memcpy(last_notif_uid_, &data[4], 4U);
    RequestAncsAttributes(last_notif_uid_);
}

void DeskbotBleApple::HandleAncsDataSourceChunk(const uint8_t* data, uint16_t len) {
    if (data == nullptr || len == 0U) return;
    if (ancs_data_len_ + len > sizeof(ancs_data_buf_)) {
        ESP_LOGW(TAG, "ANCS Data Source buffer reset (%u + %u)",
                 static_cast<unsigned>(ancs_data_len_), static_cast<unsigned>(len));
        ancs_data_len_ = 0U;
    }
    const uint16_t copy_len = static_cast<uint16_t>(
        std::min<size_t>(len, sizeof(ancs_data_buf_) - ancs_data_len_));
    std::memcpy(&ancs_data_buf_[ancs_data_len_], data, copy_len);
    ancs_data_len_ = static_cast<uint16_t>(ancs_data_len_ + copy_len);

    if (len >= (mtu_size_ > 3U ? mtu_size_ - 3U : 20U) && ancs_flush_timer_ != nullptr) {
        auto* th = static_cast<esp_timer_handle_t>(ancs_flush_timer_);
        esp_timer_stop(th);
        esp_timer_start_once(th, 120000ULL); // 120ms multi-fragment grace window
    } else {
        FlushAncsDataBuffer();
    }
}

void DeskbotBleApple::FlushAncsDataBuffer() {
    if (ancs_flush_timer_ != nullptr) {
        esp_timer_stop(static_cast<esp_timer_handle_t>(ancs_flush_timer_));
    }
    if (ancs_data_len_ < 5U) {
        ancs_data_len_ = 0U;
        return;
    }
    if (ancs_data_buf_[0] != kAncsCmdGetNotifAttrs) {
        ancs_data_len_ = 0U;
        return;
    }

    char bundle_id[64]{};
    PhoneNotificationMsg msg{};
    msg.duration_ms = 6000U;
    msg.chime = true;

    size_t pos = 5U;
    while (pos + 3U <= ancs_data_len_) {
        const uint8_t attr_id = ancs_data_buf_[pos];
        const uint16_t attr_len = static_cast<uint16_t>(
            ancs_data_buf_[pos + 1U] | (static_cast<uint16_t>(ancs_data_buf_[pos + 2U]) << 8U));
        pos += 3U;
        if (pos + attr_len > ancs_data_len_) {
            break;
        }
        const uint8_t* val = &ancs_data_buf_[pos];
        if (attr_id == kAncsAttrAppId) {
            CopySliceBounded(val, attr_len, bundle_id, sizeof(bundle_id));
        } else if (attr_id == kAncsAttrTitle) {
            CopySliceBounded(val, attr_len, msg.sender, sizeof(msg.sender));
        } else if (attr_id == kAncsAttrMessage) {
            CopySliceBounded(val, attr_len, msg.body, sizeof(msg.body));
        }
        pos += attr_len;
    }

    ancs_data_len_ = 0U;
    msg.app_icon = MapIosBundleIdToNotifySvg(bundle_id, last_category_id_);
    if (msg.sender[0] == '\0') {
        std::snprintf(msg.sender, sizeof(msg.sender), "%.47s",
                      bundle_id[0] != '\0' ? bundle_id : "iPhone");
    }

    if (hide_otp_ && (ContainsOtpKeyword(msg.sender) || ContainsOtpKeyword(msg.body))) {
        std::snprintf(msg.body, sizeof(msg.body), "Nội dung chứa mã OTP đã được ẩn.");
    }

    if (notify_cb_) {
        notify_cb_(msg);
    }
}

void DeskbotBleApple::UpdateAccentForSource(const char* src) {
    if (src == nullptr) {
        media_state_.accent_rgb = 0xFA243CU;
        return;
    }
    if (std::strstr(src, "Spotify") != nullptr || std::strstr(src, "SPOTIFY") != nullptr) {
        media_state_.accent_rgb = 0x1DB954U;
    } else if (std::strstr(src, "YouTube") != nullptr) {
        media_state_.accent_rgb = 0xFF0000U;
    } else if (std::strstr(src, "Zing") != nullptr) {
        media_state_.accent_rgb = 0x8B5CF6U;
    } else {
        media_state_.accent_rgb = 0xFA243CU; // Apple Music accent
    }
}

void DeskbotBleApple::HandleAmsEntityUpdate(const uint8_t* data, uint16_t len) {
    if (data == nullptr || len < 3U || !enabled_) return;
    const uint8_t entity = data[0];
    const uint8_t attr = data[1];
    const uint8_t* val = &data[3];
    const size_t val_len = static_cast<size_t>(len - 3U);

    media_state_.ams = true;
    media_state_.fresh_position = false;
    if (entity == kAmsEntityPlayer) {
        if (attr == kAmsPlayerAttrName) {
            CopySliceBounded(val, val_len, media_state_.source, sizeof(media_state_.source));
            UpdateAccentForSource(media_state_.source);
        } else if (attr == kAmsPlayerAttrPlaybackInfo) {
            // Format: "<state>,<rate>,<elapsed_sec>" where state: '0'=Paused, '1'=Playing
            char buf[32]{};
            CopySliceBounded(val, val_len, buf, sizeof(buf));
            media_state_.playing = (buf[0] == '1' || buf[0] == '2' || buf[0] == '3');
            media_state_.active = media_state_.playing ||
                                  (media_state_.title[0] != '\0' && buf[0] == '0');
            const char* first_comma = std::strchr(buf, ',');
            const char* second_comma = (first_comma != nullptr) ? std::strchr(first_comma + 1, ',') : nullptr;
            if (second_comma != nullptr) {
                const double elapsed_sec = std::strtod(second_comma + 1, nullptr);
                const double rate = std::strtod(first_comma+1, nullptr);
                if (elapsed_sec >= 0.0 && elapsed_sec < 4294967.0 && rate >= -16 && rate <= 16) {
                    media_state_.fresh_position = true;
                    media_state_.rate = static_cast<float>(rate);
                    media_state_.position_ms = static_cast<uint32_t>(elapsed_sec * 1000.0);
                }
            }
        }
    } else if (entity == kAmsEntityTrack) {
        if (attr == kAmsTrackAttrArtist) {
            CopySliceBounded(val, val_len, media_state_.artist, sizeof(media_state_.artist));
        } else if (attr == kAmsTrackAttrAlbum) {
            CopySliceBounded(val, val_len, media_state_.album, sizeof(media_state_.album));
        } else if (attr == kAmsTrackAttrTitle) {
            CopySliceBounded(val, val_len, media_state_.title, sizeof(media_state_.title));
            if (media_state_.title[0] != '\0') {
                media_state_.active = true;
            }
        } else if (attr == kAmsTrackAttrDuration) {
            char buf[24]{};
            CopySliceBounded(val, val_len, buf, sizeof(buf));
            const double dur_sec = std::strtod(buf, nullptr);
            media_state_.duration_ms = (dur_sec > 0.0 && dur_sec < 4294967.0) ? static_cast<uint32_t>(dur_sec * 1000.0) : 0U;
        }
    }

    if (media_state_.source[0] == '\0') {
        std::snprintf(media_state_.source, sizeof(media_state_.source), "APPLE MUSIC");
        media_state_.accent_rgb = 0xFA243CU;
    }

    if (media_cb_ && (media_state_.playing || media_state_.title[0] != '\0' || !media_state_.active)) {
        ESP_LOGI(TAG, "AMS media update: active=%d playing=%d title='%.32s' src='%.16s'",
                 media_state_.active ? 1 : 0, media_state_.playing ? 1 : 0,
                 media_state_.title, media_state_.source);
        media_cb_(media_state_);
    }
}

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
void DeskbotBleApple::OnNimbleReset(int reason) {
    ESP_LOGW(TAG, "NimBLE host reset; reason=%d", reason);
}

void DeskbotBleApple::OnNimbleSync() {
    auto* self = s_instance_;
    if (self == nullptr) return;

    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_util_ensure_addr failed: rc=%d", rc);
        return;
    }
    rc = ble_hs_id_infer_auto(0, &self->own_addr_type_);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_id_infer_auto failed: rc=%d", rc);
        return;
    }
    self->StartAdvertisingIfEnabled();
}

void DeskbotBleApple::HostTask(void* param) {
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

int DeskbotBleApple::GattMtuCb(uint16_t conn_handle, const struct ble_gatt_error* error,
                               uint16_t mtu, void* arg) {
    auto* self = static_cast<DeskbotBleApple*>(arg);
    if (self == nullptr || conn_handle != self->conn_handle_) return 0;
    if (error != nullptr && error->status == 0 && mtu >= 23U) {
        self->mtu_size_ = mtu;
    }
    if (self->setup_step_ == SetupStep::kExchangeMtu) {
        self->setup_step_ = SetupStep::kDiscAncsSvc;
        self->RunNextSetupStep();
    }
    return 0;
}

int DeskbotBleApple::GattDiscSvcCb(uint16_t conn_handle, const struct ble_gatt_error* error,
                                   const struct ble_gatt_svc* svc, void* arg) {
    auto* self = static_cast<DeskbotBleApple*>(arg);
    if (self == nullptr || conn_handle != self->conn_handle_) return 0;

    if (error->status == 0 && svc != nullptr) {
        if (self->setup_step_ == SetupStep::kDiscAncsSvc) {
            self->ancs_svc_start_ = svc->start_handle;
            self->ancs_svc_end_ = svc->end_handle;
        } else if (self->setup_step_ == SetupStep::kDiscAmsSvc) {
            self->ams_svc_start_ = svc->start_handle;
            self->ams_svc_end_ = svc->end_handle;
        }
        return 0;
    }

    // Completed (BLE_HS_EDONE or not found)
    if (self->setup_step_ == SetupStep::kDiscAncsSvc) {
        self->setup_step_ = (self->ancs_svc_start_ != 0U)
                                ? SetupStep::kDiscAncsChrs
                                : SetupStep::kDiscAmsSvc;
    } else if (self->setup_step_ == SetupStep::kDiscAmsSvc) {
        self->setup_step_ = (self->ams_svc_start_ != 0U)
                                ? SetupStep::kDiscAmsChrs
                                : SetupStep::kDone;
    }
    self->RunNextSetupStep();
    return 0;
}

int DeskbotBleApple::GattDiscChrCb(uint16_t conn_handle, const struct ble_gatt_error* error,
                                   const struct ble_gatt_chr* chr, void* arg) {
    auto* self = static_cast<DeskbotBleApple*>(arg);
    if (self == nullptr || conn_handle != self->conn_handle_) return 0;

    if (error->status == 0 && chr != nullptr) {
        if (self->setup_step_ == SetupStep::kDiscAncsChrs) {
            if (ble_uuid_cmp(&chr->uuid.u, &kAncsNotifSrcUuid.u) == 0) {
                self->ancs_notif_src_val_ = chr->val_handle;
            } else if (ble_uuid_cmp(&chr->uuid.u, &kAncsCtrlPtUuid.u) == 0) {
                self->ancs_ctrl_point_val_ = chr->val_handle;
            } else if (ble_uuid_cmp(&chr->uuid.u, &kAncsDataSrcUuid.u) == 0) {
                self->ancs_data_src_val_ = chr->val_handle;
            }
        } else if (self->setup_step_ == SetupStep::kDiscAmsChrs) {
            if (ble_uuid_cmp(&chr->uuid.u, &kAmsRemoteCmdUuid.u) == 0) {
                self->ams_remote_cmd_val_ = chr->val_handle;
            } else if (ble_uuid_cmp(&chr->uuid.u, &kAmsEntityUpdUuid.u) == 0) {
                self->ams_entity_upd_val_ = chr->val_handle;
            }
        }
        return 0;
    }

    if (self->setup_step_ == SetupStep::kDiscAncsChrs) {
        self->setup_step_ = (self->ancs_notif_src_val_ != 0U)
                                ? SetupStep::kDiscAncsNotifSrcDsc
                                : SetupStep::kDiscAmsSvc;
    } else if (self->setup_step_ == SetupStep::kDiscAmsChrs) {
        self->setup_step_ = (self->ams_entity_upd_val_ != 0U)
                                ? SetupStep::kDiscAmsEntityDsc
                                : SetupStep::kDone;
    }
    self->RunNextSetupStep();
    return 0;
}

int DeskbotBleApple::GattDiscDscCb(uint16_t conn_handle, const struct ble_gatt_error* error,
                                   uint16_t chr_val_handle, const struct ble_gatt_dsc* dsc, void* arg) {
    auto* self = static_cast<DeskbotBleApple*>(arg);
    if (self == nullptr || conn_handle != self->conn_handle_) return 0;

    if (error->status == 0 && dsc != nullptr) {
        if (ble_uuid_cmp(&dsc->uuid.u, &kCccdUuid.u) == 0) {
            if (self->setup_step_ == SetupStep::kDiscAncsNotifSrcDsc &&
                chr_val_handle == self->ancs_notif_src_val_ &&
                self->ancs_notif_src_cccd_ == 0U) {
                self->ancs_notif_src_cccd_ = dsc->handle;
            } else if (self->setup_step_ == SetupStep::kDiscAncsDataSrcDsc &&
                       chr_val_handle == self->ancs_data_src_val_ &&
                       self->ancs_data_src_cccd_ == 0U) {
                self->ancs_data_src_cccd_ = dsc->handle;
            } else if (self->setup_step_ == SetupStep::kDiscAmsEntityDsc &&
                       chr_val_handle == self->ams_entity_upd_val_ &&
                       self->ams_entity_upd_cccd_ == 0U) {
                self->ams_entity_upd_cccd_ = dsc->handle;
            }
        }
        return 0;
    }

    if (self->setup_step_ == SetupStep::kDiscAncsNotifSrcDsc) {
        self->setup_step_ = (self->ancs_notif_src_cccd_ != 0U)
                                ? SetupStep::kWriteAncsNotifSrcCccd
                                : SetupStep::kDiscAncsDataSrcDsc;
    } else if (self->setup_step_ == SetupStep::kDiscAncsDataSrcDsc) {
        self->setup_step_ = (self->ancs_data_src_cccd_ != 0U)
                                ? SetupStep::kWriteAncsDataSrcCccd
                                : SetupStep::kDiscAmsSvc;
    } else if (self->setup_step_ == SetupStep::kDiscAmsEntityDsc) {
        self->setup_step_ = (self->ams_entity_upd_cccd_ != 0U)
                                ? SetupStep::kWriteAmsEntityCccd
                                : SetupStep::kDone;
    }
    self->RunNextSetupStep();
    return 0;
}

int DeskbotBleApple::GattWriteDoneCb(uint16_t conn_handle, const struct ble_gatt_error* error,
                                     struct ble_gatt_attr* attr, void* arg) {
    (void)attr;
    auto* self = static_cast<DeskbotBleApple*>(arg);
    if (self == nullptr || conn_handle != self->conn_handle_) return 0;

    const bool ok = (error->status == 0);
    switch (self->setup_step_) {
        case SetupStep::kWriteAncsNotifSrcCccd:
            if (!ok) {
                ESP_LOGW(TAG, "ANCS NotifSrc CCCD failed: status=%d", error->status);
            }
            self->setup_step_ = SetupStep::kDiscAncsDataSrcDsc;
            break;

        case SetupStep::kWriteAncsDataSrcCccd:
            if (ok && self->ancs_notif_src_cccd_ != 0U) {
                self->ancs_ready_ = true;
            } else {
                ESP_LOGW(TAG, "ANCS DataSrc CCCD status=%d", error->status);
            }
            self->setup_step_ = SetupStep::kDiscAmsSvc;
            break;

        case SetupStep::kWriteAmsEntityCccd:
            if (!ok) {
                ESP_LOGW(TAG, "AMS EntityUpd CCCD failed: status=%d", error->status);
            }
            self->setup_step_ = ok ? SetupStep::kRegAmsPlayer : SetupStep::kDone;
            break;

        case SetupStep::kRegAmsPlayer:
            if (!ok) {
                ESP_LOGW(TAG, "AMS RegPlayer failed: status=%d", error->status);
            }
            self->setup_step_ = SetupStep::kRegAmsTrack;
            break;

        case SetupStep::kRegAmsTrack:
            if (ok) {
                self->ams_ready_ = true;
            } else {
                ESP_LOGW(TAG, "AMS RegTrack failed: status=%d", error->status);
            }
            self->setup_step_ = SetupStep::kDone;
            break;

        default:
            self->setup_step_ = SetupStep::kDone;
            break;
    }

    self->RunNextSetupStep();
    return 0;
}

int DeskbotBleApple::GapEventCb(struct ble_gap_event* event, void* arg) {
    auto* self = static_cast<DeskbotBleApple*>(arg);
    if (self == nullptr || event == nullptr) return 0;

    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                self->conn_handle_ = event->connect.conn_handle;
                self->connected_ = true;
                self->encrypted_ = false;
                self->ancs_ready_ = false;
                self->ams_ready_ = false;
                ESP_LOGI(TAG, "iOS peer connected (conn_handle=%u)",
                         static_cast<unsigned>(self->conn_handle_));
                // A bonded iPhone can complete encryption before CONNECT is
                // dispatched. Verify the live link instead of re-pairing.
                ble_gap_conn_desc link{};
                if (ble_gap_conn_find(self->conn_handle_, &link) == 0 && link.sec_state.encrypted) {
                    self->encrypted_ = true;
                    self->setup_step_ = SetupStep::kExchangeMtu;
                    self->RunNextSetupStep();
                    return 0;
                }
                const int rc = ble_gap_security_initiate(self->conn_handle_);
                if (rc != 0) {
                    ESP_LOGW(TAG, "ble_gap_security_initiate rc=%d", rc);
                }
            } else {
                self->ResetConnectionState();
                self->StartAdvertisingIfEnabled();
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG, "iOS peer disconnected (reason=%d)", event->disconnect.reason);
            if (self->media_state_.active && self->media_cb_) {
                self->media_state_.active = false;
                self->media_state_.playing = false;
                self->media_cb_(self->media_state_);
            }
            self->ResetConnectionState();
            self->StartAdvertisingIfEnabled();
            return 0;

        case BLE_GAP_EVENT_ADV_COMPLETE:
            self->StartAdvertisingIfEnabled();
            return 0;

        case BLE_GAP_EVENT_MTU:
            self->mtu_size_ = event->mtu.value;
            return 0;

        case BLE_GAP_EVENT_ENC_CHANGE:
            if (!self->connected_ || event->enc_change.conn_handle != self->conn_handle_) return 0;
            if (event->enc_change.status == 0) {
                if (self->encrypted_) return 0;
                self->encrypted_ = true;
                self->setup_step_ = SetupStep::kExchangeMtu;
                self->RunNextSetupStep();
            } else {
                ESP_LOGW(TAG, "Encryption failed: status=%d", event->enc_change.status);
            }
            return 0;

        case BLE_GAP_EVENT_REPEAT_PAIRING: {
            struct ble_gap_conn_desc desc{};
            if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
                ble_store_util_delete_peer(&desc.peer_id_addr);
            }
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }

        case BLE_GAP_EVENT_NOTIFY_RX: {
            if (event->notify_rx.conn_handle != self->conn_handle_ ||
                event->notify_rx.om == nullptr) {
                return 0;
            }
            const uint16_t handle = event->notify_rx.attr_handle;
            const uint16_t total_len = OS_MBUF_PKTLEN(event->notify_rx.om);
            if (total_len == 0U) {
                return 0;
            }
            uint8_t flat[256]{};
            const uint16_t copy_len = std::min<uint16_t>(total_len, sizeof(flat));
            if (os_mbuf_copydata(event->notify_rx.om, 0, copy_len, flat) != 0) {
                return 0;
            }

            if (handle == self->ancs_notif_src_val_) {
                self->HandleAncsNotificationSource(flat, copy_len);
            } else if (handle == self->ancs_data_src_val_) {
                self->HandleAncsDataSourceChunk(flat, copy_len);
            } else if (handle == self->ams_entity_upd_val_) {
                self->HandleAmsEntityUpdate(flat, copy_len);
            }
            return 0;
        }

        default:
            return 0;
    }
}
#endif

} // namespace deskbot_fw
