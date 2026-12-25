#pragma once

#include "deskbot_notify_svg.h"
#include "deskbot_ota_ui.h"
#include "deskbot_lyrics.h"

#include <cstdint>
#include <functional>
#include <lvgl.h>

namespace deskbot_fw {

struct PhoneNotificationMsg {
    NotifySvgId app_icon = NotifySvgId::kGeneric;
    char        sender[48]{};
    char        body[160]{};
    uint32_t    duration_ms = 6000U;
    bool        chime = true;
};

struct PhoneMediaState {
    bool        active = false;
    bool        local_sd = false;
    bool        timed_stream = false;
    bool        fresh_position = true;
    bool        ams = false;
    float       rate = 1.0f;
    bool        playing = false;
    char        source[24]{};
    char        title[80]{};
    char        artist[64]{};
    char        album[96]{};
    uint32_t    duration_ms = 0U;
    uint32_t    position_ms = 0U;
    uint32_t    accent_rgb = 0x1DB954U;
};

enum class IslandAlertKind : uint8_t {
    kNone = 0,
    kAlarm,
    kReminder,
    kSchedule,
    kTimer,
    kRelax,
};

struct IslandAlertState {
    bool            active = false;
    bool            persistent = false;
    bool            ringing = false;
    IslandAlertKind kind = IslandAlertKind::kNone;
    char            title[48]{};
    char            detail[128]{};
    char            time_text[24]{};
    uint32_t        duration_ms = 15000U;
};

struct DynamicIslandConfig {
    uint8_t  enabled = 1U;       // 0=off, 1=on
    uint8_t  style = 0U;         // 0=white, 1=gray, 2=dark
    uint8_t  size = 1U;          // 0=compact, 1=normal, 2=large
    uint8_t  music_island = 1U;  // 0=close hides completely, 1=minimize to Dynamic Island Music
    uint16_t duration_ms = 5000U;// 3000..10000 ms auto-dismiss
};

// LVGL 9.5 overlay for 466x466 round AMOLED:
// 1. Phone Push Notification card with compiled Flash vector SVG brand icon & 4-slot static queue.
// 2. Round Now Playing screen synced with phone media session + touch transport controls.
// All public methods MUST be called under DisplayLockGuard.
class DeskbotPhoneUi {
public:
    static constexpr size_t kNotifyQueueCapacity = 4U;

    using MediaControlCallback = std::function<void(const char* action)>;
    using AlertActionCallback = std::function<void(const char* action)>;
    using PairingActionCallback = std::function<void()>;
    using NotifyStateCallback = std::function<void(bool active)>;
    using IslandStateCallback = std::function<void(uint8_t mode)>;

    DeskbotPhoneUi() = default;
    ~DeskbotPhoneUi();

    DeskbotPhoneUi(const DeskbotPhoneUi&) = delete;
    DeskbotPhoneUi& operator=(const DeskbotPhoneUi&) = delete;

    void Init(lv_obj_t* parent,
              const lv_font_t* font_title,
              const lv_font_t* font_body,
              MediaControlCallback media_cb,
              lv_obj_t* pairing_screen_root = nullptr,
              PairingActionCallback pairing_visibility_cb = nullptr);

    void SetNotifyStateCallback(NotifyStateCallback cb);
    void SetIslandStateCallback(IslandStateCallback cb);
    void ApplyIslandConfig(const DynamicIslandConfig& cfg);
    void SetVoiceMicActive(bool active);
    void SetOtaProgress(OtaUiPhase phase, uint8_t progress);
    void SetActivationCode(uint32_t encoded_code);
    const DynamicIslandConfig& GetIslandConfig() const { return island_cfg_; }
    static DynamicIslandConfig SanitizeIslandConfig(DynamicIslandConfig cfg);
    static DynamicIslandConfig LoadIslandConfigNvs();
    static bool SaveIslandConfigNvs(const DynamicIslandConfig& cfg);

    void EnqueueNotification(const PhoneNotificationMsg& msg);
    void DismissNotification();

