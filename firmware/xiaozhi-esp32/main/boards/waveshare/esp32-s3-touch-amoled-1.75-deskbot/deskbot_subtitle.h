#pragma once

#include "deskbot_eyes_types.h"
#include "deskbot_sd_storage.h"

#include <cstdint>
#include <lvgl.h>
#include <string>

namespace deskbot_fw {

enum class SubtitleDisplayMode : uint8_t {
    kWrap = 0,
    kScrollCircular = 1,
    kScroll = 2,
    kDot = 3,
    kTypewriter = 4,
};

struct SubtitleConfigNvs {
    uint32_t magic = 0x44425355U; // "DBSU"
    uint16_t version = 2U;
    uint8_t  enabled = 1U;
    uint8_t  translate_to_vi = 0U;
    uint8_t  font_size = 20U;      // 16, 20, 24, 30
    uint8_t  bg_opacity = 170U;    // 0..255
    uint16_t auto_hide_ms = 3000U; // ms after speech ends
    uint32_t text_color_rgb = 0xFFFFFFU;
    char     font_family[32] = "flash"; // "flash", "noto_sans", "be_vietnam", "nunito", or "*.bin"
    uint8_t  display_mode = 0U;    // 0=wrap, 1=scroll_circular, 2=scroll, 3=dot, 4=typewriter
    uint8_t  scroll_speed = 40U;   // 15..120 px/s (marquee) or reveal pace (typewriter)
    uint8_t  reserved[2] = {0U, 0U};
    uint32_t crc32 = 0U;
};

SubtitleConfigNvs MakeDefaultSubtitleConfig();
void FinalizeSubtitleConfig(SubtitleConfigNvs& cfg);
bool ValidateSubtitleConfig(const SubtitleConfigNvs& cfg);
SubtitleConfigNvs LoadSubtitleConfigFromNvs();
bool SaveSubtitleConfigToNvs(SubtitleConfigNvs cfg);

// Bottom-screen LVGL 9.5 subtitle overlay for 466x466 round AMOLED.
// All LVGL methods must be called under DisplayLockGuard.
class DeskbotSubtitleOverlay {
public:
    static constexpr size_t   kMaxFontBytes = 512U * 1024U;
    static constexpr int32_t  kPillWidthPx = 286;
    static constexpr int32_t  kPillPadHorizPx = 10;
    static constexpr int32_t  kPillPadVertPx = 6;
    static constexpr int32_t  kPillMaxHeightPx = 152;
    static constexpr int32_t  kPillBottomOffsetPx = -32;
    static constexpr int32_t  kMaxWrapLines = 3;

    DeskbotSubtitleOverlay() = default;
    ~DeskbotSubtitleOverlay();

    DeskbotSubtitleOverlay(const DeskbotSubtitleOverlay&) = delete;
    DeskbotSubtitleOverlay& operator=(const DeskbotSubtitleOverlay&) = delete;

    void Init(lv_obj_t* parent, DeskbotSdStorage* sd, const lv_font_t* fallback_font);
    void SetFallbackFont(const lv_font_t* fallback_font);

    bool ApplyConfig(const SubtitleConfigNvs& cfg, bool persist_nvs = true);
    bool ResetConfig(bool persist_nvs = true);
    const SubtitleConfigNvs& GetConfig() const { return cfg_; }

    void ShowText(const char* text, uint32_t now_ms, uint32_t hold_ms = 0U);
    void MarkSpeechEnded(uint32_t now_ms);
    void Hide();
    void Tick(uint32_t now_ms, deskbot::DeviceUiState ui_state);

    bool IsSdFontActive() const { return active_font_ != nullptr && active_font_from_sd_; }
    std::string BuildConfigJson(const std::string& sd_fonts_json) const;

    static bool IsLikelyVietnameseUtf8(const char* text);
    static uint8_t SanitizeFontSize(uint8_t size);
    static void SanitizeFontFamily(const char* in, char* out, size_t out_sz);
    static uint8_t SanitizeDisplayMode(uint8_t mode);
    static uint8_t ParseDisplayMode(const char* name);
    static const char* DisplayModeToName(uint8_t mode);
    static uint8_t SanitizeScrollSpeed(uint8_t speed);

private:
    void ApplyVisualStyle();
    void ApplyDisplayModeToLabel();
    void SyncViewportScroll(bool follow_bottom);
    void RenderLabelText(const char* text, uint32_t now_ms);
    void ReloadFont();
    void FreeLoadedFont();
    bool CreateValidatedCbinFontFromBuffer(uint8_t* buf, size_t sz, const char* label,
                                           lv_font_t*& out_font) const;
    bool TryLoadSdCbinFont(const char* rel_path, lv_font_t*& out_font, uint8_t*& out_buf) const;
    bool TryLoadFlashAssetCbinFont(const char* asset_name, lv_font_t*& out_font, uint8_t*& out_buf) const;

    DeskbotSdStorage* sd_ = nullptr;
    const lv_font_t*  fallback_font_ = nullptr;
    lv_obj_t*         container_ = nullptr;
    lv_obj_t*         viewport_ = nullptr;
    lv_obj_t*         label_ = nullptr;
    int32_t           active_line_h_ = 28;
    int32_t           active_viewport_max_h_ = 88;

    lv_font_t*        active_font_ = nullptr;
    uint8_t*          active_font_buf_ = nullptr;
    bool              active_font_from_sd_ = false;
    bool              assets_ready_ = false;
    char              loaded_font_key_[48]{};

    SubtitleConfigNvs cfg_{};
    bool              visible_ = false;
    bool              waiting_speech_end_ = false;
    bool              has_hide_deadline_ = false;
    uint32_t          hide_deadline_ms_ = 0U;
    deskbot::DeviceUiState last_ui_state_ = deskbot::DeviceUiState::kIdle;
    std::string       full_text_;
    size_t            reveal_bytes_ = 0U;
    uint32_t          last_reveal_ms_ = 0U;
};

} // namespace deskbot_fw
