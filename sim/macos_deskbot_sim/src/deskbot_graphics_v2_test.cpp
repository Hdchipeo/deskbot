#include "deskbot_eyes.h"
#include "deskbot_graphics_v2_compositor.h"
#include "deskbot_graphics_v2_director.h"
#include "deskbot_nga1_reader.h"
#include <lvgl.h>

#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int32_t kW = 466;
constexpr int32_t kH = 466;

struct TestFb {
    int32_t w = 0;
    int32_t h = 0;
    std::vector<uint16_t> px;
};

void FlushFb(lv_display_t* disp, const lv_area_t* area, uint8_t* map) {
    auto* fb = static_cast<TestFb*>(lv_display_get_user_data(disp));
    const auto* src = reinterpret_cast<const uint16_t*>(map);
    const int32_t rw = area->x2 - area->x1 + 1;
    for (int32_t y = area->y1; y <= area->y2; ++y) {
        if (y < 0 || y >= fb->h) continue;
        for (int32_t x = area->x1; x <= area->x2; ++x) {
            if (x < 0 || x >= fb->w) continue;
            fb->px[static_cast<size_t>(y) * fb->w + x] = src[(y - area->y1) * rw + (x - area->x1)];
        }
    }
    lv_display_flush_ready(disp);
}

inline uint8_t R5To8(uint16_t c) { return static_cast<uint8_t>((((c >> 11) & 0x1F) << 3) | (((c >> 11) & 0x1F) >> 2)); }
inline uint8_t G6To8(uint16_t c) { return static_cast<uint8_t>((((c >> 5) & 0x3F) << 2) | (((c >> 5) & 0x3F) >> 4)); }
inline uint8_t B5To8(uint16_t c) { return static_cast<uint8_t>(((c & 0x1F) << 3) | ((c & 0x1F) >> 2)); }
inline uint16_t Rgb565(uint8_t r, uint8_t g, uint8_t b) { return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

uint16_t ExpectedBlend(uint16_t s, uint8_t a, uint16_t bg) {
    const int r = (R5To8(s) * a + R5To8(bg) * (255 - a) + 127) / 255;
    const int g = (G6To8(s) * a + G6To8(bg) * (255 - a) + 127) / 255;
    const int b = (B5To8(s) * a + B5To8(bg) * (255 - a) + 127) / 255;
    return Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
}

bool Close565(uint16_t a, uint16_t b, int tol = 1) {
    return std::abs(int((a >> 11) & 0x1F) - int((b >> 11) & 0x1F)) <= tol &&
           std::abs(int((a >> 5) & 0x3F) - int((b >> 5) & 0x3F)) <= tol &&
           std::abs(int(a & 0x1F) - int(b & 0x1F)) <= tol;
}

class MockPropAdapter : public deskbot::IPropLayerAdapter {
public:
    bool fail_open = false;
    int begin_calls = 0;
    int update_calls = 0;
    int cancel_calls = 0;
    uint32_t last_gen = 0;

    bool BeginScene(const deskbot::V2SceneTimeline&, uint32_t gen, deskbot::V2SourceMode& out_mode) override {
        begin_calls++;
        last_gen = gen;
        if (fail_open) {
            out_mode = deskbot::V2SourceMode::kLegacy;
            return false;
        }
        out_mode = deskbot::V2SourceMode::kMockAdapter;
        return true;
    }
    void UpdateScene(uint32_t, uint32_t gen, uint32_t& out_dropped) override {
        if (gen != last_gen) return;
        update_calls++;
        out_dropped = 0;
    }
    void CancelScene(uint32_t, bool) override {
        cancel_calls++;
    }
    const char* PackRevision() const override { return "mock-v1"; }
    const char* LastError() const override { return fail_open ? "mock_open_error" : ""; }
};

void WriteBytes(std::vector<uint8_t>& dst, const void* src, size_t n) {
    const auto* p = static_cast<const uint8_t*>(src);
    dst.insert(dst.end(), p, p + n);
}

std::vector<uint8_t> BuildTinyNga(uint16_t w, uint16_t h, uint16_t stride, uint32_t ts = 0, uint32_t dur = 50) {
    std::vector<uint8_t> payload(static_cast<size_t>(w) * h * 3U, 0x77);
    deskbot::Nga1Header hdr{};
    std::memcpy(hdr.magic, "NGA1", 4);
    hdr.version = 1;
    hdr.flags = 1;
    hdr.frame_count = 1;
    hdr.canvas_w = w;
    hdr.canvas_h = h;
    hdr.pivot_x_q8 = 128;
    hdr.pivot_y_q8 = 128;
    hdr.timebase_ms = dur;
    hdr.header_crc32 = deskbot::Nga1Crc32(reinterpret_cast<const uint8_t*>(&hdr), 22U);

    deskbot::Nga1Entry ent{};
    ent.timestamp_ms = ts;
    ent.duration_ms = dur;
    ent.rect_w = w;
    ent.rect_h = h;
    ent.stride = stride;
    ent.data_offset = sizeof(deskbot::Nga1Header) + sizeof(deskbot::Nga1Entry);
    ent.data_length = static_cast<uint32_t>(payload.size());
    ent.color_format = 0x14;
    ent.frame_crc32 = deskbot::Nga1Crc32(payload.data(), payload.size());

    std::vector<uint8_t> out;
    WriteBytes(out, &hdr, sizeof(hdr));
    WriteBytes(out, &ent, sizeof(ent));
    WriteBytes(out, payload.data(), payload.size());
    return out;
}

bool TestNga1ValidationAndNegativeCases() {
    using namespace deskbot;
    char err[96]{};
    Nga1Header hdr{};
    std::vector<Nga1Entry> ents;

    // Path safety
    if (ValidateSafeAssetName("../secret.nga")) return false;
    if (ValidateSafeAssetName("/etc/passwd")) return false;
    if (ValidateSafeAssetName("a\\b.nga")) return false;
    if (ValidateSafeAssetName("")) return false;
    if (!ValidateSafeAssetName("art_l2.nga")) return false;

    // Valid tiny NGA1
    auto good = BuildTinyNga(8, 8, 16);
    if (!ValidateNga1Metadata(good.data(), good.size(), good.size(), hdr, ents, err, sizeof(err))) return false;

    // Zero / truncated size
    if (ValidateNga1Metadata(good.data(), 10, 10, hdr, ents, err, sizeof(err))) return false;

    // Bad magic
    auto bad = good;
    bad[0] = 'X';
    if (ValidateNga1Metadata(bad.data(), bad.size(), bad.size(), hdr, ents, err, sizeof(err))) return false;

    // Bad header CRC
    bad = good;
    bad[22] ^= 0xFF;
    if (ValidateNga1Metadata(bad.data(), bad.size(), bad.size(), hdr, ents, err, sizeof(err))) return false;

    // Bad stride (strictly rejected!)
    auto bad_stride = BuildTinyNga(8, 8, 18);
    if (ValidateNga1Metadata(bad_stride.data(), bad_stride.size(), bad_stride.size(), hdr, ents, err, sizeof(err))) return false;

    // Bad duration (0 ms)
    auto bad_timing = BuildTinyNga(8, 8, 16, 0, 0);
    if (ValidateNga1Metadata(bad_timing.data(), bad_timing.size(), bad_timing.size(), hdr, ents, err, sizeof(err))) return false;

    // Premature EOF (declared file shorter than payload)
    if (ValidateNga1Metadata(good.data(), good.size(), good.size() - 4, hdr, ents, err, sizeof(err))) return false;

    // Absurd dimensions
    auto bad_dim = BuildTinyNga(2, 2, 4);
    uint16_t huge = 2000;
    std::memcpy(bad_dim.data() + 10, &huge, 2);
    uint32_t new_crc = Nga1Crc32(bad_dim.data(), 22);
    std::memcpy(bad_dim.data() + 22, &new_crc, 4);
    if (ValidateNga1Metadata(bad_dim.data(), bad_dim.size(), bad_dim.size(), hdr, ents, err, sizeof(err))) return false;

    // Bad frame CRC via Nga1Reader
    const std::string tmp_bad = "/tmp/deskbot_bad_crc_test.nga";
    auto bad_fcrc = good;
    bad_fcrc.back() ^= 0xAA;
    {
        std::ofstream os(tmp_bad, std::ios::binary);
        os.write(reinterpret_cast<const char*>(bad_fcrc.data()), static_cast<std::streamsize>(bad_fcrc.size()));
    }
    Nga1Reader r;
    if (!r.Open(tmp_bad.c_str())) return false;
    std::vector<uint8_t> buf(512);
    uint32_t got = 0;
    const bool read_ok = r.ReadFramePayload(0, buf.data(), buf.size(), got);
    r.Close();
    std::filesystem::remove(tmp_bad);
    if (read_ok) return false; // MUST reject corrupted frame payload CRC!

    // LVGL strict bin header validator
    uint8_t bin4x2[12 + 24]{};
    bin4x2[0] = 0x19; bin4x2[1] = 0x14;
    uint16_t bw = 4, bh = 2, bs = 8;
    std::memcpy(bin4x2 + 4, &bw, 2);
    std::memcpy(bin4x2 + 6, &bh, 2);
    std::memcpy(bin4x2 + 8, &bs, 2);
    LvglBinHeaderInfo binfo{};
    if (!ValidateLvglRgb565A8Bin(bin4x2, sizeof(bin4x2), binfo, err, sizeof(err))) return false;
    uint16_t bad_bs = 10;
    std::memcpy(bin4x2 + 8, &bad_bs, 2);
    if (ValidateLvglRgb565A8Bin(bin4x2, sizeof(bin4x2), binfo, err, sizeof(err))) return false;

    std::puts("[PASS] NGA1/BIN validation, path safety, overflow, timing, EOF & CRC32 negative tests");
    return true;
}

bool TestNativeLvglAlpha4x2(lv_display_t* disp, TestFb& fb) {
    uint8_t raw[12 + 24]{};
    raw[0] = 0x19; raw[1] = 0x14;
    uint16_t w = 4, h = 2, s = 8;
    std::memcpy(raw + 4, &w, 2);
    std::memcpy(raw + 6, &h, 2);
    std::memcpy(raw + 8, &s, 2);
    const uint16_t colors[8] = {0x36FF, 0xFDA5, 0xFAF1, 0x2F33, 0x36FF, 0xFDA5, 0xFAF1, 0xF7DF};
    const uint8_t alphas[8]  = {0, 64, 128, 192, 255, 192, 128, 64};
    std::memcpy(raw + 12, colors, sizeof(colors));
    std::memcpy(raw + 28, alphas, sizeof(alphas));

    lv_image_dsc_t dsc{};
    dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
    dsc.header.w = 4;
    dsc.header.h = 2;
    dsc.header.stride = 8;
    dsc.data_size = 24;
    dsc.data = raw + 12;

    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_t* img = lv_image_create(scr);
    lv_obj_set_pos(img, 0, 0);
    lv_image_set_src(img, &dsc);

    const uint32_t bgs[2] = {0x000000U, 0x204080U};
    for (uint32_t hex : bgs) {
        lv_obj_set_style_bg_color(scr, lv_color_hex(hex), 0);
        lv_obj_invalidate(scr);
        lv_refr_now(disp);
        const uint16_t bg565 = Rgb565((hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF);
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 4; ++x) {
                const int idx = y * 4 + x;
                const uint16_t actual = fb.px[static_cast<size_t>(y) * fb.w + x];
                const uint16_t exp = ExpectedBlend(colors[idx], alphas[idx], bg565);
                if (!Close565(actual, exp, 1)) return false;
            }
        }
    }
    lv_obj_clean(scr);
    std::puts("[PASS] Native LVGL 9.5 4x2 RGB565A8 alpha blend on #000000 and #204080 (16/16)");
    return true;
}