    void SetDrawerCallback(std::function<void()> cb) { drawer_cb_ = std::move(cb); }
    void UpdateMedia(const PhoneMediaState& state);
    void ConfigureLyrics(const lv_font_t* font, bool enabled, std::function<void(bool)> changed);
    void SetLyricsEnabled(bool enabled);
    bool LyricsEnabled() const { return lyrics_enabled_; }
    const PhoneMediaState& CurrentTrack() const { return media_state_; }
    uint32_t Generation() const { return generation_; }
    bool HasLyrics() const { return lyrics_ != nullptr; }
    bool HasCover() const { return pixels_ != nullptr; }
    void ReplaceLyrics(Lyrics* data);
    void ReplaceCover(uint16_t* data);
    void MinimizeMediaToIsland();
    void ExpandMediaFromIsland();
    void HideMedia();
    bool IsLocalMedia() const { return media_state_.active && media_state_.local_sd; }

    // Alert Dynamic Island (alarm / reminder / schedule / timer / relax) + tap-to-open detail card
    void SetAlertActionCallback(AlertActionCallback cb) { alert_cb_ = std::move(cb); }
    void ShowAlertIsland(const IslandAlertState& state);
    void UpdateAlertTimeText(const char* time_text, const char* pill_text = nullptr);
    void ExpandAlertDetail();
    void MinimizeAlertDetail();
    void ClearAlertIsland();
    bool IsAlertVisible() const { return alert_visible_; }
    bool IsAlertDetailVisible() const { return alert_detail_visible_; }

    // App Nemo QR + 6-char pairing overlay (466x466 round screen)
    void ShowPairingLoading(const char* device_id,
                            PairingActionCallback refresh_cb = nullptr,
                            PairingActionCallback close_cb = nullptr);
    void ShowPairingCode(const char* code,
                         const char* device_id,
                         PairingActionCallback refresh_cb = nullptr,
                         PairingActionCallback close_cb = nullptr);
    void ShowPairingError(const char* err_msg);
    void HidePairing();

    void Tick(uint32_t now_ms);

    bool IsNotificationVisible() const;
    bool IsMediaVisible() const;
    bool IsPairingVisible() const;

private:
    void ShowNotificationSlot(const PhoneNotificationMsg& msg, uint32_t now_ms, bool from_queue);
    void StartDynamicIslandExpand(bool pulse_only);
    void StartDynamicIslandCollapse();
    void StartMusicIslandExpand();
    void StartMusicIslandCollapse(bool immediate = false);
    void ApplyIslandThemeAndGeometry();
    void LayoutNotifyBodyLabel();
    void SyncIslandVisibility();
    void RefreshMicIndicator();
    void RefreshMediaProgressUi(uint32_t now_ms);
    void RefreshPairingModeUi();
    void ResetPairingTimeoutTimer();
    static void FormatMmSs(uint32_t ms, char* out, size_t out_sz);
    static NotifySvgId MediaSourceIconFromName(const char* source);

    static void NotifyBadgeDrawCb(lv_event_t* e);
    static void NotifyCardClickCb(lv_event_t* e);
    static void MusicIslandClickCb(lv_event_t* e);
    static void MusicIslandBadgeDrawCb(lv_event_t* e);
    static void MusicIslandEqDrawCb(lv_event_t* e);
    static void MusicIslandCollapseDoneCb(lv_anim_t* a);
    static void NotifyPillAnimWidthCb(void* var, int32_t v);
    static void NotifyPillAnimHeightCb(void* var, int32_t v);
    static void NotifyPillAnimRadiusCb(void* var, int32_t v);
    static void NotifyPillAnimOpaCb(void* var, int32_t v);
    static void NotifyCollapseDoneCb(lv_anim_t* a);
    static void MediaRootTouchCb(lv_event_t* e);
    static void MediaAppBadgeDrawCb(lv_event_t* e);
    static void MediaBtnDrawCb(lv_event_t* e);
    static void MediaActionClickCb(lv_event_t* e);
    static void MediaCloseClickCb(lv_event_t* e);
    static void MediaStopClickCb(lv_event_t* e);
    static void AlertPillClickCb(lv_event_t* e);
    static void AlertBadgeDrawCb(lv_event_t* e);
    static void AlertDetailCloseClickCb(lv_event_t* e);
    static void AlertDismissClickCb(lv_event_t* e);
    static void AlertSnoozeClickCb(lv_event_t* e);
    static uint32_t AlertAccentColor(IslandAlertKind kind);
    static const char* AlertCategoryLabel(IslandAlertKind kind);
    void RefreshAlertDetailUi();
    static void PairToggleModeClickCb(lv_event_t* e);
    static void PairRefreshClickCb(lv_event_t* e);
    static void PairCloseClickCb(lv_event_t* e);
    static void PairQrDrawCb(lv_event_t* e);
    static void PairTimeoutTimerCb(lv_timer_t* timer);

