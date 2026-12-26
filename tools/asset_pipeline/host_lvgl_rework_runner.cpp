// Host-only LVGL 9.5 verification & 466x466 Eye+Prop scene compositor for Nemo Graphics V2 rework.
// Links against pre-built libdeskbot_eyes.a and liblvgl.a without modifying firmware, sim, or LVGL.

#include "deskbot_eyes.h"
#include <lvgl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr int32_t kDisplayW = 466;
constexpr int32_t kDisplayH = 466;

struct Framebuffer {
    int32_t w = 0;
    int32_t h = 0;
    std::vector<uint16_t> pixels;
};

void FlushToFb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    auto* fb = static_cast<Framebuffer*>(lv_display_get_user_data(disp));
    const auto* src = reinterpret_cast<const uint16_t*>(px_map);
    const int32_t row_w = area->x2 - area->x1 + 1;
    for (int32_t y = area->y1; y <= area->y2; ++y) {
        if (y < 0 || y >= fb->h) continue;
        for (int32_t x = area->x1; x <= area->x2; ++x) {
            if (x < 0 || x >= fb->w) continue;
            fb->pixels[static_cast<size_t>(y) * fb->w + x] = src[(y - area->y1) * row_w + (x - area->x1)];
        }
    }
    lv_display_flush_ready(disp);
}

inline uint8_t R5To8(uint16_t c) {
    const uint8_t v = (c >> 11) & 0x1F;
    return static_cast<uint8_t>((v << 3) | (v >> 2));
}
inline uint8_t G6To8(uint16_t c) {
    const uint8_t v = (c >> 5) & 0x3F;
    return static_cast<uint8_t>((v << 2) | (v >> 4));
}
inline uint8_t B5To8(uint16_t c) {
    const uint8_t v = c & 0x1F;
    return static_cast<uint8_t>((v << 3) | (v >> 2));
}
inline uint16_t Rgb8To565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

inline int AbsDiff(int a, int b) {
    return a > b ? a - b : b - a;
}

uint16_t ExpectedBlend565(uint16_t src565, uint8_t alpha, uint16_t bg565) {
    const int sr = R5To8(src565), sg = G6To8(src565), sb = B5To8(src565);
    const int br = R5To8(bg565), bg = G6To8(bg565), bb = B5To8(bg565);
    const int r = (sr * alpha + br * (255 - alpha) + 127) / 255;
    const int g = (sg * alpha + bg * (255 - alpha) + 127) / 255;
    const int b = (sb * alpha + bb * (255 - alpha) + 127) / 255;
    return Rgb8To565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
}

bool CheckPixelMatch(uint16_t actual, uint16_t expected, int tol_lsb = 1) {
    const int ar = (actual >> 11) & 0x1F, er = (expected >> 11) & 0x1F;
    const int ag = (actual >> 5) & 0x3F, eg = (expected >> 5) & 0x3F;
    const int ab = actual & 0x1F, eb = expected & 0x1F;
    return AbsDiff(ar, er) <= tol_lsb && AbsDiff(ag, eg) <= tol_lsb && AbsDiff(ab, eb) <= tol_lsb;
}