bool TestP3DirectorMockAndPoseMixer(lv_display_t* /*disp*/) {
    using namespace deskbot;
    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(scr);
    DeskbotEyes eyes;
    EyesConfig cfg{};
    cfg.enable_auto_blink = false;
    cfg.enable_idle_saccade = false;
    if (!eyes.Init(scr, cfg)) return false;

    // Pose overlay clamping & monotonic blend check
    EyePoseOverlayV2 ov{};
    ov.active = true;
    ov.weight = 1.0f;
    ov.lower_lid_bias = 0.99f; // must clamp to 0.45
    eyes.SetPoseOverlayV2(ov, 100U);
    for (int i = 0; i < 6; ++i) eyes.Tick(25U);
    if (eyes.GetPoseOverlayV2Weight() < 0.99f) return false;
    if (eyes.GetPoseOverlayV2().lower_lid_bias > 0.451f) return false;
    eyes.ClearPoseOverlayV2(100U);
    for (int i = 0; i < 6; ++i) eyes.Tick(25U);
    if (eyes.GetPoseOverlayV2Weight() > 0.01f) return false;

    MockPropAdapter mock;
    GraphicsV2Director dir;
    dir.Init(&eyes, &mock);
    dir.RegisterBuiltinPilotTimelines();

    // Default MUST be OFF
    if (dir.IsEnabled()) return false;
    if (dir.RequestPlay(V2SceneId::kArtStudio, 0U)) return false;

    // Enable, play, duplicate play, preemption by voice listening/barge-in, stale async callback
    dir.SetEnabled(true, 100U);
    if (!dir.RequestPlay(V2SceneId::kArtStudio, 100U)) return false;
    const uint32_t g1 = dir.Generation();
    if (!dir.RequestPlay(V2SceneId::kArtStudio, 120U)) return false; // duplicate ignored
    if (dir.Generation() != g1) return false;

    dir.Tick(250U);
    if (dir.Status().state != V2DirectorState::kPlaying) return false;
    if (!dir.OnAsyncPropReady(g1, true)) return false;

    // Voice barge-in preempts immediately and invalidates g1
    dir.EnqueueEvent(V2EventType::kBargeIn, V2SceneId::kNone, 300U);
    if (dir.IsActive()) return false;
    if (dir.OnAsyncPropReady(g1, true)) return false; // stale MUST be ignored
    if (dir.Status().stale_callbacks_ignored != 1U) return false;

    // Open failure falls back cleanly
    mock.fail_open = true;
    dir.RequestPlay(V2SceneId::kCoffee, 400U);
    if (dir.Status().state != V2DirectorState::kFallback) return false;
    dir.Tick(420U);
    if (dir.Status().state != V2DirectorState::kIdle) return false;
    mock.fail_open = false;

    // Loop & non-loop completion + 120 rapid switches
    dir.RequestPlay(V2SceneId::kWorkout, 500U, false);
    dir.Tick(5500U); // past 4600ms duration
    if (dir.IsActive() || dir.Status().transitions_completed != 1U) return false;

    const V2SceneId order[3] = {V2SceneId::kArtStudio, V2SceneId::kCoffee, V2SceneId::kWorkout};
    for (int i = 0; i < 120; ++i) {
        dir.RequestPlay(order[i % 3], 6000U + static_cast<uint32_t>(i * 60), false);
        dir.Tick(6030U + static_cast<uint32_t>(i * 60));
    }
    // Disable cleanly mid-scene
    dir.SetEnabled(false, 20000U);
    if (dir.IsActive() || dir.Status().source_mode != V2SourceMode::kLegacy) return false;

    lv_obj_clean(scr);
    std::puts("[PASS] P3 EyePoseOverlayV2 + Director mock tests (OFF default, barge-in, stale token, fallback, 120 switches)");
    return true;
}

