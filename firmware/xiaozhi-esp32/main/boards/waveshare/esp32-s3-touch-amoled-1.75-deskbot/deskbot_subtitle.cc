#include "deskbot_nvs.h"
#include "deskbot_subtitle.h"

#include "assets.h"
#include <cbin_font.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_rom_crc.h>
#include <nvs.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotSubtitle";
constexpr const char* kNvsNs = "deskbot_sub";
constexpr const char* kNvsKeyV1 = "cfg_v1";
constexpr const char* kNvsKeyV2 = "cfg_v2";

struct SubtitleConfigNvsV1 {
    uint32_t magic;
    uint16_t version;
    uint8_t  enabled;
    uint8_t  translate_to_vi;
    uint8_t  font_size;
    uint8_t  bg_opacity;
    uint16_t auto_hide_ms;
    uint32_t text_color_rgb;
    char     font_family[32];
    uint32_t crc32;
};

template <typename T>
uint32_t ComputeCfgCrc(const T& cfg) {
    return esp_rom_crc32_le(0U, reinterpret_cast<const uint8_t*>(&cfg),
                            offsetof(T, crc32));
}

size_t NextUtf8End(const std::string& s, size_t pos) {
    if (pos >= s.size()) {
        return s.size();
    }
    const uint8_t c = static_cast<uint8_t>(s[pos]);
    size_t len = 1U;
    if ((c & 0xE0U) == 0xC0U) {
        len = 2U;
    } else if ((c & 0xF0U) == 0xE0U) {
        len = 3U;
    } else if ((c & 0xF8U) == 0xF0U) {
        len = 4U;
    }
    return std::min(s.size(), pos + len);
}