std::vector<uint8_t> ReadFileBytes(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

int VerifyAlphaFixture(const char* good_path, const char* bad_stride_path) {
    const auto good_bytes = ReadFileBytes(good_path);
    if (good_bytes.size() != 12 + 4 * 2 * 3) {
        std::fprintf(stderr, "[FAIL] Expected 36-byte 4x2 RGB565A8 fixture, got %zu\n", good_bytes.size());
        return 1;
    }

    // Parse source fixture pixels + alpha plane directly to compute exact expected blend.
    uint16_t src_px[8]{};
    uint8_t src_a[8]{};
    std::memcpy(src_px, good_bytes.data() + 12, 16);
    std::memcpy(src_a, good_bytes.data() + 12 + 16, 8);

    lv_init();
    Framebuffer fb{16, 16, std::vector<uint16_t>(16 * 16, 0)};
    static uint16_t draw_buf[16 * 16]{};

    lv_display_t* disp = lv_display_create(16, 16);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, draw_buf, nullptr, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_user_data(disp, &fb);
    lv_display_set_flush_cb(disp, FlushToFb);

    const std::string lv_good_src = std::string("S:") + good_path;
    const std::string lv_bad_src = std::string("S:") + bad_stride_path;

    lv_image_header_t hdr{};
    if (lv_image_decoder_get_info(lv_good_src.c_str(), &hdr) != LV_RESULT_OK) {
        std::fprintf(stderr, "[FAIL] LVGL decoder rejected good 4x2 fixture: %s\n", lv_good_src.c_str());
        return 2;
    }
    std::printf("[INFO] LVGL good fixture header: magic=0x%02X cf=0x%02X w=%u h=%u stride=%u\n",
                hdr.magic, hdr.cf, hdr.w, hdr.h, hdr.stride);

    lv_obj_t* scr = lv_screen_active();
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_t* img = lv_image_create(scr);
    lv_obj_set_pos(img, 0, 0);
    lv_image_set_src(img, lv_good_src.c_str());

    struct BgCase {
        const char* label;
        uint32_t hex;
    };
    const BgCase cases[] = {
        {"black_#000000", 0x000000U},
        {"blue_#204080", 0x204080U},
    };

    int total_pass = 0;
    int total_fail = 0;
    for (const auto& c : cases) {
        const uint8_t br = static_cast<uint8_t>((c.hex >> 16) & 0xFF);
        const uint8_t bg = static_cast<uint8_t>((c.hex >> 8) & 0xFF);
        const uint8_t bb = static_cast<uint8_t>(c.hex & 0xFF);
        const uint16_t bg565 = Rgb8To565(br, bg, bb);
        lv_obj_set_style_bg_color(scr, lv_color_hex(c.hex), 0);
        lv_obj_invalidate(scr);
        lv_refr_now(disp);

        std::printf("--- BG %s (0x%04X) ---\n", c.label, bg565);
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 4; ++x) {
                const int idx = y * 4 + x;
                const uint16_t actual = fb.pixels[static_cast<size_t>(y) * 16 + x];
                const uint16_t expected = ExpectedBlend565(src_px[idx], src_a[idx], bg565);
                const bool ok = CheckPixelMatch(actual, expected, 1);
                if (ok) ++total_pass; else ++total_fail;
                std::printf("[%s] (%d,%d) alpha=%3u src=0x%04X actual=0x%04X expected=0x%04X\n",
                            ok ? "PASS" : "FAIL", x, y, src_a[idx], src_px[idx], actual, expected);
            }
        }
    }

    // Check how LVGL itself responds to mismatched stride header.
    lv_image_header_t bad_hdr{};
    const lv_result_t bad_info = lv_image_decoder_get_info(lv_bad_src.c_str(), &bad_hdr);
    std::printf("[INFO] LVGL bad-stride get_info result=%s (w=%u h=%u stride=%u expected_min_stride=8)\n",
                bad_info == LV_RESULT_OK ? "OK_HEADER_ONLY" : "REJECTED",
                bad_hdr.w, bad_hdr.h, bad_hdr.stride);
    std::printf("[INFO] Note: LVGL lv_bin_decoder_info reads raw header without checking stride==w*2; strict Python validator MUST reject mismatched stride.\n");
    std::printf("[SUMMARY] 4x2 RGB565A8 native LVGL fixture: pass=%d fail=%d\n", total_pass, total_fail);
    return total_fail == 0 ? 0 : 3;
}

#pragma pack(push, 1)
struct Nga1Header {
    char magic[4];
    uint16_t version;
    uint16_t flags;
    uint16_t frame_count;
    uint16_t canvas_w;
    uint16_t canvas_h;
    uint16_t pivot_x_q8;
    uint16_t pivot_y_q8;
    uint32_t timebase_ms;
    uint32_t header_crc32;
};