bool TestP4BundleAndConcurrentStress(const std::filesystem::path& bundle_dir, lv_display_t* disp) {
    using namespace deskbot;
    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    {
        DeskbotEyes eyes;
        EyesConfig cfg{};
        cfg.enable_auto_blink = false;
        cfg.enable_idle_saccade = false;
        if (!eyes.Init(scr, cfg)) return false;

        // Missing pack test -> clean fallback (NOT active, never crashes)
        GraphicsV2Runtime rt;
        if (!rt.Init(&eyes, "/tmp/nonexistent_v2_pack_xyz")) return false;
        rt.SetEnabled(true, 0U);
        rt.Play(V2SceneId::kArtStudio, 10U);
        if (rt.IsActive() || rt.Status().state != V2DirectorState::kFallback) {
            std::fprintf(stderr, "[FAIL] Expected fallback on missing pack, got state=%d\n", static_cast<int>(rt.Status().state));
            return false;
        }
        rt.SetEnabled(false, 20U);

        // Valid pilot pack + concurrent synthetic audio workload + 105 rapid real-file transitions
        rt.SetPackRoot(bundle_dir.c_str());
        rt.SetEnabled(true, 100U);
        if (!rt.Compositor().IsPackLoaded()) {
            std::fprintf(stderr, "[FAIL] Could not load pilot manifest from %s: %s\n",
                         bundle_dir.c_str(), rt.Compositor().LastError());
            return false;
        }

        std::atomic<bool> stop_audio{false};
        std::atomic<uint32_t> audio_ticks{0};
        std::thread audio_thr([&]() {
            while (!stop_audio.load(std::memory_order_acquire)) {
                audio_ticks.fetch_add(1U, std::memory_order_relaxed);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        });

        const V2SceneId scenes[3] = {V2SceneId::kArtStudio, V2SceneId::kCoffee, V2SceneId::kWorkout};
        uint32_t now_ms = 200U;
        for (int i = 0; i < 105; ++i) {
            if (!rt.Play(scenes[i % 3], now_ms, false)) {
                std::fprintf(stderr, "[FAIL] Real Play failed at iter %d: %s\n", i, rt.Status().last_error);
                stop_audio.store(true);
                audio_thr.join();
                return false;
            }
            for (int step = 0; step < 3; ++step) {
                now_ms += 33U;
                rt.Tick(now_ms);
                eyes.Tick(33U);
                lv_refr_now(disp);
            }
        }
        rt.Stop(now_ms + 33U, "stress_done");
        rt.SetEnabled(false, now_ms + 66U);
        stop_audio.store(true);
        audio_thr.join();

        std::printf("[PASS] P4 real-pack 105 transitions + concurrent audio thread (%u ticks): %s\n",
                    audio_ticks.load(), rt.StatusJson().c_str());
    }
    lv_obj_clean(scr);
    return true;
}

int RenderRuntimePreviews(const std::filesystem::path& bundle_dir,
                          const std::filesystem::path& out_dir,
                          lv_display_t* disp,
                          TestFb& fb) {
    using namespace deskbot;
    std::filesystem::create_directories(out_dir);
    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    DeskbotEyes eyes;
    EyesConfig cfg{};
    cfg.enable_auto_blink = false;
    cfg.enable_idle_saccade = false;
    cfg.enable_kawaii_face = false;
    if (!eyes.Init(scr, cfg)) return 1;
    eyes.ApplyEyeTheme(GetBuiltinEyeTheme("emo_classic"));

    GraphicsV2Runtime rt;
    if (!rt.Init(&eyes, bundle_dir.c_str())) return 2;
    rt.SetSyncPrimeForTests(false);
    rt.SetEnabled(true, 0U);
    if (!rt.Compositor().IsPackLoaded()) {
        std::fprintf(stderr, "[FAIL] Manifest load failed: %s\n", rt.Compositor().LastError());
        return 3;
    }

    const struct { V2SceneId id; const char* name; uint32_t dur_ms; uint32_t hero_ms; } list[] = {
        {V2SceneId::kArtStudio, "art_studio", 4800U, 1350U},
        {V2SceneId::kCoffee,    "coffee",     4200U, 2100U},
        {V2SceneId::kWorkout,   "workout",    4600U, 2100U},
    };
    std::vector<uint8_t> rgb24(static_cast<size_t>(kW) * kH * 3U);
    uint32_t base_ms = 100U;

    for (const auto& sc : list) {
        for (int w = 0; w < 12; ++w) eyes.Tick(50U);
        eyes.SetEmotion(EmotionId::kNeutral);
        const std::filesystem::path raw_path = out_dir / (std::string(sc.name) + "_runtime.rgb24");
        std::ofstream raw_out(raw_path, std::ios::binary);
        if (!raw_out) return 4;
        if (!rt.Play(sc.id, base_ms, false)) return 5;
        // Let background NGA1 reader prefill slots
        std::this_thread::sleep_for(std::chrono::milliseconds(40));

        const uint32_t fps = 30U;
        const uint32_t n_frames = (sc.dur_ms * fps) / 1000U;
        uint32_t max_r_all = 0U;
        uint32_t out_frames = 0U;
        bool hero_saved = false;

        for (uint32_t f = 0; f < n_frames; ++f) {
            const uint32_t el = (f * 1000U) / fps;
            const uint32_t now = base_ms + el;
            rt.Tick(now);
            eyes.Tick(33U);
            lv_refr_now(disp);
            // Allow background worker to pull next frame cleanly
            std::this_thread::sleep_for(std::chrono::milliseconds(6));

            uint32_t fr_max_r_sq = 0U;
            for (int y = 0; y < kH; ++y) {
                for (int x = 0; x < kW; ++x) {
                    const size_t idx = static_cast<size_t>(y) * kW + x;
                    const float dx = x - 232.5f;
                    const float dy = y - 232.5f;
                    const float dist = std::sqrt(dx * dx + dy * dy);
                    if (dist > 232.5f) {
                        rgb24[idx * 3 + 0] = 10;
                        rgb24[idx * 3 + 1] = 14;
                        rgb24[idx * 3 + 2] = 18;
                    } else if (dist > 230.5f) {
                        rgb24[idx * 3 + 0] = 34;
                        rgb24[idx * 3 + 1] = 52;
                        rgb24[idx * 3 + 2] = 64;
                    } else {
                        const uint16_t px = fb.px[idx];
                        rgb24[idx * 3 + 0] = R5To8(px);
                        rgb24[idx * 3 + 1] = G6To8(px);
                        rgb24[idx * 3 + 2] = B5To8(px);
                        if (px != 0U) {
                            const uint32_t rsq = static_cast<uint32_t>(dx * dx + dy * dy);
                            if (rsq > fr_max_r_sq) fr_max_r_sq = rsq;
                        }
                    }
                }
            }
            const uint32_t fr_r = static_cast<uint32_t>(std::lround(std::sqrt(static_cast<double>(fr_max_r_sq))));
            if (fr_r > max_r_all) max_r_all = fr_r;
            if (fr_r > 200U) out_frames++;
            raw_out.write(reinterpret_cast<const char*>(rgb24.data()), static_cast<std::streamsize>(rgb24.size()));

            if (!hero_saved && el >= sc.hero_ms) {
                const std::filesystem::path h_path = out_dir / (std::string(sc.name) + "_runtime_hero.rgb24");
                std::ofstream ho(h_path, std::ios::binary);
                ho.write(reinterpret_cast<const char*>(rgb24.data()), static_cast<std::streamsize>(rgb24.size()));
                hero_saved = true;
            }
        }
        std::printf("[PASS] Runtime preview %s: %u frames @ 30fps maxR=%upx out200=%u | %s\n",
                    sc.name, n_frames, max_r_all, out_frames, rt.StatusJson().c_str());
        base_ms += sc.dur_ms + 500U;
    }
    rt.SetEnabled(false, base_ms);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    lv_init();
    TestFb fb{kW, kH, std::vector<uint16_t>(static_cast<size_t>(kW) * kH, 0)};
    static uint16_t draw_buf[kW * kH]{};
    lv_display_t* disp = lv_display_create(kW, kH);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, draw_buf, nullptr, sizeof(draw_buf), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_user_data(disp, &fb);
    lv_display_set_flush_cb(disp, FlushFb);

    if (argc == 4 && std::strcmp(argv[1], "--render-previews") == 0) {
        return RenderRuntimePreviews(argv[2], argv[3], disp, fb);
    }

    if (!TestNga1ValidationAndNegativeCases()) return 1;
    if (!TestNativeLvglAlpha4x2(disp, fb)) return 2;
    if (!TestP3DirectorMockAndPoseMixer(disp)) return 3;

    if (argc >= 3 && std::strcmp(argv[1], "--bundle") == 0) {
        if (!TestP4BundleAndConcurrentStress(argv[2], disp)) return 4;
    }
    std::puts("[ALL PASS] deskbot_graphics_v2_test");
    return 0;
}