    MediaControlCallback media_cb_{};
    AlertActionCallback alert_cb_{};
    NotifyStateCallback notify_state_cb_{};
    IslandStateCallback island_state_cb_{};
    DynamicIslandConfig island_cfg_{};

    // Progress pill has priority over notification/music pills during OTA.
    lv_obj_t* ota_card_ = nullptr;
    lv_obj_t* ota_label_ = nullptr;
    lv_obj_t* ota_bar_ = nullptr;
    uint32_t ota_status_ = 0;
    uint32_t ota_hide_at_ = 0;
    bool ota_visible_ = false;

    lv_obj_t* activation_card_ = nullptr;
    lv_obj_t* activation_code_label_ = nullptr;
    uint32_t activation_code_ = 0;
    bool activation_visible_ = false;

    // Independent privacy indicator, visible while voice chat processes microphone audio.
    lv_obj_t* voice_mic_dot_ = nullptr;
    bool voice_mic_active_ = false;
    int32_t mic_dot_x_ = 0;
    int32_t mic_dot_y_ = 0;

    // Notification overlay objects (Apple Dynamic Island)
    lv_obj_t* notify_card_ = nullptr;
    lv_obj_t* notify_content_ = nullptr;
    lv_obj_t* notify_badge_ = nullptr;
    lv_obj_t* notify_body_lbl_ = nullptr;
    NotifySvgId active_notify_icon_ = NotifySvgId::kGeneric;
    bool notify_visible_ = false;
    bool notify_animating_out_ = false;
    uint32_t notify_hide_at_ms_ = 0U;

    // Minimized Music Dynamic Island pill
    lv_obj_t* music_island_ = nullptr;
    lv_obj_t* music_island_content_ = nullptr;
    lv_obj_t* music_island_badge_ = nullptr;
    lv_obj_t* music_island_title_ = nullptr;
    lv_obj_t* music_island_eq_ = nullptr;
    bool music_island_visible_ = false;
    bool music_island_animating_out_ = false;
    uint32_t music_eq_last_refresh_ms_ = 0U;
    float music_eq_phase_ = 0.0f;

    PhoneNotificationMsg notify_queue_[kNotifyQueueCapacity]{};
    size_t queue_head_ = 0U;
    size_t queue_count_ = 0U;