std::string NormalizeSubtitleText(const char* text, SubtitleDisplayMode mode) {
    if (text == nullptr) {
        return {};
    }
    const bool single_line = (mode == SubtitleDisplayMode::kScrollCircular ||
                              mode == SubtitleDisplayMode::kScroll ||
                              mode == SubtitleDisplayMode::kDot);
    if (!single_line) {
        return std::string(text);
    }
    std::string out;
    out.reserve(std::strlen(text));
    bool prev_space = false;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p != '\0'; ++p) {
        if (*p == '\r' || *p == '\n') {
            if (!prev_space && !out.empty()) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(static_cast<char>(*p));
            prev_space = (*p == ' ' || *p == '\t');
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

bool EndsWithBinCI(const char* s) {
    if (s == nullptr) {
        return false;
    }
    const size_t n = std::strlen(s);
    if (n < 5U) {
        return false;
    }
    const char* ext = s + (n - 4U);
    return (std::tolower(static_cast<unsigned char>(ext[0])) == '.' &&
            std::tolower(static_cast<unsigned char>(ext[1])) == 'b' &&
            std::tolower(static_cast<unsigned char>(ext[2])) == 'i' &&
            std::tolower(static_cast<unsigned char>(ext[3])) == 'n');
}

uint32_t DecodeUtf8(const unsigned char*& p) {
    const uint8_t c0 = p[0];
    if (c0 < 0x80U) {
        p += 1;
        return c0;
    }
    if ((c0 & 0xE0U) == 0xC0U && (p[1] & 0xC0U) == 0x80U) {
        const uint32_t cp = (static_cast<uint32_t>(c0 & 0x1FU) << 6) |
                            static_cast<uint32_t>(p[1] & 0x3FU);
        p += 2;
        return cp;
    }
    if ((c0 & 0xF0U) == 0xE0U && (p[1] & 0xC0U) == 0x80U && (p[2] & 0xC0U) == 0x80U) {
        const uint32_t cp = (static_cast<uint32_t>(c0 & 0x0FU) << 12) |
                            (static_cast<uint32_t>(p[1] & 0x3FU) << 6) |
                            static_cast<uint32_t>(p[2] & 0x3FU);
        p += 3;
        return cp;
    }
    if ((c0 & 0xF8U) == 0xF0U && (p[1] & 0xC0U) == 0x80U &&
        (p[2] & 0xC0U) == 0x80U && (p[3] & 0xC0U) == 0x80U) {
        const uint32_t cp = (static_cast<uint32_t>(c0 & 0x07U) << 18) |
                            (static_cast<uint32_t>(p[1] & 0x3FU) << 12) |
                            (static_cast<uint32_t>(p[2] & 0x3FU) << 6) |
                            static_cast<uint32_t>(p[3] & 0x3FU);
        p += 4;
        return cp;
    }
    p += 1;
    return 0xFFFDUL;
}

bool IsVietnameseUniqueCodepoint(uint32_t cp) {
    // Ă ă (0102-0103), Đ đ (0110-0111), Ĩ ĩ (0128-0129), Ơ ơ (01A0-01A1),
    // Ư ư (01AF-01B0), Ạ-ỹ (1EA0-1EF9)
    return (cp >= 0x0102U && cp <= 0x0103U) ||
           (cp >= 0x0110U && cp <= 0x0111U) ||
           (cp >= 0x0128U && cp <= 0x0129U) ||
           (cp >= 0x01A0U && cp <= 0x01A1U) ||
           (cp >= 0x01AFU && cp <= 0x01B0U) ||
           (cp >= 0x1EA0U && cp <= 0x1EF9U);
}

bool IsNonLatinScriptCodepoint(uint32_t cp) {
    return (cp >= 0x0400U && cp <= 0x04FFU) || // Cyrillic
           (cp >= 0x0600U && cp <= 0x06FFU) || // Arabic
           (cp >= 0x0E00U && cp <= 0x0E7FU) || // Thai
           (cp >= 0x3040U && cp <= 0x30FFU) || // Hiragana / Katakana
           (cp >= 0x3400U && cp <= 0x4DBFU) || // CJK Ext A
           (cp >= 0x4E00U && cp <= 0x9FFFU) || // CJK Unified Ideographs
           (cp >= 0xAC00U && cp <= 0xD7AFU);   // Hangul
}

} // namespace

SubtitleConfigNvs MakeDefaultSubtitleConfig() {
    SubtitleConfigNvs cfg{};
    cfg.magic = 0x44425355U;
    cfg.version = 2U;
    cfg.enabled = 1U;
    cfg.translate_to_vi = 0U;
    cfg.font_size = 20U;
    cfg.bg_opacity = 170U;
    cfg.auto_hide_ms = 3000U;
    cfg.text_color_rgb = 0xFFFFFFU;
    std::snprintf(cfg.font_family, sizeof(cfg.font_family), "%s", "flash");
    cfg.display_mode = 0U;
    cfg.scroll_speed = 40U;
    cfg.reserved[0] = 0U;
    cfg.reserved[1] = 0U;
    FinalizeSubtitleConfig(cfg);
    return cfg;
}

void FinalizeSubtitleConfig(SubtitleConfigNvs& cfg) {
    cfg.magic = 0x44425355U;
    cfg.version = 2U;
    cfg.enabled = cfg.enabled ? 1U : 0U;
    cfg.translate_to_vi = cfg.translate_to_vi ? 1U : 0U;
    cfg.font_size = DeskbotSubtitleOverlay::SanitizeFontSize(cfg.font_size);
    cfg.auto_hide_ms = static_cast<uint16_t>(std::clamp<int>(cfg.auto_hide_ms, 500, 15000));
    cfg.text_color_rgb &= 0x00FFFFFFU;
    char clean_fam[32]{};
    DeskbotSubtitleOverlay::SanitizeFontFamily(cfg.font_family, clean_fam, sizeof(clean_fam));
    std::snprintf(cfg.font_family, sizeof(cfg.font_family), "%s", clean_fam);
    cfg.display_mode = DeskbotSubtitleOverlay::SanitizeDisplayMode(cfg.display_mode);
    cfg.scroll_speed = DeskbotSubtitleOverlay::SanitizeScrollSpeed(cfg.scroll_speed);
    cfg.reserved[0] = 0U;
    cfg.reserved[1] = 0U;
    cfg.crc32 = ComputeCfgCrc(cfg);
}

bool ValidateSubtitleConfig(const SubtitleConfigNvs& cfg) {
    if (cfg.magic != 0x44425355U || cfg.version != 2U) {
        return false;
    }
    return cfg.crc32 == ComputeCfgCrc(cfg);
}

SubtitleConfigNvs LoadSubtitleConfigFromNvs() {
    SubtitleConfigNvs cfg{};
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) == ESP_OK) {
        size_t sz = sizeof(cfg);
        const esp_err_t err2 = nvs_get_blob(handle, kNvsKeyV2, &cfg, &sz);
        if (err2 == ESP_OK && sz == sizeof(cfg) && ValidateSubtitleConfig(cfg)) {
            nvs_close(handle);
            FinalizeSubtitleConfig(cfg);
            return cfg;
        }
        SubtitleConfigNvsV1 v1{};
        size_t sz1 = sizeof(v1);
        const esp_err_t err1 = nvs_get_blob(handle, kNvsKeyV1, &v1, &sz1);
        nvs_close(handle);
        if (err1 == ESP_OK && sz1 == sizeof(v1) &&
            v1.magic == 0x44425355U && v1.version == 1U &&
            v1.crc32 == ComputeCfgCrc(v1)) {
            cfg = MakeDefaultSubtitleConfig();
            cfg.enabled = v1.enabled;
            cfg.translate_to_vi = v1.translate_to_vi;
            cfg.font_size = v1.font_size;
            cfg.bg_opacity = v1.bg_opacity;
            cfg.auto_hide_ms = v1.auto_hide_ms;
            cfg.text_color_rgb = v1.text_color_rgb;
            std::snprintf(cfg.font_family, sizeof(cfg.font_family), "%s", v1.font_family);
            FinalizeSubtitleConfig(cfg);
            SaveSubtitleConfigToNvs(cfg);
            ESP_LOGI(kTag, "Migrated subtitle NVS config v1 -> v2");
            return cfg;
        }
    }
    return MakeDefaultSubtitleConfig();
}