struct Nga1Entry {
    uint32_t timestamp_ms;
    uint32_t duration_ms;
    uint16_t rect_x;
    uint16_t rect_y;
    uint16_t rect_w;
    uint16_t rect_h;
    uint32_t stride;
    uint32_t data_offset;
    uint32_t data_length;
    uint16_t color_format;
    uint16_t flags;
    uint32_t frame_crc32;
};
#pragma pack(pop)

static_assert(sizeof(Nga1Header) == 26, "Nga1Header size mismatch");
static_assert(sizeof(Nga1Entry) == 36, "Nga1Entry size mismatch");

struct EyeCue {
    int frame = 0;
    int emotion = 0;
    int variant = 0;
    float gaze_x = 0.0f;
    float gaze_y = 0.0f;
    int blink = 0;
};

struct SceneSpec {
    int fps = 30;
    int frames = 90;
    int prop_cx = 233;
    int prop_cy = 340;
    int enter_start = 4;
    int enter_end = 14;
    int exit_start = 74;
    int exit_end = 84;
    int clip_start = 8;
    int l2_slide_dx = 0;
    int l2_slide_dy = 20;
    uint32_t bg_fx_hex = 0;
    int bg_fx_opa = 0;
    int prop_motion_start = 0;
    int prop_motion_end = 0;
    int prop_motion_dx = 0;
    int prop_motion_dy = 0;
    std::string l3_nga_path;
    int l3_cx = 233;
    int l3_cy = 340;
    int l3_enter_start = 0;
    int l3_enter_end = 0;
    int l3_exit_start = 0;
    int l3_exit_end = 0;
    int l3_clip_start = 0;
    int l3_slide_dx = 0;
    int l3_slide_dy = 18;
    int hide_props = 0;
    std::vector<EyeCue> eye_cues;
};

bool LoadSceneSpec(const char* path, SceneSpec& out) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string key;
        iss >> key;
        if (key == "FPS") iss >> out.fps;
        else if (key == "FRAMES") iss >> out.frames;
        else if (key == "PROP_XY") iss >> out.prop_cx >> out.prop_cy;
        else if (key == "ENTER_F") iss >> out.enter_start >> out.enter_end;
        else if (key == "EXIT_F") iss >> out.exit_start >> out.exit_end;
        else if (key == "CLIP_START") iss >> out.clip_start;
        else if (key == "L2_SLIDE") iss >> out.l2_slide_dx >> out.l2_slide_dy;
        else if (key == "BG_FX_HEX") iss >> std::hex >> out.bg_fx_hex >> std::dec >> out.bg_fx_opa;
        else if (key == "PROP_MOTION") iss >> out.prop_motion_start >> out.prop_motion_end >> out.prop_motion_dx >> out.prop_motion_dy;
        else if (key == "L3_NGA") iss >> out.l3_nga_path;
        else if (key == "L3_XY") iss >> out.l3_cx >> out.l3_cy;
        else if (key == "L3_ENTER_F") iss >> out.l3_enter_start >> out.l3_enter_end;
        else if (key == "L3_EXIT_F") iss >> out.l3_exit_start >> out.l3_exit_end;
        else if (key == "L3_CLIP_START") iss >> out.l3_clip_start;
        else if (key == "L3_SLIDE") iss >> out.l3_slide_dx >> out.l3_slide_dy;
        else if (key == "HIDE_PROPS") iss >> out.hide_props;
        else if (key == "EYE") {
            EyeCue c{};
            iss >> c.frame >> c.emotion >> c.variant >> c.gaze_x >> c.gaze_y >> c.blink;
            out.eye_cues.push_back(c);
        }
    }
    return out.fps > 0 && out.frames > 0;
}