    void LayoutPlayer();
    void RenderLyrics(uint32_t pos, bool stale);
    void ResetSong();
    lv_obj_t* lyric_toggle_ = nullptr;
    lv_obj_t* media_stop_btn_ = nullptr;
    lv_obj_t* current_line_ = nullptr;
    lv_obj_t* next_line_ = nullptr;
    lv_obj_t* remaining_ = nullptr;
    lv_obj_t* grip_ = nullptr;
    lv_obj_t* cover_ = nullptr;
    struct Backdrop {
        lv_image_dsc_t image{};
        uint16_t strip[233*233];
    };
    void ReleaseBackdrop();
    void RebuildBackdrop();
    Backdrop* backdrop_ = nullptr;
    uint32_t media_bg_top_ = 0x47494DU;
    uint32_t media_bg_bottom_ = 0x111215U;
    lv_obj_t* wash_ = nullptr;
    lv_image_dsc_t artwork_{};
    uint16_t* pixels_ = nullptr;
    Lyrics* lyrics_ = nullptr;
    const lv_font_t* lyric_font_ = nullptr;
    const lv_font_t* title_font_ = nullptr;
    std::function<void(bool)> lyrics_changed_;
    bool lyrics_enabled_ = false, stale_ = false;
    uint32_t generation_ = 0;
    int cue_ = -2;
    uint32_t redraw_at_ = 0, last_pos_ = 0;
    uint32_t Position(uint32_t now) const;
    // Now Playing circular screen objects
    lv_obj_t* media_root_ = nullptr;
    lv_obj_t* media_arc_ = nullptr;
    lv_obj_t* media_app_badge_ = nullptr;
    lv_obj_t* media_title_lbl_ = nullptr;
    lv_obj_t* media_artist_lbl_ = nullptr;
    lv_obj_t* media_time_lbl_ = nullptr;
    lv_obj_t* media_close_btn_ = nullptr;
    lv_obj_t* media_prev_btn_ = nullptr;
    lv_obj_t* media_play_btn_ = nullptr;
    lv_obj_t* media_next_btn_ = nullptr;
    NotifySvgId media_source_icon_ = NotifySvgId::kMusic;
    PhoneMediaState media_state_{};
    bool media_fullscreen_ = false;
    std::function<void()> drawer_cb_;
    bool media_swipe_tracking_ = false;
    bool media_swipe_triggered_ = false;
    int32_t media_swipe_start_x_ = 0;
    int32_t media_swipe_start_y_ = 0;
    uint32_t media_updated_tick_ms_ = 0U;
    uint32_t media_last_ui_refresh_ms_ = 0U;
    lv_obj_t* media_eq_ = nullptr;

    // Alert Dynamic Island pill + 466x466 round detail overlay
    lv_obj_t* alert_pill_ = nullptr;
    lv_obj_t* alert_pill_badge_ = nullptr;
    lv_obj_t* alert_pill_lbl_ = nullptr;
    lv_obj_t* alert_detail_root_ = nullptr;
    lv_obj_t* alert_detail_badge_ = nullptr;
    lv_obj_t* alert_detail_cat_lbl_ = nullptr;
    lv_obj_t* alert_detail_time_lbl_ = nullptr;
    lv_obj_t* alert_detail_title_lbl_ = nullptr;
    lv_obj_t* alert_detail_body_lbl_ = nullptr;
    lv_obj_t* alert_dismiss_btn_ = nullptr;
    lv_obj_t* alert_dismiss_lbl_ = nullptr;
    lv_obj_t* alert_snooze_btn_ = nullptr;
    IslandAlertState alert_state_{};
    bool alert_visible_ = false;
    bool alert_detail_visible_ = false;
    uint32_t alert_hide_at_ms_ = 0U;

    // App Nemo QR / 6-char pairing overlay objects
    lv_obj_t* pair_root_ = nullptr;
    lv_obj_t* pair_dev_lbl_ = nullptr;
    lv_obj_t* pair_qr_box_ = nullptr;
    lv_obj_t* pair_qr_ = nullptr;
    lv_obj_t* pair_qr_code_lbl_ = nullptr;
    lv_obj_t* pair_qr_hint_lbl_ = nullptr;
    lv_obj_t* pair_big_box_ = nullptr;
    lv_obj_t* pair_big_code_lbl_ = nullptr;
    lv_obj_t* pair_big_hint_lbl_ = nullptr;
    lv_obj_t* pair_status_lbl_ = nullptr;
    lv_obj_t* pair_mode_btn_ = nullptr;
    lv_obj_t* pair_mode_lbl_ = nullptr;
    lv_obj_t* pair_refresh_btn_ = nullptr;
    lv_timer_t* pair_timeout_timer_ = nullptr;
    PairingActionCallback pair_refresh_cb_{};
    PairingActionCallback pair_close_cb_{};
    PairingActionCallback pair_visibility_cb_{};
    bool pair_visible_ = false;
    bool pair_loading_ = false;
    bool pair_has_error_ = false;
    bool pair_qr_mode_ = true;
    char pair_code_[12]{};
    char pair_device_id_[28]{};
    uint8_t pair_qr_buf_[256]{};
    uint8_t pair_qr_tmp_[256]{};
    int pair_qr_size_ = 0;
};

} // namespace deskbot_fw
