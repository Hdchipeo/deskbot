#pragma once

#include "deskbot_phone_ui.h"

#include <sdkconfig.h>
#include <cstdint>
#include <functional>

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
struct ble_gap_event;
struct ble_gatt_error;
struct ble_gatt_svc;
struct ble_gatt_chr;
struct ble_gatt_dsc;
struct ble_gatt_attr;
#endif

namespace deskbot_fw {

struct BleAppleStatus {
    bool enabled = true;
    bool connected = false;
    bool encrypted = false;
    bool ancs_ready = false;
    bool ams_ready = false;
    bool hide_otp = true;
    char adv_name[24]{};
};

// NimBLE Peripheral + GATT Client for Apple iOS parity (Phase 4):
// - BLE ANCS (Apple Notification Center Service): pushes iOS notifications onto Deskbot AMOLED UI
// - BLE AMS (Apple Media Service): syncs Now Playing metadata & sends touch transport commands
class DeskbotBleApple {
public:
    using NotifyCallback = std::function<void(const PhoneNotificationMsg&)>;
    using MediaCallback = std::function<void(const PhoneMediaState&)>;

    DeskbotBleApple() = default;
    ~DeskbotBleApple() = default;

    DeskbotBleApple(const DeskbotBleApple&) = delete;
    DeskbotBleApple& operator=(const DeskbotBleApple&) = delete;

    void Init(NotifyCallback notify_cb, MediaCallback media_cb, const char* adv_name = "Deskbot-Nemo");

    bool SetEnabled(bool enabled);
    bool SetHideOtp(bool hide_otp);
    bool ClearBonds();
    bool SendMediaCommand(const char* action);

    BleAppleStatus GetStatus() const;

    static NotifySvgId MapIosBundleIdToNotifySvg(const char* bundle_id, uint8_t ancs_category_id);

private:
    enum class SetupStep : uint8_t {
        kIdle = 0,
        kExchangeMtu,
        kDiscAncsSvc,
        kDiscAncsChrs,
        kDiscAncsNotifSrcDsc,
        kWriteAncsNotifSrcCccd,
        kDiscAncsDataSrcDsc,
        kWriteAncsDataSrcCccd,
        kDiscAmsSvc,
        kDiscAmsChrs,
        kDiscAmsEntityDsc,
        kWriteAmsEntityCccd,
        kRegAmsPlayer,
        kRegAmsTrack,
        kDone,
    };

    void LoadConfigFromNvs();
    bool SaveConfigToNvs() const;

    void StartAdvertisingIfEnabled();
    void StopAdvertisingAndDisconnect();
    void ResetConnectionState();

    void RunNextSetupStep();
    void HandleAncsNotificationSource(const uint8_t* data, uint16_t len);
    void HandleAncsDataSourceChunk(const uint8_t* data, uint16_t len);
    void FlushAncsDataBuffer();
    void HandleAmsEntityUpdate(const uint8_t* data, uint16_t len);
    void RequestAncsAttributes(const uint8_t uid[4]);
    void UpdateAccentForSource(const char* src);
    static bool ContainsOtpKeyword(const char* text);

    static DeskbotBleApple* s_instance_;

    NotifyCallback notify_cb_{};
    MediaCallback media_cb_{};

    bool initialized_ = false;
    bool nimble_started_ = false;
    bool enabled_ = true;
    bool hide_otp_ = true;
    char adv_name_[24]{"Deskbot-Nemo"};

    uint8_t own_addr_type_ = 0U;
    uint16_t conn_handle_ = 0xFFFFU;
    uint16_t mtu_size_ = 23U;
    bool connected_ = false;
    bool encrypted_ = false;
    bool ancs_ready_ = false;
    bool ams_ready_ = false;

    SetupStep setup_step_ = SetupStep::kIdle;

    // ANCS discovered handles
    uint16_t ancs_svc_start_ = 0U;
    uint16_t ancs_svc_end_ = 0U;
    uint16_t ancs_notif_src_val_ = 0U;
    uint16_t ancs_notif_src_cccd_ = 0U;
    uint16_t ancs_ctrl_point_val_ = 0U;
    uint16_t ancs_data_src_val_ = 0U;
    uint16_t ancs_data_src_cccd_ = 0U;

    // AMS discovered handles
    uint16_t ams_svc_start_ = 0U;
    uint16_t ams_svc_end_ = 0U;
    uint16_t ams_remote_cmd_val_ = 0U;
    uint16_t ams_entity_upd_val_ = 0U;
    uint16_t ams_entity_upd_cccd_ = 0U;

    // Static reassembly & formatting scratch buffers (zero heap allocation in hot path)
    uint8_t ancs_data_buf_[512]{};
    uint16_t ancs_data_len_ = 0U;
    void* ancs_flush_timer_ = nullptr; // esp_timer_handle_t
    uint8_t last_category_id_ = 0U;
    uint8_t last_notif_uid_[4]{};

    PhoneMediaState media_state_{};

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED
public:
    static void OnNimbleReset(int reason);
    static void OnNimbleSync();
    static void HostTask(void* param);
    static int GapEventCb(::ble_gap_event* event, void* arg);
    static int GattMtuCb(uint16_t conn_handle, const ::ble_gatt_error* error,
                         uint16_t mtu, void* arg);
    static int GattDiscSvcCb(uint16_t conn_handle, const ::ble_gatt_error* error,
                             const ::ble_gatt_svc* svc, void* arg);
    static int GattDiscChrCb(uint16_t conn_handle, const ::ble_gatt_error* error,
                             const ::ble_gatt_chr* chr, void* arg);
    static int GattDiscDscCb(uint16_t conn_handle, const ::ble_gatt_error* error,
                             uint16_t chr_val_handle, const ::ble_gatt_dsc* dsc, void* arg);
    static int GattWriteDoneCb(uint16_t conn_handle, const ::ble_gatt_error* error,
                               ::ble_gatt_attr* attr, void* arg);
#endif
};

} // namespace deskbot_fw