struct LoadedNga {
    std::vector<uint8_t> bytes;
    Nga1Header hdr{};
    std::vector<Nga1Entry> entries;
    bool Load(const char* path) {
        bytes = ReadFileBytes(path);
        if (bytes.size() < sizeof(Nga1Header)) return false;
        std::memcpy(&hdr, bytes.data(), sizeof(hdr));
        if (std::memcmp(hdr.magic, "NGA1", 4) != 0 || hdr.version != 1 || hdr.frame_count == 0) return false;
        const size_t index_end = sizeof(Nga1Header) + static_cast<size_t>(hdr.frame_count) * sizeof(Nga1Entry);
        if (bytes.size() < index_end) return false;
        entries.resize(hdr.frame_count);
        std::memcpy(entries.data(), bytes.data() + sizeof(Nga1Header), hdr.frame_count * sizeof(Nga1Entry));
        for (const auto& e : entries) {
            if (e.color_format != 0x14 || e.stride != e.rect_w * 2U ||
                e.data_length != static_cast<uint32_t>(e.rect_w) * e.rect_h * 3U ||
                e.data_offset < index_end || e.data_offset + e.data_length > bytes.size()) {
                return false;
            }
        }
        return true;
    }
};

float SmoothStep01(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

int RenderScene(const char* spec_path, const char* nga_path, const char* out_rgb24_path) {
    SceneSpec spec{};
    if (!LoadSceneSpec(spec_path, spec)) {
        std::fprintf(stderr, "[FAIL] Could not load scene spec: %s\n", spec_path);
        return 1;
    }

    LoadedNga l2_nga;
    if (!l2_nga.Load(nga_path)) {
        std::fprintf(stderr, "[FAIL] Invalid NGA1 L2 file: %s\n", nga_path);
        return 2;
    }
    LoadedNga l3_nga;
    const bool has_l3 = !spec.l3_nga_path.empty();
    if (has_l3 && !l3_nga.Load(spec.l3_nga_path.c_str())) {
        std::fprintf(stderr, "[FAIL] Invalid NGA1 L3 file: %s\n", spec.l3_nga_path.c_str());
        return 3;
    }
    const auto& hdr = l2_nga.hdr;
    const auto& entries = l2_nga.entries;
    const auto& nga = l2_nga.bytes;

    std::ofstream out(out_rgb24_path, std::ios::binary);
    if (!out) {
        std::fprintf(stderr, "[FAIL] Cannot open output file: %s\n", out_rgb24_path);
        return 6;
    }

    lv_init();
    Framebuffer fb{kDisplayW, kDisplayH, std::vector<uint16_t>(kDisplayW * kDisplayH, 0)};
    static uint16_t draw_buf[kDisplayW * kDisplayH]{};

    lv_display_t* disp = lv_display_create(kDisplayW, kDisplayH);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, draw_buf, nullptr, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_user_data(disp, &fb);
    lv_display_set_flush_cb(disp, FlushToFb);

    lv_obj_t* scr = lv_screen_active();
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    deskbot::DeskbotEyes eyes;
    deskbot::EyesConfig cfg{};
    bool has_blink_cue = false;
    for (const auto& ec : spec.eye_cues) {
        if (ec.blink != 0) has_blink_cue = true;
    }
    // DeskbotEyes::Tick only advances blink_phase_ when enable_auto_blink is true.
    // Warmup is 1s and initial blink_timer_s_ is 6s, so manual blinks fire cleanly
    // without touching firmware DeskbotEyes.
    cfg.enable_auto_blink = has_blink_cue;
    cfg.enable_idle_saccade = false;
    cfg.enable_kawaii_face = false;
    if (!eyes.Init(scr, cfg)) {
        std::fprintf(stderr, "[FAIL] DeskbotEyes::Init failed\n");
        return 7;
    }
    eyes.ApplyEyeTheme(deskbot::GetBuiltinEyeTheme("emo_classic"));
    eyes.SetEmotion(deskbot::EmotionId::kNeutral);

    // Warm up springs to steady neutral idle
    for (int i = 0; i < 20; ++i) eyes.Tick(50);

    lv_image_dsc_t prop_dsc{};
    prop_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    prop_dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
    prop_dsc.header.w = hdr.canvas_w;
    prop_dsc.header.h = hdr.canvas_h;
    prop_dsc.header.stride = hdr.canvas_w * 2;
    prop_dsc.data_size = static_cast<uint32_t>(hdr.canvas_w) * hdr.canvas_h * 3U;
    prop_dsc.data = nga.data() + entries[0].data_offset;

    lv_obj_t* prop_img = lv_image_create(eyes.GetForegroundLayer());
    lv_obj_remove_style_all(prop_img);
    lv_obj_clear_flag(prop_img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(prop_img, LV_OBJ_FLAG_SCROLLABLE);
    lv_image_set_src(prop_img, &prop_dsc);
    lv_obj_add_flag(prop_img, LV_OBJ_FLAG_HIDDEN);

    // Optional L3 foreground layer (e.g., robot hand + brush) rendered strictly ABOVE L2.
    lv_image_dsc_t l3_dsc{};
    lv_obj_t* l3_img = nullptr;
    if (has_l3) {
        l3_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        l3_dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
        l3_dsc.header.w = l3_nga.hdr.canvas_w;
        l3_dsc.header.h = l3_nga.hdr.canvas_h;
        l3_dsc.header.stride = l3_nga.hdr.canvas_w * 2;
        l3_dsc.data_size = static_cast<uint32_t>(l3_nga.hdr.canvas_w) * l3_nga.hdr.canvas_h * 3U;
        l3_dsc.data = l3_nga.bytes.data() + l3_nga.entries[0].data_offset;
        l3_img = lv_image_create(eyes.GetForegroundLayer());
        lv_obj_remove_style_all(l3_img);
        lv_obj_clear_flag(l3_img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(l3_img, LV_OBJ_FLAG_SCROLLABLE);
        lv_image_set_src(l3_img, &l3_dsc);
        lv_obj_add_flag(l3_img, LV_OBJ_FLAG_HIDDEN);
    }

    // Optional subtle background FX ring/glow on background_layer (3-layer stage proof).
    lv_obj_t* bg_fx = nullptr;
    if (spec.bg_fx_opa > 0) {
        bg_fx = lv_obj_create(eyes.GetBackgroundLayer());
        lv_obj_remove_style_all(bg_fx);
        lv_obj_clear_flag(bg_fx, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(bg_fx, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(bg_fx, 340, 340);
        lv_obj_center(bg_fx);
        lv_obj_set_style_radius(bg_fx, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(bg_fx, lv_color_hex(spec.bg_fx_hex), 0);
        lv_obj_set_style_bg_opa(bg_fx, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(bg_fx, 2, 0);
        lv_obj_set_style_border_color(bg_fx, lv_color_hex(spec.bg_fx_hex), 0);
        lv_obj_set_style_border_opa(bg_fx, static_cast<lv_opa_t>(std::clamp(spec.bg_fx_opa, 0, 255)), 0);
        lv_obj_add_flag(bg_fx, LV_OBJ_FLAG_HIDDEN);
    }

    // Pre-compute round AMOLED mask (radius 233)
    const int dt_ms = std::max(1, static_cast<int>(std::lround(1000.0 / spec.fps)));
    size_t cue_idx = 0;
    std::vector<uint8_t> rgb24(static_cast<size_t>(kDisplayW) * kDisplayH * 3U);

    for (int f = 0; f < spec.frames; ++f) {
        while (cue_idx < spec.eye_cues.size() && spec.eye_cues[cue_idx].frame <= f) {
            const auto& c = spec.eye_cues[cue_idx++];
            const auto emo = static_cast<deskbot::EmotionId>(std::clamp(c.emotion, 0, static_cast<int>(deskbot::EmotionId::kCount) - 1));
            eyes.SetEmotionVariant(emo, static_cast<uint8_t>(c.variant));
            eyes.SetGazeTarget(c.gaze_x, c.gaze_y, true);
            if (c.blink == 1) eyes.TriggerBlink(deskbot::BlinkKind::kNormal);
            else if (c.blink == 2) eyes.TriggerBlink(deskbot::BlinkKind::kSlowSleepy);
            else if (c.blink == 3) eyes.TriggerBlink(deskbot::BlinkKind::kDoubleFirst);
        }
        eyes.Tick(static_cast<uint32_t>(dt_ms));

        // Prop visibility + soft entry/exit fade and directional slide vector
        float opa = 0.0f;
        int x_off = 0;
        int y_off = 0;
        if (!spec.hide_props && f >= spec.enter_start && f <= spec.exit_end) {
            if (f < spec.enter_end) {
                const float u = static_cast<float>(f - spec.enter_start) / std::max(1, spec.enter_end - spec.enter_start);
                const float s = SmoothStep01(u);
                opa = s;
                x_off = static_cast<int>(std::lround((1.0f - s) * spec.l2_slide_dx));
                y_off = static_cast<int>(std::lround((1.0f - s) * spec.l2_slide_dy));
            } else if (f > spec.exit_start) {
                const float u = static_cast<float>(f - spec.exit_start) / std::max(1, spec.exit_end - spec.exit_start);
                const float s = SmoothStep01(u);
                opa = 1.0f - s;
                x_off = static_cast<int>(std::lround(s * spec.l2_slide_dx));
                y_off = static_cast<int>(std::lround(s * spec.l2_slide_dy));
            } else {
                opa = 1.0f;
            }
        }
        if (spec.prop_motion_end > spec.prop_motion_start && f >= spec.prop_motion_start && f <= spec.prop_motion_end) {
            const float u = static_cast<float>(f - spec.prop_motion_start) / std::max(1, spec.prop_motion_end - spec.prop_motion_start);
            const float s = SmoothStep01(u);
            x_off += static_cast<int>(std::lround(spec.prop_motion_dx * s));
            y_off += static_cast<int>(std::lround(spec.prop_motion_dy * s));
        }

        if (bg_fx) {
            if (opa <= 0.01f) {
                lv_obj_add_flag(bg_fx, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_set_style_border_opa(bg_fx, static_cast<lv_opa_t>(std::lround(spec.bg_fx_opa * opa)), 0);
                lv_obj_clear_flag(bg_fx, LV_OBJ_FLAG_HIDDEN);
            }
        }

        if (opa <= 0.01f) {
            lv_obj_add_flag(prop_img, LV_OBJ_FLAG_HIDDEN);
        } else {
            const uint32_t prop_elapsed_ms = (f > spec.clip_start)
                ? static_cast<uint32_t>(std::lround((f - spec.clip_start) * 1000.0 / spec.fps))
                : 0U;
            size_t clip_idx = 0;
            for (size_t k = 0; k < entries.size(); ++k) {
                if (entries[k].timestamp_ms <= prop_elapsed_ms) clip_idx = k;
                else break;
            }
            const auto& e = entries[clip_idx];
            prop_dsc.data = nga.data() + e.data_offset;
            lv_image_set_src(prop_img, &prop_dsc);
            lv_obj_set_pos(prop_img, spec.prop_cx - hdr.canvas_w / 2 + x_off, spec.prop_cy - hdr.canvas_h / 2 + y_off);
            lv_obj_set_style_image_opa(prop_img, static_cast<lv_opa_t>(std::lround(opa * 255.0f)), 0);
            lv_obj_clear_flag(prop_img, LV_OBJ_FLAG_HIDDEN);
            lv_obj_invalidate(prop_img);
        }

        // L3 foreground layer (hand + brush) strictly above L2
        if (l3_img) {
            float l3_opa = 0.0f;
            int l3_xo = 0;
            int l3_yo = 0;
            if (!spec.hide_props && f >= spec.l3_enter_start && f <= spec.l3_exit_end) {
                if (f < spec.l3_enter_end) {
                    const float u = static_cast<float>(f - spec.l3_enter_start) / std::max(1, spec.l3_enter_end - spec.l3_enter_start);
                    const float s = SmoothStep01(u);
                    l3_opa = s;
                    l3_xo = static_cast<int>(std::lround((1.0f - s) * spec.l3_slide_dx));
                    l3_yo = static_cast<int>(std::lround((1.0f - s) * spec.l3_slide_dy));
                } else if (f > spec.l3_exit_start) {
                    const float u = static_cast<float>(f - spec.l3_exit_start) / std::max(1, spec.l3_exit_end - spec.l3_exit_start);
                    const float s = SmoothStep01(u);
                    l3_opa = 1.0f - s;
                    l3_xo = static_cast<int>(std::lround(s * spec.l3_slide_dx));
                    l3_yo = static_cast<int>(std::lround(s * spec.l3_slide_dy));
                } else {
                    l3_opa = 1.0f;
                }
            }
            if (l3_opa <= 0.01f) {
                lv_obj_add_flag(l3_img, LV_OBJ_FLAG_HIDDEN);
            } else {
                const uint32_t el = (f > spec.l3_clip_start)
                    ? static_cast<uint32_t>(std::lround((f - spec.l3_clip_start) * 1000.0 / spec.fps))
                    : 0U;
                size_t ci = 0;
                for (size_t k = 0; k < l3_nga.entries.size(); ++k) {
                    if (l3_nga.entries[k].timestamp_ms <= el) ci = k;
                    else break;
                }
                const auto& e3 = l3_nga.entries[ci];
                l3_dsc.data = l3_nga.bytes.data() + e3.data_offset;
                lv_image_set_src(l3_img, &l3_dsc);
                lv_obj_set_pos(l3_img, spec.l3_cx - l3_nga.hdr.canvas_w / 2 + l3_xo, spec.l3_cy - l3_nga.hdr.canvas_h / 2 + l3_yo);
                lv_obj_set_style_image_opa(l3_img, static_cast<lv_opa_t>(std::lround(l3_opa * 255.0f)), 0);
                lv_obj_clear_flag(l3_img, LV_OBJ_FLAG_HIDDEN);
                lv_obj_move_foreground(l3_img);
                lv_obj_invalidate(l3_img);
            }
        }

        lv_refr_now(disp);

        for (int y = 0; y < kDisplayH; ++y) {
            for (int x = 0; x < kDisplayW; ++x) {
                const size_t p_idx = static_cast<size_t>(y) * kDisplayW + x;
                const float dx = x - 232.5f;
                const float dy = y - 232.5f;
                const float dist = std::sqrt(dx * dx + dy * dy);
                if (dist > 232.5f) {
                    // Outer bezel background (dark slate)
                    rgb24[p_idx * 3 + 0] = 10;
                    rgb24[p_idx * 3 + 1] = 14;
                    rgb24[p_idx * 3 + 2] = 18;
                } else if (dist > 230.5f) {
                    // Crisp 2px glass edge rim
                    rgb24[p_idx * 3 + 0] = 34;
                    rgb24[p_idx * 3 + 1] = 52;
                    rgb24[p_idx * 3 + 2] = 64;
                } else {
                    const uint16_t px = fb.pixels[p_idx];
                    rgb24[p_idx * 3 + 0] = R5To8(px);
                    rgb24[p_idx * 3 + 1] = G6To8(px);
                    rgb24[p_idx * 3 + 2] = B5To8(px);
                }
            }
        }
        out.write(reinterpret_cast<const char*>(rgb24.data()), static_cast<std::streamsize>(rgb24.size()));
    }
    std::printf("[PASS] Rendered %d frames (466x466 RGB24 @ %dfps) using native LVGL 9.5 + DeskbotEyes\n",
                spec.frames, spec.fps);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 4 && std::strcmp(argv[1], "--verify-alpha-fixture") == 0) {
        return VerifyAlphaFixture(argv[2], argv[3]);
    }
    if (argc == 5 && std::strcmp(argv[1], "--render-scene") == 0) {
        return RenderScene(argv[2], argv[3], argv[4]);
    }
    std::fprintf(stderr,
                 "Usage:\n"
                 "  %s --verify-alpha-fixture <good_4x2.bin> <bad_stride.bin>\n"
                 "  %s --render-scene <scene_spec.txt> <clip.nga> <out.rgb24>\n",
                 argv[0], argv[0]);
    return 64;
}