bool SaveSubtitleConfigToNvs(SubtitleConfigNvs cfg) {
    FinalizeSubtitleConfig(cfg);
    return SaveVerifiedNvsBlob(kNvsNs, kNvsKeyV2, cfg);
}

DeskbotSubtitleOverlay::~DeskbotSubtitleOverlay() {
    FreeLoadedFont();
}

uint8_t DeskbotSubtitleOverlay::SanitizeFontSize(uint8_t size) {
    if (size <= 17U) return 16U;
    if (size <= 22U) return 20U;
    if (size <= 27U) return 24U;
    return 30U;
}

uint8_t DeskbotSubtitleOverlay::SanitizeDisplayMode(uint8_t mode) {
    return (mode <= static_cast<uint8_t>(SubtitleDisplayMode::kTypewriter)) ? mode : 0U;
}

uint8_t DeskbotSubtitleOverlay::ParseDisplayMode(const char* name) {
    if (name == nullptr) {
        return 0U;
    }
    if (std::strcmp(name, "scroll_circular") == 0) {
        return static_cast<uint8_t>(SubtitleDisplayMode::kScrollCircular);
    }
    if (std::strcmp(name, "scroll") == 0) {
        return static_cast<uint8_t>(SubtitleDisplayMode::kScroll);
    }
    if (std::strcmp(name, "dot") == 0 || std::strcmp(name, "dots") == 0) {
        return static_cast<uint8_t>(SubtitleDisplayMode::kDot);
    }
    if (std::strcmp(name, "typewriter") == 0) {
        return static_cast<uint8_t>(SubtitleDisplayMode::kTypewriter);
    }
    return static_cast<uint8_t>(SubtitleDisplayMode::kWrap);
}

const char* DeskbotSubtitleOverlay::DisplayModeToName(uint8_t mode) {
    switch (static_cast<SubtitleDisplayMode>(SanitizeDisplayMode(mode))) {
        case SubtitleDisplayMode::kScrollCircular:
            return "scroll_circular";
        case SubtitleDisplayMode::kScroll:
            return "scroll";
        case SubtitleDisplayMode::kDot:
            return "dot";
        case SubtitleDisplayMode::kTypewriter:
            return "typewriter";
        case SubtitleDisplayMode::kWrap:
        default:
            return "wrap";
    }
}

uint8_t DeskbotSubtitleOverlay::SanitizeScrollSpeed(uint8_t speed) {
    return static_cast<uint8_t>(std::clamp<int>(speed, 15, 120));
}

void DeskbotSubtitleOverlay::SanitizeFontFamily(const char* in, char* out, size_t out_sz) {
    if (out == nullptr || out_sz == 0U) {
        return;
    }
    if (in == nullptr || in[0] == '\0' || std::strstr(in, "..") != nullptr ||
        std::strchr(in, '/') != nullptr || std::strchr(in, '\\') != nullptr) {
        std::snprintf(out, out_sz, "%s", "flash");
        return;
    }
    size_t j = 0U;
    for (size_t i = 0U; in[i] != '\0' && j + 1U < out_sz; ++i) {
        const unsigned char ch = static_cast<unsigned char>(in[i]);
        if (std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.') {
            out[j++] = static_cast<char>(ch);
        }
    }
    out[j] = '\0';
    if (out[0] == '\0') {
        std::snprintf(out, out_sz, "%s", "flash");
    }
}

bool DeskbotSubtitleOverlay::IsLikelyVietnameseUtf8(const char* text) {
    if (text == nullptr || text[0] == '\0') {
        return true;
    }
    bool has_vi_diacritic = false;
    const auto* p = reinterpret_cast<const unsigned char*>(text);
    while (*p != '\0') {
        const uint32_t cp = DecodeUtf8(p);
        if (IsNonLatinScriptCodepoint(cp)) {
            return false;
        }
        if (IsVietnameseUniqueCodepoint(cp)) {
            has_vi_diacritic = true;
        }
    }
    return has_vi_diacritic;
}

void DeskbotSubtitleOverlay::Init(lv_obj_t* parent, DeskbotSdStorage* sd, const lv_font_t* fallback_font) {
    sd_ = sd;
    fallback_font_ = (fallback_font != nullptr) ? fallback_font : lv_font_get_default();
    cfg_ = LoadSubtitleConfigFromNvs();

    if (parent == nullptr) {
        return;
    }
    container_ = lv_obj_create(parent);
    lv_obj_remove_style_all(container_);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_width(container_, kPillWidthPx);
    lv_obj_set_height(container_, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(container_, kPillMaxHeightPx, 0);
    lv_obj_set_style_radius(container_, 18, 0);
    lv_obj_set_style_bg_color(container_, lv_color_black(), 0);
    lv_obj_set_style_border_width(container_, 0, 0);
    lv_obj_set_style_border_opa(container_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_outline_width(container_, 0, 0);
    lv_obj_set_style_shadow_width(container_, 0, 0);
    lv_obj_set_style_pad_left(container_, kPillPadHorizPx, 0);
    lv_obj_set_style_pad_right(container_, kPillPadHorizPx, 0);
    lv_obj_set_style_pad_top(container_, kPillPadVertPx, 0);
    lv_obj_set_style_pad_bottom(container_, kPillPadVertPx, 0);
    lv_obj_align(container_, LV_ALIGN_BOTTOM_MID, 0, kPillBottomOffsetPx);
    lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);

    viewport_ = lv_obj_create(container_);
    lv_obj_remove_style_all(viewport_);
    lv_obj_clear_flag(viewport_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(viewport_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(viewport_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(viewport_, 0, 0);
    lv_obj_set_style_pad_all(viewport_, 0, 0);
    lv_obj_set_width(viewport_, kPillWidthPx - (kPillPadHorizPx * 2));
    lv_obj_set_height(viewport_, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(viewport_, active_viewport_max_h_, 0);
    lv_obj_align(viewport_, LV_ALIGN_TOP_MID, 0, 0);

    label_ = lv_label_create(viewport_);
    lv_obj_set_style_bg_opa(label_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(label_, 0, 0);
    lv_obj_set_style_outline_width(label_, 0, 0);
    lv_obj_set_width(label_, kPillWidthPx - (kPillPadHorizPx * 2));
    lv_obj_set_style_text_align(label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(label_, 2, 0);
    lv_label_set_long_mode(label_, LV_LABEL_LONG_WRAP);
    lv_label_set_text(label_, "");
    lv_obj_align(label_, LV_ALIGN_TOP_MID, 0, 0);

    ApplyVisualStyle();
    ReloadFont();
    ESP_LOGI(kTag,
             "Subtitle overlay ready (enabled=%u, translate_vi=%u, font=%s, size=%u, color=0x%06lX, mode=%s, speed=%u)",
             static_cast<unsigned>(cfg_.enabled),
             static_cast<unsigned>(cfg_.translate_to_vi),
             cfg_.font_family,
             static_cast<unsigned>(cfg_.font_size),
             static_cast<unsigned long>(cfg_.text_color_rgb),
             DisplayModeToName(cfg_.display_mode),
             static_cast<unsigned>(cfg_.scroll_speed));
}

void DeskbotSubtitleOverlay::SetFallbackFont(const lv_font_t* fallback_font) {
    if (fallback_font == nullptr) {
        return;
    }
    fallback_font_ = fallback_font;
    assets_ready_ = true;
    if (active_font_ != nullptr) {
        active_font_->fallback = fallback_font_;
    }
    if (label_ != nullptr) {
        if (active_font_ == nullptr) {
            ReloadFont();
        } else {
            ApplyDisplayModeToLabel();
        }
    }
}

bool DeskbotSubtitleOverlay::ApplyConfig(const SubtitleConfigNvs& cfg, bool persist_nvs) {
    assets_ready_ = true;
    SubtitleConfigNvs next = cfg;
    FinalizeSubtitleConfig(next);
    if (persist_nvs && !SaveSubtitleConfigToNvs(next)) return false;
    const bool need_font_reload =
        (std::strcmp(cfg_.font_family, next.font_family) != 0) ||
        (cfg_.font_size != next.font_size) ||
        (active_font_ == nullptr);
    const bool mode_or_speed_changed =
        (cfg_.display_mode != next.display_mode) ||
        (cfg_.scroll_speed != next.scroll_speed);

    cfg_ = next;
    ApplyVisualStyle();
    if (need_font_reload) {
        ReloadFont();
    }
    if (cfg_.enabled == 0U) {
        Hide();
    } else if (visible_ && !full_text_.empty() && (mode_or_speed_changed || need_font_reload)) {
        const std::string active_copy = full_text_;
        RenderLabelText(active_copy.c_str(), lv_tick_get());
    }
    return true;
}

bool DeskbotSubtitleOverlay::ResetConfig(bool persist_nvs) {
    return ApplyConfig(MakeDefaultSubtitleConfig(), persist_nvs);
}

void DeskbotSubtitleOverlay::ApplyVisualStyle() {
    if (container_ == nullptr || label_ == nullptr) {
        return;
    }
    lv_obj_set_style_bg_opa(container_, static_cast<lv_opa_t>(cfg_.bg_opacity), 0);
    lv_obj_set_style_text_color(label_, lv_color_hex(cfg_.text_color_rgb), 0);
    ApplyDisplayModeToLabel();
}

void DeskbotSubtitleOverlay::ApplyDisplayModeToLabel() {
    if (label_ == nullptr) {
        return;
    }
    const lv_font_t* font = (active_font_ != nullptr)
                                ? active_font_
                                : (fallback_font_ != nullptr ? fallback_font_ : lv_font_get_default());
    const int32_t line_h = std::max<int32_t>(16, lv_font_get_line_height(font));
    constexpr int32_t kLineSpace = 2;
    const int32_t wrap_vp_h = std::min<int32_t>(
        kPillMaxHeightPx - (kPillPadVertPx * 2),
        (kMaxWrapLines * line_h) + ((kMaxWrapLines - 1) * kLineSpace));
    const int32_t one_line_vp_h = line_h + 2;

    active_line_h_ = line_h;
    lv_obj_set_width(label_, kPillWidthPx - (kPillPadHorizPx * 2));
    lv_obj_set_style_text_align(label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(label_, kLineSpace, 0);

    const auto mode = static_cast<SubtitleDisplayMode>(cfg_.display_mode);
    switch (mode) {
        case SubtitleDisplayMode::kScrollCircular:
            active_viewport_max_h_ = one_line_vp_h;
            lv_label_set_long_mode(label_, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
            lv_obj_set_height(label_, LV_SIZE_CONTENT);
            lv_obj_set_style_anim_duration(label_, lv_anim_speed(cfg_.scroll_speed), 0);
            break;
        case SubtitleDisplayMode::kScroll:
            active_viewport_max_h_ = one_line_vp_h;
            lv_label_set_long_mode(label_, LV_LABEL_LONG_MODE_SCROLL);
            lv_obj_set_height(label_, LV_SIZE_CONTENT);
            lv_obj_set_style_anim_duration(label_, lv_anim_speed(cfg_.scroll_speed), 0);
            break;
        case SubtitleDisplayMode::kDot:
            active_viewport_max_h_ = one_line_vp_h;
            lv_label_set_long_mode(label_, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_height(label_, line_h + 2);
            break;
        case SubtitleDisplayMode::kTypewriter:
        case SubtitleDisplayMode::kWrap:
        default:
            active_viewport_max_h_ = wrap_vp_h;
            lv_label_set_long_mode(label_, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_height(label_, LV_SIZE_CONTENT);
            break;
    }
    if (viewport_ != nullptr) {
        lv_obj_set_style_max_height(viewport_, active_viewport_max_h_, 0);
    }
    if (container_ != nullptr) {
        lv_obj_set_style_max_height(container_, active_viewport_max_h_ + (kPillPadVertPx * 2), 0);
    }
    SyncViewportScroll(mode == SubtitleDisplayMode::kTypewriter);
}

void DeskbotSubtitleOverlay::SyncViewportScroll(bool follow_bottom) {
    if (label_ == nullptr || container_ == nullptr) {
        return;
    }
    lv_obj_align(label_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_update_layout(label_);
    const int32_t label_h = lv_obj_get_height(label_);
    const int32_t vp_h = std::max<int32_t>(1, std::min<int32_t>(label_h, active_viewport_max_h_));
    if (viewport_ != nullptr) {
        lv_obj_set_height(viewport_, vp_h);
    }

    int32_t y_ofs = 0;
    if (follow_bottom && label_h > active_viewport_max_h_) {
        constexpr int32_t kLineSpace = 2;
        const int32_t line_stride = std::max<int32_t>(16, active_line_h_ + kLineSpace);
        const int32_t hidden_lines =
            (label_h - active_viewport_max_h_ + line_stride - 1) / line_stride;
        y_ofs = -(hidden_lines * line_stride);
    }
    lv_obj_align(label_, LV_ALIGN_TOP_MID, 0, y_ofs);
    lv_obj_update_layout(container_);
    lv_obj_align(container_, LV_ALIGN_BOTTOM_MID, 0, kPillBottomOffsetPx);
}

void DeskbotSubtitleOverlay::RenderLabelText(const char* text, uint32_t now_ms) {
    if (label_ == nullptr) {
        return;
    }
    const auto mode = static_cast<SubtitleDisplayMode>(cfg_.display_mode);
    std::string next = NormalizeSubtitleText(text, mode);
    if (visible_ && next == full_text_) {
        return;
    }
    if (visible_ && mode == SubtitleDisplayMode::kTypewriter &&
        !full_text_.empty() && next.size() > full_text_.size() &&
        next.compare(0U, full_text_.size(), full_text_) == 0) {
        // Streaming clause append: preserve typewriter cursor so animation continues smoothly.
        full_text_ = std::move(next);
        return;
    }
    full_text_ = std::move(next);
    if (mode == SubtitleDisplayMode::kTypewriter && !full_text_.empty()) {
        reveal_bytes_ = NextUtf8End(full_text_, 0U);
        last_reveal_ms_ = now_ms;
        const std::string slice = full_text_.substr(0U, reveal_bytes_);
        lv_label_set_text(label_, slice.c_str());
    } else {
        reveal_bytes_ = full_text_.size();
        last_reveal_ms_ = now_ms;
        lv_label_set_text(label_, full_text_.c_str());
    }
    SyncViewportScroll(mode == SubtitleDisplayMode::kTypewriter);
}

bool DeskbotSubtitleOverlay::CreateValidatedCbinFontFromBuffer(uint8_t* buf, size_t sz,
                                                             const char* label,
                                                             lv_font_t*& out_font) const {
    out_font = nullptr;
    if (buf == nullptr || sz < sizeof(lv_font_t) + sizeof(lv_font_fmt_txt_dsc_t)) {
        return false;
    }
    // Validate CBIN header offsets before handing to cbin_font_create()
    const auto* raw_font = reinterpret_cast<const lv_font_t*>(buf);
    const uintptr_t dsc_ofs = reinterpret_cast<uintptr_t>(raw_font->dsc);
    if (dsc_ofs < sizeof(lv_font_t) || dsc_ofs + sizeof(lv_font_fmt_txt_dsc_t) > sz) {
        ESP_LOGW(kTag, "Invalid CBIN header in %s", label ? label : "font");
        return false;
    }
    lv_font_t* font = cbin_font_create(buf);
    if (font == nullptr) {
        ESP_LOGW(kTag, "cbin_font_create failed for %s", label ? label : "font");
        return false;
    }
    if (fallback_font_ != nullptr) {
        font->fallback = fallback_font_;
    }
    out_font = font;
    return true;
}

bool DeskbotSubtitleOverlay::TryLoadSdCbinFont(const char* rel_path,
                                               lv_font_t*& out_font,
                                               uint8_t*& out_buf) const {
    out_font = nullptr;
    out_buf = nullptr;
    if (sd_ == nullptr || !sd_->IsMounted() || rel_path == nullptr) {
        return false;
    }
    char full_path[160]{};
    if (!DeskbotSdStorage::BuildSafePath(rel_path, full_path, sizeof(full_path))) {
        return false;
    }
    SemaphoreHandle_t mtx = sd_->GetIoMutex();
    if (mtx == nullptr || xSemaphoreTake(mtx, pdMS_TO_TICKS(500)) != pdTRUE) {
        return false;
    }

    uint8_t* buf = nullptr;
    size_t sz = 0U;
    struct stat st{};
    if (stat(full_path, &st) == 0 && S_ISREG(st.st_mode) &&
        st.st_size >= static_cast<off_t>(sizeof(lv_font_t) + sizeof(lv_font_fmt_txt_dsc_t)) &&
        static_cast<size_t>(st.st_size) <= kMaxFontBytes) {
        sz = static_cast<size_t>(st.st_size);
        buf = static_cast<uint8_t*>(heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (buf != nullptr) {
            FILE* f = std::fopen(full_path, "rb");
            if (f != nullptr) {
                const size_t n = std::fread(buf, 1U, sz, f);
                std::fclose(f);
                if (n == sz) {
                    sd_->ResetIoErrors();
                } else {
                    heap_caps_free(buf);
                    buf = nullptr;
                    sd_->ReportIoError();
                }
            } else {
                heap_caps_free(buf);
                buf = nullptr;
            }
        }
    }
    xSemaphoreGive(mtx);

    if (buf == nullptr) {
        return false;
    }

    lv_font_t* font = nullptr;
    if (!CreateValidatedCbinFontFromBuffer(buf, sz, rel_path, font)) {
        heap_caps_free(buf);
        return false;
    }
    out_font = font;
    out_buf = buf;
    return true;
}

bool DeskbotSubtitleOverlay::TryLoadFlashAssetCbinFont(const char* asset_name,
                                                       lv_font_t*& out_font,
                                                       uint8_t*& out_buf) const {
    out_font = nullptr;
    out_buf = nullptr;
    if (!assets_ready_ || asset_name == nullptr) {
        return false;
    }
    auto& assets = Assets::GetInstance();
    if (!assets.partition_valid()) {
        return false;
    }
    void* ptr = nullptr;
    size_t sz = 0U;
    if (!assets.GetAssetData(asset_name, ptr, sz) || ptr == nullptr ||
        sz < sizeof(lv_font_t) + sizeof(lv_font_fmt_txt_dsc_t) || sz > kMaxFontBytes) {
        return false;
    }
    // Copy mmap'd asset into PSRAM so font memory remains safe even if Assets unmaps on OTA.
    auto* buf = static_cast<uint8_t*>(heap_caps_malloc(sz, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (buf == nullptr) {
        return false;
    }
    std::memcpy(buf, ptr, sz);

    lv_font_t* font = nullptr;
    if (!CreateValidatedCbinFontFromBuffer(buf, sz, asset_name, font)) {
        heap_caps_free(buf);
        return false;
    }
    out_font = font;
    out_buf = buf;
    return true;
}

void DeskbotSubtitleOverlay::FreeLoadedFont() {
    if (active_font_ != nullptr) {
        cbin_font_delete(active_font_);
        active_font_ = nullptr;
    }
    if (active_font_buf_ != nullptr) {
        heap_caps_free(active_font_buf_);
        active_font_buf_ = nullptr;
    }
    active_font_from_sd_ = false;
    loaded_font_key_[0] = '\0';
}

void DeskbotSubtitleOverlay::ReloadFont() {
    if (label_ == nullptr) {
        return;
    }
    char flash_asset[48]{};
    std::snprintf(flash_asset, sizeof(flash_asset), "noto_sans_%u.bin",
                  static_cast<unsigned>(cfg_.font_size));

    if (std::strcmp(cfg_.font_family, "flash") == 0) {
        char target_key[64]{};
        std::snprintf(target_key, sizeof(target_key), "flash:%s", flash_asset);
        if (active_font_ != nullptr && std::strcmp(loaded_font_key_, target_key) == 0) {
            ApplyDisplayModeToLabel();
            return;
        }

        lv_font_t* new_font = nullptr;
        uint8_t* new_buf = nullptr;
        bool from_sd = false;
        bool loaded = TryLoadFlashAssetCbinFont(flash_asset, new_font, new_buf);
        if (!loaded) {
            char sd_rel[80]{};
            std::snprintf(sd_rel, sizeof(sd_rel), "fonts/%s", flash_asset);
            loaded = TryLoadSdCbinFont(sd_rel, new_font, new_buf);
            from_sd = loaded;
        }
        if (loaded && new_font != nullptr) {
            lv_obj_set_style_text_font(label_, new_font, 0);
            FreeLoadedFont();
            active_font_ = new_font;
            active_font_buf_ = new_buf;
            active_font_from_sd_ = from_sd;
            std::snprintf(loaded_font_key_, sizeof(loaded_font_key_), "%s", target_key);
            ApplyDisplayModeToLabel();
            ESP_LOGI(kTag, "Loaded subtitle Flash font '%s' (source=%s)",
                     flash_asset, from_sd ? "sd_fallback" : "flash_assets");
            return;
        }
        lv_obj_set_style_text_font(label_, fallback_font_ != nullptr ? fallback_font_ : lv_font_get_default(), 0);
        FreeLoadedFont();
        ApplyDisplayModeToLabel();
        return;
    }

    char candidate_key[48]{};
    if (EndsWithBinCI(cfg_.font_family)) {
        std::snprintf(candidate_key, sizeof(candidate_key), "%s", cfg_.font_family);
    } else {
        std::snprintf(candidate_key, sizeof(candidate_key), "%s_%u.bin",
                      cfg_.font_family, static_cast<unsigned>(cfg_.font_size));
    }

    char target_key[64]{};
    std::snprintf(target_key, sizeof(target_key), "sd:%s", candidate_key);
    if (active_font_ != nullptr && std::strcmp(loaded_font_key_, target_key) == 0) {
        ApplyDisplayModeToLabel();
        return;
    }

    lv_font_t* new_font = nullptr;
    uint8_t* new_buf = nullptr;
    char rel_path[80]{};
    std::snprintf(rel_path, sizeof(rel_path), "fonts/%s", candidate_key);
    bool loaded = TryLoadSdCbinFont(rel_path, new_font, new_buf);
    bool from_sd = loaded;

    if (!loaded && !EndsWithBinCI(cfg_.font_family)) {
        // Fallback to un-sized <family>.bin if sized file is absent
        std::snprintf(rel_path, sizeof(rel_path), "fonts/%s.bin", cfg_.font_family);
        loaded = TryLoadSdCbinFont(rel_path, new_font, new_buf);
        from_sd = loaded;
    }

    if (!loaded) {
        loaded = TryLoadFlashAssetCbinFont(flash_asset, new_font, new_buf);
        from_sd = false;
        if (loaded) {
            ESP_LOGW(kTag, "Subtitle SD font '%s' unavailable; using sized Flash font '%s'",
                     candidate_key, flash_asset);
        }
    }

    if (loaded && new_font != nullptr) {
        // Bind new font to label FIRST so LVGL never touches the old font pointer during swap.
        lv_obj_set_style_text_font(label_, new_font, 0);
        FreeLoadedFont();
        active_font_ = new_font;
        active_font_buf_ = new_buf;
        active_font_from_sd_ = from_sd;
        std::snprintf(loaded_font_key_, sizeof(loaded_font_key_), "%s", target_key);
        ApplyDisplayModeToLabel();
        ESP_LOGI(kTag, "Loaded subtitle font (%s)", from_sd ? rel_path : flash_asset);
        return;
    }

    ESP_LOGW(kTag, "Subtitle SD font '%s' unavailable; falling back to default Flash font", candidate_key);
    lv_obj_set_style_text_font(label_, fallback_font_ != nullptr ? fallback_font_ : lv_font_get_default(), 0);
    FreeLoadedFont();
    ApplyDisplayModeToLabel();
}

void DeskbotSubtitleOverlay::ShowText(const char* text, uint32_t now_ms, uint32_t hold_ms) {
    if (container_ == nullptr || label_ == nullptr || cfg_.enabled == 0U) {
        return;
    }
    if (text == nullptr || text[0] == '\0') {
        MarkSpeechEnded(now_ms);
        return;
    }
    RenderLabelText(text, now_ms);
    lv_obj_clear_flag(container_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(container_);
    visible_ = true;
    if (hold_ms > 0U) {
        waiting_speech_end_ = false;
        has_hide_deadline_ = true;
        hide_deadline_ms_ = now_ms + hold_ms;
    } else {
        waiting_speech_end_ = true;
        has_hide_deadline_ = false;
    }
}

void DeskbotSubtitleOverlay::MarkSpeechEnded(uint32_t now_ms) {
    if (!visible_) {
        return;
    }
    waiting_speech_end_ = false;
    has_hide_deadline_ = true;
    hide_deadline_ms_ = now_ms + cfg_.auto_hide_ms;
}

void DeskbotSubtitleOverlay::Hide() {
    visible_ = false;
    waiting_speech_end_ = false;
    has_hide_deadline_ = false;
    full_text_.clear();
    reveal_bytes_ = 0U;
    if (label_ != nullptr) {
        lv_label_set_text(label_, "");
        lv_obj_align(label_, LV_ALIGN_TOP_MID, 0, 0);
    }
    if (viewport_ != nullptr) {
        lv_obj_set_height(viewport_, LV_SIZE_CONTENT);
    }
    if (container_ != nullptr) {
        lv_obj_add_flag(container_, LV_OBJ_FLAG_HIDDEN);
    }
}

void DeskbotSubtitleOverlay::Tick(uint32_t now_ms, deskbot::DeviceUiState ui_state) {
    if (!visible_) {
        last_ui_state_ = ui_state;
        return;
    }
    const bool is_typewriter = (cfg_.display_mode == static_cast<uint8_t>(SubtitleDisplayMode::kTypewriter));
    if (is_typewriter && reveal_bytes_ < full_text_.size() && label_ != nullptr) {
        const uint32_t step_ms = std::clamp<uint32_t>(
            1200U / std::max<uint32_t>(15U, cfg_.scroll_speed), 15U, 80U);
        bool updated = false;
        while ((now_ms - last_reveal_ms_) >= step_ms && reveal_bytes_ < full_text_.size()) {
            reveal_bytes_ = NextUtf8End(full_text_, reveal_bytes_);
            last_reveal_ms_ += step_ms;
            updated = true;
        }
        if (updated) {
            const std::string slice = full_text_.substr(0U, reveal_bytes_);
            lv_label_set_text(label_, slice.c_str());
            SyncViewportScroll(true);
        }
    }
    if (waiting_speech_end_ && (!is_typewriter || reveal_bytes_ >= full_text_.size())) {
        // Start auto-hide countdown once Deskbot leaves kSpeaking AND typewriter finished revealing.
        if (last_ui_state_ == deskbot::DeviceUiState::kSpeaking &&
            ui_state != deskbot::DeviceUiState::kSpeaking) {
            MarkSpeechEnded(now_ms);
        } else if (ui_state == deskbot::DeviceUiState::kIdle ||
                   ui_state == deskbot::DeviceUiState::kListening) {
            MarkSpeechEnded(now_ms);
        }
    }
    last_ui_state_ = ui_state;

    if (has_hide_deadline_ && static_cast<int32_t>(now_ms - hide_deadline_ms_) >= 0) {
        Hide();
    }
}

std::string DeskbotSubtitleOverlay::BuildConfigJson(const std::string& sd_fonts_json) const {
    char buf[384]{};
    std::snprintf(buf, sizeof(buf),
                  "{\"enabled\":%s,\"translate_to_vi\":%s,\"font_family\":\"%s\","
                  "\"font_size\":%u,\"text_color\":\"#%06lX\",\"bg_opacity\":%u,"
                  "\"auto_hide_ms\":%u,\"display_mode\":\"%s\",\"scroll_speed\":%u,"
                  "\"sd_font_active\":%s,\"sd_fonts\":",
                  cfg_.enabled ? "true" : "false",
                  cfg_.translate_to_vi ? "true" : "false",
                  cfg_.font_family,
                  static_cast<unsigned>(cfg_.font_size),
                  static_cast<unsigned long>(cfg_.text_color_rgb & 0xFFFFFFU),
                  static_cast<unsigned>(cfg_.bg_opacity),
                  static_cast<unsigned>(cfg_.auto_hide_ms),
                  DisplayModeToName(cfg_.display_mode),
                  static_cast<unsigned>(cfg_.scroll_speed),
                  (active_font_ != nullptr && active_font_from_sd_) ? "true" : "false");
    std::string out(buf);
    out += sd_fonts_json.empty() ? "[]" : sd_fonts_json;
    out += "}";
    return out;
}

} // namespace deskbot_fw
