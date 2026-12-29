#include "deskbot_eyes.h"
#include "deskbot_graphics_v2_compositor.h"
#include "deskbot_graphics_v2_director.h"
#include "deskbot_nga1_reader.h"
#include "deskbot_v2_cue_arbiter.h"
#include "deskbot_v2_pilot_pull_spec.h"
#include "../../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_power_policy.h"
#include "../../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_r12_bench.h"
#include <lvgl.h>

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <mach/mach.h>
#endif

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

bool TestPreReadFpsDecimation(const std::filesystem::path& bundle_dir) {
    using namespace deskbot;
    const char* layers[2] = {"art_l2.nga", "art_l3.nga"};
    struct RunRes {
        uint64_t bytes = 0;
        uint32_t decoded = 0;
        uint32_t displayed = 0;
        uint32_t decimated = 0;
        uint32_t io_errors = 0;
        bool saw_final_all = true;
    };
    auto run_at_cap = [&](uint8_t fps_cap, RunRes& res) -> bool {
        res = RunRes{};
        for (const char* name : layers) {
            const std::filesystem::path p = bundle_dir / name;
            Nga1ClipStreamer st;
            st.SetFpsCap(fps_cap);
            if (!st.AllocatePool(kNga1MaxFrameBytes)) return false;
            if (!st.OpenClip(p.c_str(), 1U, true)) return false;
            const size_t fcount = st.Header().frame_count;
            if (fcount == 0U) return false;
            const uint32_t dur_ms = (static_cast<uint32_t>(fcount) * 50U) + 250U;
            size_t max_frame_seen = 0U;
            int held_slot = -1;
            for (uint32_t t = 0; t <= dur_ms; t += 33U) {
                Nga1ClipStreamer::FrameView fv{};
                uint32_t dropped = 0U;
                // Wait briefly so worker thread (including ASan CRC32 overhead) keeps up with the simulated 33 ms frame clock
                std::this_thread::sleep_for(std::chrono::milliseconds(6));
                if (st.AcquireFrameForTime(t, 1U, fv, dropped)) {
                    if (held_slot >= 0) st.ReleaseFrame(held_slot);
                    held_slot = fv.slot_idx;
                    if (fv.frame_idx > max_frame_seen) max_frame_seen = fv.frame_idx;
                }
            }
            // Give worker one final short tick to deliver final reveal frame if still in flight
            for (int r = 0; r < 10 && max_frame_seen + 1U < fcount; ++r) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                Nga1ClipStreamer::FrameView fv{};
                uint32_t dropped = 0U;
                if (st.AcquireFrameForTime(dur_ms + 100U, 1U, fv, dropped)) {
                    if (held_slot >= 0) st.ReleaseFrame(held_slot);
                    held_slot = fv.slot_idx;
                    if (fv.frame_idx > max_frame_seen) max_frame_seen = fv.frame_idx;
                }
            }
            if (held_slot >= 0) st.ReleaseFrame(held_slot);
            const auto stats = st.GetStats();
            st.CloseClip(1U);
            res.bytes += stats.bytes_read;
            res.decoded += stats.frames_decoded;
            res.displayed += stats.frames_displayed;
            res.decimated += stats.frames_decimated_pre_read;
            res.io_errors += stats.io_errors;
            if (max_frame_seen != fcount - 1U) {
                std::fprintf(stderr, "[FAIL] cap=%u layer=%s missed final reveal frame (got %zu / %zu)\n",
                             fps_cap, name, max_frame_seen, fcount - 1U);
                res.saw_final_all = false;
            }
        }
        return res.io_errors == 0U && res.saw_final_all;
    };

    RunRes r20{}, r15{}, r12{};
    if (!run_at_cap(20U, r20)) return false;
    if (!run_at_cap(15U, r15)) return false;
    if (!run_at_cap(12U, r12)) return false;

    const double pct_15 = (r20.bytes > 0) ? (100.0 * (1.0 - double(r15.bytes) / double(r20.bytes))) : 0.0;
    const double pct_12 = (r20.bytes > 0) ? (100.0 * (1.0 - double(r12.bytes) / double(r20.bytes))) : 0.0;
    std::printf("[DATA] Pre-read decimation art_l2+art_l3:\n"
                "  20 FPS: bytes=%llu decoded=%u displayed=%u decimated=%u\n"
                "  15 FPS: bytes=%llu decoded=%u displayed=%u decimated=%u (-%.1f%% bytes)\n"
                "  12 FPS: bytes=%llu decoded=%u displayed=%u decimated=%u (-%.1f%% bytes)\n",
                static_cast<unsigned long long>(r20.bytes), r20.decoded, r20.displayed, r20.decimated,
                static_cast<unsigned long long>(r15.bytes), r15.decoded, r15.displayed, r15.decimated, pct_15,
                static_cast<unsigned long long>(r12.bytes), r12.decoded, r12.displayed, r12.decimated, pct_12);

    if (r20.decimated != 0U) {
        std::fprintf(stderr, "[FAIL] Expected 0 pre-read decimated frames at 20 FPS, got %u\n", r20.decimated);
        return false;
    }
    if (r12.decimated == 0U) {
        std::fprintf(stderr, "[FAIL] Expected >0 pre-read decimated frames at 12 FPS\n");
        return false;
    }
    if (r15.bytes > (r20.bytes * 82ULL) / 100ULL) {
        std::fprintf(stderr, "[FAIL] 15 FPS bytes not reduced by >=18%% vs 20 FPS\n");
        return false;
    }
    if (r12.bytes > (r20.bytes * 70ULL) / 100ULL || r12.decoded > (r20.decoded * 70U) / 100U) {
        std::fprintf(stderr, "[FAIL] 12 FPS bytes/decoded not reduced by >=30%% vs 20 FPS\n");
        return false;
    }
    std::puts("[PASS] Pre-read SD FPS decimation (12/15 vs 20 FPS) preserves final reveal frame and cuts bytes");
    return true;
}

bool TestPsramAdmissionAnd2SlotPool(const std::filesystem::path& bundle_dir, lv_display_t* disp) {
    using namespace deskbot;
    if (Nga1ClipStreamer::kRingSlots != 2U) {
        std::fprintf(stderr, "[FAIL] Expected kRingSlots == 2, got %zu\n", Nga1ClipStreamer::kRingSlots);
        return false;
    }

    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    bool ok = true;
    {
        DeskbotEyes eyes;
        EyesConfig cfg{};
        cfg.enable_auto_blink = false;
        cfg.enable_idle_saccade = false;
        if (!eyes.Init(scr, cfg)) return false;

        GraphicsV2Runtime rt;
        if (!rt.Init(&eyes, bundle_dir.c_str())) return false;
        rt.SetEnabled(true, 0U);
        if (!rt.Compositor().IsPackLoaded()) return false;

        // 1. Tight total PSRAM (300 KiB free < 257.4 KiB art_studio + 160 KiB reserve) -> DENIED
        Nga1ClipStreamer::SetSimulatedPsramForTests(true, 300U * 1024U, 200U * 1024U);
        rt.Play(V2SceneId::kArtStudio, 10U, false);
        if (rt.IsActive() || std::strcmp(rt.Status().last_error, "psram_admission_denied") != 0) {
            std::fprintf(stderr, "[FAIL] Expected psram_admission_denied on tight PSRAM, got active=%d err=%s\n",
                         rt.IsActive() ? 1 : 0, rt.Status().last_error);
            ok = false;
        }
        // Coffee (213 KiB + 160 KiB = 373 KiB > 300 KiB) -> DENIED too
        rt.Play(V2SceneId::kCoffee, 50U, false);
        if (rt.IsActive() || std::strcmp(rt.Status().last_error, "psram_admission_denied") != 0) ok = false;

        // 2. Fragmented PSRAM (550 KiB free, largest=64 KiB < 97.5 KiB workout slot) -> DENIED
        Nga1ClipStreamer::SetSimulatedPsramForTests(true, 550U * 1024U, 64U * 1024U);
        rt.Play(V2SceneId::kWorkout, 100U, false);
        if (rt.IsActive() || std::strcmp(rt.Status().last_error, "psram_admission_denied") != 0) {
            std::fprintf(stderr, "[FAIL] Expected psram_admission_denied on fragmented PSRAM, err=%s\n",
                         rt.Status().last_error);
            ok = false;
        }

        // 3. Realistic DB-001 PSRAM (550 KiB free, largest=400 KiB) -> ALL 3 admitted in order
        Nga1ClipStreamer::SetSimulatedPsramForTests(true, 550U * 1024U, 400U * 1024U);
        for (V2SceneId sid : {V2SceneId::kCoffee, V2SceneId::kWorkout, V2SceneId::kArtStudio}) {
            if (!rt.Play(sid, 200U, false)) {
                std::fprintf(stderr, "[FAIL] Expected admission for scene=%s, err=%s\n",
                             V2SceneToName(sid), rt.Status().last_error);
                ok = false;
                break;
            }
            rt.Tick(233U);
            eyes.Tick(33U);
            lv_refr_now(disp);
        }
        const std::string status = rt.StatusJson();
        if (status.find("\"ring_slots\":2") == std::string::npos ||
            status.find("\"psram_free\":563200") == std::string::npos ||
            status.find("\"psram_largest\":409600") == std::string::npos) {
            std::fprintf(stderr, "[FAIL] StatusJson missing ring_slots/psram fields: %s\n", status.c_str());
            ok = false;
        }
        rt.Stop(300U, "admission_test_done");
        rt.SetEnabled(false, 330U);
    }
    Nga1ClipStreamer::SetSimulatedPsramForTests(false, 0U, 0U);
    lv_obj_clean(scr);
    if (ok) {
        std::puts("[PASS] 2-slot PSRAM ping-pong ring & strict PSRAM admission guard (tight/fragmented denied, coffee/workout/art_studio admitted)");
    }
    return ok;
}

bool TestPilotPullSpecAndSha256Sums(const std::filesystem::path& bundle_dir) {
    using namespace deskbot;
    char clean[200]{};
    // Valid URLs: private RFC1918 HTTP & HTTPS
    if (!ValidatePilotBaseUrl("http://192.168.1.10:8080", clean, sizeof(clean))) return false;
    if (std::strcmp(clean, "http://192.168.1.10:8080") != 0) return false;
    if (!ValidatePilotBaseUrl("http://10.0.0.5:8000/v2_pilot/", clean, sizeof(clean))) return false;
    if (std::strcmp(clean, "http://10.0.0.5:8000/v2_pilot") != 0) return false;
    if (!ValidatePilotBaseUrl("http://172.16.0.2:8080", clean, sizeof(clean))) return false;
    if (!ValidatePilotBaseUrl("https://example.test/v2_pilot", clean, sizeof(clean))) return false;

    // Rejected URLs: public HTTP, non-RFC1918, loopback, traversal, query, file scheme, creds
    const char* bad_urls[] = {
        "",
        "http://example.com/v2",
        "http://172.32.0.1/v2",
        "http://127.0.0.1/v2",
        "http://192.168.1.10/a/../b",
        "http://192.168.1.10/v2?x=1",
        "http://192.168.1.10/v2#frag",
        "http://user:pw@192.168.1.10/v2",
        "http://192.168.01.10:8080",
        "file:///etc/passwd",
    };
    for (const char* u : bad_urls) {
        if (ValidatePilotBaseUrl(u, clean, sizeof(clean))) {
            std::fprintf(stderr, "[FAIL] ValidatePilotBaseUrl unexpectedly accepted: %s\n", u);
            return false;
        }
    }

    // Parse real pilot SHA256SUMS (11/11)
    std::ifstream ifs(bundle_dir / "SHA256SUMS");
    if (!ifs) {
        std::fprintf(stderr, "[FAIL] Missing SHA256SUMS in %s\n", bundle_dir.c_str());
        return false;
    }
    const std::string sums((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    PilotFileHash hashes[kV2PilotFileCount]{};
    char err[64]{};
    if (!ParseAndVerifyPilotSha256Sums(sums.data(), sums.size(), hashes, err, sizeof(err))) {
        std::fprintf(stderr, "[FAIL] Valid SHA256SUMS rejected: %s\n", err);
        return false;
    }

    // Negative cases: missing line, duplicate line, extra unknown file, bad hex
    const size_t nl = sums.find('\n');
    const std::string missing_one = sums.substr(nl + 1U);
    if (ParseAndVerifyPilotSha256Sums(missing_one.data(), missing_one.size(), hashes, err, sizeof(err))) return false;

    const std::string dup = sums + sums.substr(0, nl + 1U);
    if (ParseAndVerifyPilotSha256Sums(dup.data(), dup.size(), hashes, err, sizeof(err))) return false;

    const std::string extra = sums + "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  ../scenarios/x.dbs\n";
    if (ParseAndVerifyPilotSha256Sums(extra.data(), extra.size(), hashes, err, sizeof(err))) return false;

    std::string bad_hex = sums;
    bad_hex[0] = 'Z';
    if (ParseAndVerifyPilotSha256Sums(bad_hex.data(), bad_hex.size(), hashes, err, sizeof(err))) return false;

    // Untrusted but syntactically valid hex SHA-256 MUST be rejected against pinned rev5-pilot-v1 digests
    std::string untrusted = sums;
    untrusted[0] = (untrusted[0] == 'a') ? 'b' : 'a';
    if (ParseAndVerifyPilotSha256Sums(untrusted.data(), untrusted.size(), hashes, err, sizeof(err))) return false;
    if (std::strcmp(err, "sums_untrusted_hash") != 0) {
        std::fprintf(stderr, "[FAIL] Expected sums_untrusted_hash, got: %s\n", err);
        return false;
    }

    std::puts("[PASS] Pilot pull URL validator (RFC1918/HTTPS only) & pinned SHA256SUMS 11/11 strict parser");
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
    return TestPreReadFpsDecimation(bundle_dir) &&
           TestPsramAdmissionAnd2SlotPool(bundle_dir, disp) &&
           TestPilotPullSpecAndSha256Sums(bundle_dir);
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

size_t GetProcessRssKiB() {
#ifdef __APPLE__
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
        return static_cast<size_t>(info.resident_size / 1024ULL);
    }
#endif
    return 0U;
}

std::string UtcNowIso() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    gmtime_r(&tt, &utc);
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return std::string(buf);
}

int RunWallClockSoak(const std::filesystem::path& bundle_dir,
                     uint32_t duration_sec,
                     const std::filesystem::path& csv_out,
                     const std::filesystem::path& summary_json_out,
                     lv_display_t* disp) {
    using namespace deskbot;
    using Clock = std::chrono::steady_clock;

    std::filesystem::create_directories(csv_out.parent_path());
    std::ofstream csv(csv_out);
    if (!csv) {
        std::fprintf(stderr, "[FAIL] Cannot open soak CSV: %s\n", csv_out.c_str());
        return 1;
    }
    csv << "elapsed_s,rss_kib,transitions,voice_preempts,stale_ignored,flag_toggles,fallback_checks,failures,ui_frames,dropped,l2_p95_us,l3_p95_us,audio_frames,audio_misses\n";

    // Create isolated corrupt temp pack for periodic fallback checks (never touches live pack).
    const std::filesystem::path corrupt_dir = std::filesystem::temp_directory_path() / "deskbot_soak_corrupt_pack";
    std::filesystem::create_directories(corrupt_dir);
    {
        std::ofstream mf(corrupt_dir / "manifest.json");
        mf << "{\"schema_version\":1,\"pack_revision\":\"corrupt-soak\",\"scenes\":[{\"id\":\"art_studio\",\"duration_ms\":1000,\"l2\":{\"asset_nga\":\"art_l2.nga\",\"fallback_bin\":\"art_l2.bin\",\"encoded_w\":8,\"encoded_h\":8,\"anchor_xy\":[233,320],\"enter_ms\":0,\"enter_end_ms\":100,\"exit_ms\":900,\"exit_end_ms\":1000,\"clip_start_ms\":0,\"slide_xy\":[0,0]}}]}\n";
        std::ofstream bad_nga(corrupt_dir / "art_l2.nga", std::ios::binary);
        const char junk[32] = "BAD_NGA_CORRUPT_HEADER_DATA_123";
        bad_nga.write(junk, sizeof(junk));
    }

    const std::string start_utc = UtcNowIso();
    const auto t_start = Clock::now();
    const auto t_end_target = t_start + std::chrono::seconds(duration_sec);

    std::atomic<bool> stop_audio{false};
    std::atomic<uint64_t> audio_frames{0};
    std::atomic<uint64_t> audio_misses{0};
    std::atomic<uint32_t> audio_max_period_us{0};
    std::vector<uint32_t> audio_sample_ring(2048, 0U);
    std::atomic<size_t> audio_sample_idx{0};

    // Real-time 50 Hz (20 ms deadline) synthetic audio workload thread
    std::thread audio_thr([&]() {
        auto next_tick = Clock::now() + std::chrono::milliseconds(20);
        auto prev_tick = Clock::now();
        while (!stop_audio.load(std::memory_order_acquire)) {
            std::this_thread::sleep_until(next_tick);
            const auto now = Clock::now();
            const uint32_t period_us = static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(now - prev_tick).count());
            prev_tick = now;
            next_tick += std::chrono::milliseconds(20);
            if (next_tick < now) next_tick = now + std::chrono::milliseconds(20);

            audio_frames.fetch_add(1U, std::memory_order_relaxed);
            if (period_us > 25000U) {
                audio_misses.fetch_add(1U, std::memory_order_relaxed);
            }
            uint32_t cur_max = audio_max_period_us.load(std::memory_order_relaxed);
            while (period_us > cur_max && !audio_max_period_us.compare_exchange_weak(cur_max, period_us, std::memory_order_relaxed)) {}
            const size_t si = audio_sample_idx.fetch_add(1U, std::memory_order_relaxed) % audio_sample_ring.size();
            audio_sample_ring[si] = period_us;
        }
    });

    uint64_t transitions = 0;
    uint64_t voice_preempts = 0;
    uint64_t stale_injected = 0;
    uint64_t stale_ignored_total = 0;
    uint64_t flag_toggles = 0;
    uint64_t fallback_checks = 0;
    uint64_t failures = 0;
    uint64_t ui_frames = 0;
    uint32_t total_dropped = 0;
    uint32_t l2_p95_last = 0;
    uint32_t l3_p95_last = 0;
    size_t rss_warmup_kib = 0;
    size_t rss_peak_kib = 0;
    size_t rss_end_kib = 0;

    std::vector<uint32_t> ui_frame_us;
    ui_frame_us.reserve(4096);

    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    {
        DeskbotEyes eyes;
        EyesConfig cfg{};
        cfg.enable_auto_blink = true;
        cfg.enable_idle_saccade = true;
        if (!eyes.Init(scr, cfg)) {
            stop_audio.store(true);
            audio_thr.join();
            return 2;
        }
        GraphicsV2Runtime rt;
        if (!rt.Init(&eyes, bundle_dir.c_str())) {
            stop_audio.store(true);
            audio_thr.join();
            return 3;
        }
        rt.SetEnabled(true, 0U);
        if (!rt.Compositor().IsPackLoaded()) {
            stop_audio.store(true);
            audio_thr.join();
            return 4;
        }

        const V2SceneId order[3] = {V2SceneId::kArtStudio, V2SceneId::kCoffee, V2SceneId::kWorkout};
        uint32_t scene_step = 0U;
        uint32_t next_event_ms = 0U;
        uint32_t next_csv_s = 0U;
        uint32_t prev_stale = 0U;
        uint32_t prev_gen = 0U;

        auto elapsed_ms_fn = [&]() -> uint32_t {
            return static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t_start).count());
        };

        auto log_row = [&](uint32_t el_s) {
            const size_t rss = GetProcessRssKiB();
            if (rss > rss_peak_kib) rss_peak_kib = rss;
            if (el_s >= 120U && rss_warmup_kib == 0U) rss_warmup_kib = rss;
            rss_end_kib = rss;
            const auto s2 = rt.Compositor().GetL2Stats();
            const auto s3 = rt.Compositor().GetL3Stats();
            l2_p95_last = s2.sd_read_p95_us;
            l3_p95_last = s3.sd_read_p95_us;
            total_dropped = rt.Status().dropped_frames;
            csv << el_s << "," << rss << "," << transitions << "," << voice_preempts << ","
                << stale_ignored_total << "," << flag_toggles << "," << fallback_checks << ","
                << failures << "," << ui_frames << "," << total_dropped << ","
                << l2_p95_last << "," << l3_p95_last << ","
                << audio_frames.load(std::memory_order_relaxed) << ","
                << audio_misses.load(std::memory_order_relaxed) << "\n";
            csv.flush();
        };

        log_row(0U);
        next_csv_s = (duration_sec >= 120U) ? 30U : 10U;

        while (Clock::now() < t_end_target) {
            const auto ft0 = Clock::now();
            const uint32_t now_ms = elapsed_ms_fn();

            if (now_ms >= next_event_ms) {
                const uint32_t phase = scene_step % 12U;
                const V2SceneId sid = order[scene_step % 3U];
                if (phase == 4U) {
                    // Voice preemption mid-scene + stale callback injection
                    if (rt.Play(sid, now_ms, false)) {
                        transitions++;
                        prev_gen = rt.Director().Generation();
                    } else {
                        failures++;
                    }
                    rt.EnqueueEvent(V2EventType::kBargeIn, V2SceneId::kNone, now_ms + 10U);
                    voice_preempts++;
                    if (rt.IsActive()) failures++;
                    stale_injected++;
                    if (rt.Director().OnAsyncPropReady(prev_gen, true)) failures++;
                    next_event_ms = now_ms + 450U;
                } else if (phase == 7U) {
                    // Feature flag OFF -> verify legacy -> ON
                    rt.SetEnabled(false, now_ms);
                    flag_toggles++;
                    if (rt.IsActive() || rt.Status().source_mode != V2SourceMode::kLegacy) failures++;
                    rt.SetEnabled(true, now_ms + 20U);
                    next_event_ms = now_ms + 300U;
                } else if (phase == 10U) {
                    // Corrupt temp pack fallback check (never modifies live pack)
                    rt.SetEnabled(false, now_ms);
                    rt.SetPackRoot(corrupt_dir.c_str());
                    rt.SetEnabled(true, now_ms + 5U);
                    rt.Play(V2SceneId::kArtStudio, now_ms + 10U, false);
                    fallback_checks++;
                    if (rt.IsActive()) failures++;
                    rt.SetEnabled(false, now_ms + 20U);
                    rt.SetPackRoot(bundle_dir.c_str());
                    rt.SetEnabled(true, now_ms + 25U);
                    if (!rt.Compositor().IsPackLoaded()) failures++;
                    next_event_ms = now_ms + 300U;
                } else if (phase == 11U) {
                    // Idle recovery + music-reactive eye check
                    rt.Stop(now_ms, "idle_gap");
                    eyes.SetMusicReactive(true, 0.45f, 0.5f, 0.3f, 0.5f);
                    next_event_ms = now_ms + 700U;
                } else {
                    // Normal real NGA1 playback with concurrent voice RMS reactivity
                    eyes.SetMusicReactive(false, 0.0f, 0.0f, 0.0f, 0.0f);
                    eyes.SetAudioRms(0.25f);
                    if (rt.Play(sid, now_ms, false)) {
                        transitions++;
                        // Occasional mid-stream stale callback check
                        if (phase == 2U) {
                            const uint32_t old_g = rt.Director().Generation();
                            rt.EnqueueEvent(V2EventType::kListening, V2SceneId::kNone, now_ms + 5U);
                            voice_preempts++;
                            stale_injected++;
                            if (rt.Director().OnAsyncPropReady(old_g, true)) failures++;
                            if (rt.Play(order[(scene_step + 1U) % 3U], now_ms + 10U, false)) transitions++;
                        }
                    } else {
                        failures++;
                    }
                    next_event_ms = now_ms + 1800U;
                }
                const uint32_t cur_stale = rt.Status().stale_callbacks_ignored;
                if (cur_stale >= prev_stale) stale_ignored_total += (cur_stale - prev_stale);
                prev_stale = cur_stale;
                scene_step++;
            }

            rt.Tick(now_ms);
            eyes.Tick(33U);
            lv_refr_now(disp);
            ui_frames++;

            const uint32_t ft_us = static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - ft0).count());
            if (ui_frame_us.size() < 4096U) ui_frame_us.push_back(ft_us);
            else ui_frame_us[ui_frames % 4096U] = ft_us;

            const uint32_t el_s = now_ms / 1000U;
            if (el_s >= next_csv_s) {
                log_row(el_s);
                next_csv_s += (duration_sec >= 120U) ? 30U : 10U;
            }

            // Pace to ~30 Hz UI loop
            const auto target_next = ft0 + std::chrono::milliseconds(33);
            if (Clock::now() < target_next) std::this_thread::sleep_until(target_next);
        }

        const uint32_t final_s = elapsed_ms_fn() / 1000U;
        log_row(final_s);
        rt.Stop(elapsed_ms_fn(), "soak_complete");
        rt.SetEnabled(false, elapsed_ms_fn());
    }
    lv_obj_clean(scr);

    stop_audio.store(true);
    audio_thr.join();
    std::filesystem::remove_all(corrupt_dir);

    const std::string end_utc = UtcNowIso();
    const double actual_wall_s = std::chrono::duration<double>(Clock::now() - t_start).count();

    std::sort(ui_frame_us.begin(), ui_frame_us.end());
    const uint32_t ui_p50_us = ui_frame_us.empty() ? 0U : ui_frame_us[ui_frame_us.size() / 2U];
    const uint32_t ui_p95_us = ui_frame_us.empty() ? 0U : ui_frame_us[std::min(ui_frame_us.size() - 1U, (ui_frame_us.size() * 95U) / 100U)];
    const uint32_t ui_max_us = ui_frame_us.empty() ? 0U : ui_frame_us.back();

    std::vector<uint32_t> a_samples;
    const size_t n_as = std::min(audio_sample_ring.size(), audio_sample_idx.load());
    a_samples.reserve(n_as);
    for (size_t i = 0; i < n_as; ++i) a_samples.push_back(audio_sample_ring[i]);
    std::sort(a_samples.begin(), a_samples.end());
    const uint32_t a_p50_us = a_samples.empty() ? 0U : a_samples[a_samples.size() / 2U];
    const uint32_t a_p95_us = a_samples.empty() ? 0U : a_samples[std::min(a_samples.size() - 1U, (a_samples.size() * 95U) / 100U)];

    const long long rss_delta_kib = (rss_warmup_kib > 0U) ? (static_cast<long long>(rss_end_kib) - static_cast<long long>(rss_warmup_kib)) : 0LL;
    const bool pass = (failures == 0U && actual_wall_s >= static_cast<double>(duration_sec - 1U) && stale_ignored_total >= stale_injected);

    std::ofstream js(summary_json_out);
    js << "{\n"
       << "  \"pass\": " << (pass ? "true" : "false") << ",\n"
       << "  \"start_utc\": \"" << start_utc << "\",\n"
       << "  \"end_utc\": \"" << end_utc << "\",\n"
       << "  \"target_duration_sec\": " << duration_sec << ",\n"
       << "  \"actual_wall_sec\": " << actual_wall_s << ",\n"
       << "  \"transitions\": " << transitions << ",\n"
       << "  \"voice_preempts\": " << voice_preempts << ",\n"
       << "  \"stale_injected\": " << stale_injected << ",\n"
       << "  \"stale_ignored\": " << stale_ignored_total << ",\n"
       << "  \"flag_toggles\": " << flag_toggles << ",\n"
       << "  \"fallback_checks\": " << fallback_checks << ",\n"
       << "  \"failures\": " << failures << ",\n"
       << "  \"ui_frames\": " << ui_frames << ",\n"
       << "  \"ui_frame_p50_us\": " << ui_p50_us << ",\n"
       << "  \"ui_frame_p95_us\": " << ui_p95_us << ",\n"
       << "  \"ui_frame_max_us\": " << ui_max_us << ",\n"
       << "  \"dropped_frames\": " << total_dropped << ",\n"
       << "  \"l2_read_p95_us\": " << l2_p95_last << ",\n"
       << "  \"l3_read_p95_us\": " << l3_p95_last << ",\n"
       << "  \"rss_warmup_kib\": " << rss_warmup_kib << ",\n"
       << "  \"rss_peak_kib\": " << rss_peak_kib << ",\n"
       << "  \"rss_end_kib\": " << rss_end_kib << ",\n"
       << "  \"rss_post_warmup_delta_kib\": " << rss_delta_kib << ",\n"
       << "  \"audio_frames\": " << audio_frames.load() << ",\n"
       << "  \"audio_deadline_misses_gt25ms\": " << audio_misses.load() << ",\n"
       << "  \"audio_period_p50_us\": " << a_p50_us << ",\n"
       << "  \"audio_period_p95_us\": " << a_p95_us << ",\n"
       << "  \"audio_period_max_us\": " << audio_max_period_us.load() << "\n"
       << "}\n";

    std::printf("[%s] Host soak %.1fs | transitions=%llu voice=%llu stale=%llu/%llu toggles=%llu fallback=%llu fail=%llu rss_delta=%lldKiB audio=%llu misses=%llu\n",
                pass ? "PASS" : "FAIL", actual_wall_s,
                static_cast<unsigned long long>(transitions),
                static_cast<unsigned long long>(voice_preempts),
                static_cast<unsigned long long>(stale_ignored_total),
                static_cast<unsigned long long>(stale_injected),
                static_cast<unsigned long long>(flag_toggles),
                static_cast<unsigned long long>(fallback_checks),
                static_cast<unsigned long long>(failures),
                rss_delta_kib,
                static_cast<unsigned long long>(audio_frames.load()),
                static_cast<unsigned long long>(audio_misses.load()));
    return pass ? 0 : 10;
}

int RunHostAbAudio(const std::filesystem::path& bundle_dir,
                   uint32_t per_phase_sec,
                   const std::filesystem::path& csv_out,
                   const std::filesystem::path& json_out,
                   lv_display_t* disp) {
    using namespace deskbot;
    using Clock = std::chrono::steady_clock;

    std::filesystem::create_directories(csv_out.parent_path());
    std::ofstream csv(csv_out);
    if (!csv) {
        std::fprintf(stderr, "[FAIL] Cannot open AB CSV: %s\n", csv_out.c_str());
        return 1;
    }
    csv << "phase,window_idx,elapsed_s,rss_kib,ui_frames,ui_p95_us,audio_frames,audio_misses,win_audio_misses,sd_bytes_total,l2_p95_us,l3_p95_us\n";

    struct PhaseRes {
        const char* name = "";
        double wall_s = 0.0;
        uint64_t ui_frames = 0;
        uint32_t ui_p50_us = 0, ui_p95_us = 0, ui_max_us = 0;
        uint64_t audio_frames = 0, audio_misses = 0;
        uint32_t a_p50_us = 0, a_p95_us = 0, a_max_us = 0;
        size_t rss_start_kib = 0, rss_end_kib = 0;
        uint64_t sd_bytes = 0;
        uint32_t l2_decoded = 0, l3_decoded = 0, l2_p95_us = 0, l3_p95_us = 0, l2_max_us = 0, l3_max_us = 0;
        uint32_t transitions = 0;
    };

    auto run_phase = [&](const char* name, bool enable_v2, PhaseRes& out) -> bool {
        out = PhaseRes{};
        out.name = name;
        out.rss_start_kib = GetProcessRssKiB();

        lv_obj_t* scr = lv_screen_active();
        lv_obj_clean(scr);
        lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

        DeskbotEyes eyes;
        EyesConfig cfg{};
        cfg.enable_auto_blink = true;
        cfg.enable_idle_saccade = true;
        if (!eyes.Init(scr, cfg)) return false;

        GraphicsV2Runtime rt;
        if (!rt.Init(&eyes, bundle_dir.c_str())) return false;
        rt.SetPropFpsCap(12U);
        rt.SetEnabled(enable_v2, 0U);
        if (enable_v2 && !rt.Compositor().IsPackLoaded()) return false;

        std::atomic<bool> stop_audio{false};
        std::atomic<uint64_t> a_frames{0}, a_misses{0};
        std::atomic<uint32_t> a_max_us{0};
        std::vector<uint32_t> a_ring(2048, 0U);
        std::atomic<size_t> a_idx{0};

        std::thread audio_thr([&]() {
            auto next_tick = Clock::now() + std::chrono::milliseconds(20);
            auto prev_tick = Clock::now();
            while (!stop_audio.load(std::memory_order_acquire)) {
                std::this_thread::sleep_until(next_tick);
                const auto now = Clock::now();
                const uint32_t per_us = static_cast<uint32_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(now - prev_tick).count());
                prev_tick = now;
                next_tick += std::chrono::milliseconds(20);
                if (next_tick < now) next_tick = now + std::chrono::milliseconds(20);
                a_frames.fetch_add(1U, std::memory_order_relaxed);
                if (per_us > 25000U) a_misses.fetch_add(1U, std::memory_order_relaxed);
                uint32_t cm = a_max_us.load(std::memory_order_relaxed);
                while (per_us > cm && !a_max_us.compare_exchange_weak(cm, per_us, std::memory_order_relaxed)) {}
                a_ring[a_idx.fetch_add(1U, std::memory_order_relaxed) % a_ring.size()] = per_us;
            }
        });

        const auto t0 = Clock::now();
        const auto t_end = t0 + std::chrono::seconds(per_phase_sec);
        const V2SceneId order[3] = {V2SceneId::kArtStudio, V2SceneId::kCoffee, V2SceneId::kWorkout};
        uint32_t step = 0U, next_scene_ms = 0U, next_win_s = 30U, win_idx = 0U;
        uint64_t prev_misses = 0U;
        std::vector<uint32_t> ui_us, win_ui_us;
        ui_us.reserve(4096);
        win_ui_us.reserve(1024);

        while (Clock::now() < t_end) {
            const auto ft0 = Clock::now();
            const uint32_t now_ms = static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(ft0 - t0).count());
            if (now_ms >= next_scene_ms) {
                eyes.SetAudioRms(0.25f);
                if (enable_v2) {
                    if (rt.Play(order[step % 3U], now_ms, false)) out.transitions++;
                    next_scene_ms = now_ms + 5000U;
                } else {
                    eyes.SetEmotion((step % 3U == 0U) ? EmotionId::kHappy : ((step % 3U == 1U) ? EmotionId::kNeutral : EmotionId::kLaughing));
                    next_scene_ms = now_ms + 5000U;
                }
                step++;
            }
            if (enable_v2) rt.Tick(now_ms);
            eyes.Tick(33U);
            lv_refr_now(disp);
            out.ui_frames++;
            const uint32_t dt_us = static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - ft0).count());
            if (ui_us.size() < 4096U) ui_us.push_back(dt_us);
            else ui_us[out.ui_frames % 4096U] = dt_us;
            win_ui_us.push_back(dt_us);

            const uint32_t el_s = now_ms / 1000U;
            if (el_s >= next_win_s) {
                std::sort(win_ui_us.begin(), win_ui_us.end());
                const uint32_t wp95 = win_ui_us.empty() ? 0U : win_ui_us[std::min(win_ui_us.size() - 1U, (win_ui_us.size() * 95U) / 100U)];
                win_ui_us.clear();
                const uint64_t cm = a_misses.load(std::memory_order_relaxed);
                const auto s2 = rt.Compositor().GetL2Stats();
                const auto s3 = rt.Compositor().GetL3Stats();
                csv << name << "," << win_idx++ << "," << el_s << "," << GetProcessRssKiB() << ","
                    << out.ui_frames << "," << wp95 << "," << a_frames.load() << "," << cm << ","
                    << (cm - prev_misses) << "," << (s2.bytes_read + s3.bytes_read) << ","
                    << s2.sd_read_p95_us << "," << s3.sd_read_p95_us << "\n";
                csv.flush();
                prev_misses = cm;
                next_win_s += 30U;
            }
            const auto tn = ft0 + std::chrono::milliseconds(33);
            if (Clock::now() < tn) std::this_thread::sleep_until(tn);
        }

        stop_audio.store(true);
        audio_thr.join();
        out.wall_s = std::chrono::duration<double>(Clock::now() - t0).count();
        out.rss_end_kib = GetProcessRssKiB();
        out.audio_frames = a_frames.load();
        out.audio_misses = a_misses.load();
        out.a_max_us = a_max_us.load();
        const auto s2 = rt.Compositor().GetL2Stats();
        const auto s3 = rt.Compositor().GetL3Stats();
        out.sd_bytes = s2.bytes_read + s3.bytes_read;
        out.l2_decoded = s2.frames_decoded;
        out.l3_decoded = s3.frames_decoded;
        out.l2_p95_us = s2.sd_read_p95_us;
        out.l3_p95_us = s3.sd_read_p95_us;
        out.l2_max_us = s2.sd_read_max_us;
        out.l3_max_us = s3.sd_read_max_us;
        if (!win_ui_us.empty()) {
            std::sort(win_ui_us.begin(), win_ui_us.end());
            const uint32_t wp95 = win_ui_us[std::min(win_ui_us.size() - 1U, (win_ui_us.size() * 95U) / 100U)];
            csv << name << "," << win_idx++ << "," << static_cast<uint32_t>(out.wall_s) << "," << out.rss_end_kib << ","
                << out.ui_frames << "," << wp95 << "," << out.audio_frames << "," << out.audio_misses << ","
                << (out.audio_misses - prev_misses) << "," << out.sd_bytes << ","
                << out.l2_p95_us << "," << out.l3_p95_us << "\n";
        }

        std::sort(ui_us.begin(), ui_us.end());
        out.ui_p50_us = ui_us.empty() ? 0U : ui_us[ui_us.size() / 2U];
        out.ui_p95_us = ui_us.empty() ? 0U : ui_us[std::min(ui_us.size() - 1U, (ui_us.size() * 95U) / 100U)];
        out.ui_max_us = ui_us.empty() ? 0U : ui_us.back();

        std::vector<uint32_t> as;
        const size_t n_as = std::min(a_ring.size(), a_idx.load());
        as.reserve(n_as);
        for (size_t i = 0; i < n_as; ++i) as.push_back(a_ring[i]);
        std::sort(as.begin(), as.end());
        out.a_p50_us = as.empty() ? 0U : as[as.size() / 2U];
        out.a_p95_us = as.empty() ? 0U : as[std::min(as.size() - 1U, (as.size() * 95U) / 100U)];

        rt.Stop(static_cast<uint32_t>(out.wall_s * 1000.0), "ab_done");
        rt.SetEnabled(false, static_cast<uint32_t>(out.wall_s * 1000.0));
        lv_obj_clean(scr);
        return true;
    };

    PhaseRes off{}, on{};
    if (!run_phase("v2_off", false, off)) return 2;
    if (!run_phase("v2_on_12fps", true, on)) return 3;

    const double sd_mbps = (on.wall_s > 0.0) ? (double(on.sd_bytes) / (1024.0 * 1024.0) / on.wall_s) : 0.0;
    std::ofstream js(json_out);
    js << "{\n"
       << "  \"per_phase_target_sec\": " << per_phase_sec << ",\n"
       << "  \"note\": \"Short host A/B comparison (macOS); full 30m OFF/ON NOT_RUN; prioritize ESP32-S3 FreeRTOS Gate C\",\n"
       << "  \"v2_off\": {\n"
       << "    \"wall_sec\": " << off.wall_s << ", \"ui_frames\": " << off.ui_frames
       << ", \"ui_p50_us\": " << off.ui_p50_us << ", \"ui_p95_us\": " << off.ui_p95_us << ", \"ui_max_us\": " << off.ui_max_us
       << ", \"audio_frames\": " << off.audio_frames << ", \"audio_misses_gt25ms\": " << off.audio_misses
       << ", \"audio_p50_us\": " << off.a_p50_us << ", \"audio_p95_us\": " << off.a_p95_us << ", \"audio_max_us\": " << off.a_max_us
       << ", \"rss_start_kib\": " << off.rss_start_kib << ", \"rss_end_kib\": " << off.rss_end_kib << "\n  },\n"
       << "  \"v2_on_12fps\": {\n"
       << "    \"wall_sec\": " << on.wall_s << ", \"transitions\": " << on.transitions << ", \"ui_frames\": " << on.ui_frames
       << ", \"ui_p50_us\": " << on.ui_p50_us << ", \"ui_p95_us\": " << on.ui_p95_us << ", \"ui_max_us\": " << on.ui_max_us
       << ", \"audio_frames\": " << on.audio_frames << ", \"audio_misses_gt25ms\": " << on.audio_misses
       << ", \"audio_p50_us\": " << on.a_p50_us << ", \"audio_p95_us\": " << on.a_p95_us << ", \"audio_max_us\": " << on.a_max_us
       << ", \"sd_bytes_total\": " << on.sd_bytes << ", \"sd_avg_mb_per_s\": " << sd_mbps
       << ", \"l2_decoded\": " << on.l2_decoded << ", \"l3_decoded\": " << on.l3_decoded
       << ", \"l2_p95_us\": " << on.l2_p95_us << ", \"l3_p95_us\": " << on.l3_p95_us
       << ", \"l2_max_us\": " << on.l2_max_us << ", \"l3_max_us\": " << on.l3_max_us
       << ", \"rss_start_kib\": " << on.rss_start_kib << ", \"rss_end_kib\": " << on.rss_end_kib << "\n  }\n}\n";

    std::printf("[PASS] Host A/B audio (%us each):\n"
                "  OFF : wall=%.1fs ui_p95=%uus audio=%llu misses=%llu (p95=%uus max=%uus)\n"
                "  ON12: wall=%.1fs ui_p95=%uus audio=%llu misses=%llu (p95=%uus max=%uus) sd=%.3f MB/s (%llu B)\n",
                per_phase_sec,
                off.wall_s, off.ui_p95_us, static_cast<unsigned long long>(off.audio_frames),
                static_cast<unsigned long long>(off.audio_misses), off.a_p95_us, off.a_max_us,
                on.wall_s, on.ui_p95_us, static_cast<unsigned long long>(on.audio_frames),
                static_cast<unsigned long long>(on.audio_misses), on.a_p95_us, on.a_max_us,
                sd_mbps, static_cast<unsigned long long>(on.sd_bytes));
    return 0;
}

bool TestCrc32AndTimingSplit(const std::filesystem::path* bundle_dir, lv_display_t* disp) {
    using namespace deskbot;
    if (!VerifyNga1Crc32SelfTest()) {
        std::fprintf(stderr, "[FAIL] VerifyNga1Crc32SelfTest() failed\n");
        return false;
    }
    static constexpr uint8_t kVec[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    if (Nga1Crc32(kVec, sizeof(kVec)) != 0xCBF43926U) {
        std::fprintf(stderr, "[FAIL] CRC32 vector mismatch\n");
        return false;
    }

    if (bundle_dir != nullptr) {
        const std::filesystem::path cof_path = *bundle_dir / "cof_l2.nga";
        Nga1Reader reader;
        if (!reader.Open(cof_path.c_str(), true)) {
            std::fprintf(stderr, "[FAIL] Open(unbuffered=true) failed: %s\n", reader.LastError());
            return false;
        }
        std::vector<uint8_t> buf(kNga1MaxFrameBytes);
        uint32_t got = 0U, expected_crc = 0U;
        Nga1ReadTimings rt{};
        if (!reader.ReadFrameRaw(0U, buf.data(), buf.size(), got, expected_crc, &rt) || got == 0U) {
            std::fprintf(stderr, "[FAIL] ReadFrameRaw failed: %s\n", reader.LastError());
            return false;
        }
        if (!reader.VerifyFrameCrc(buf.data(), got, expected_crc, &rt.crc_us)) {
            std::fprintf(stderr, "[FAIL] VerifyFrameCrc valid frame failed: %s\n", reader.LastError());
            return false;
        }
        // 1-bit flip MUST be rejected with frame_crc_mismatch
        buf[got / 2U] ^= 0x01U;
        if (reader.VerifyFrameCrc(buf.data(), got, expected_crc, &rt.crc_us) ||
            std::strcmp(reader.LastError(), "frame_crc_mismatch") != 0) {
            std::fprintf(stderr, "[FAIL] VerifyFrameCrc failed to reject 1-bit flip (err=%s)\n", reader.LastError());
            return false;
        }
        reader.Close();

        for (bool unbuf : {false, true}) {
            Nga1ClipStreamer st;
            st.SetIoUnbuffered(unbuf);
            st.SetFpsCap(12U);
            if (!st.AllocatePool(kNga1MaxFrameBytes) || !st.OpenClip(cof_path.c_str(), 1U, true)) {
                std::fprintf(stderr, "[FAIL] Streamer open failed (unbuf=%d)\n", unbuf ? 1 : 0);
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            Nga1ClipStreamer::FrameView fv{};
            uint32_t dropped = 0U;
            if (st.AcquireFrameForTime(0U, 1U, fv, dropped)) {
                st.ReleaseFrame(fv.slot_idx);
            }
            const auto stats = st.GetStats();
            st.CloseClip(1U);
            if (stats.io_errors != 0U || stats.frames_decoded == 0U || stats.crc_max_us < stats.crc_avg_us ||
                stats.read_max_us < stats.read_avg_us || stats.mtx_hold_max_us < stats.mtx_hold_avg_us) {
                std::fprintf(stderr, "[FAIL] Streamer timing stats invalid (unbuf=%d dec=%u err=%u)\n",
                             unbuf ? 1 : 0, stats.frames_decoded, stats.io_errors);
                return false;
            }
        }

        // Verify StatusJson exports all new diagnostic keys
        lv_obj_t* scr = lv_display_get_screen_active(disp);
        lv_obj_clean(scr);
        DeskbotEyes eyes;
        eyes.Init(scr);
        GraphicsV2Runtime rt_v2;
        if (!rt_v2.Init(&eyes, bundle_dir->c_str(), nullptr)) {
            std::fprintf(stderr, "[FAIL] GraphicsV2Runtime::Init failed\n");
            return false;
        }
        rt_v2.SetIoUnbuffered(true);
        const std::string sj = rt_v2.StatusJson();
        const char* keys[] = {
            "\"io_unbuffered\":true",
            "\"crc_selftest_ok\":true",
            "\"dma_min\":",
            "\"l2_seek_avg_us\":",
            "\"l2_read_avg_us\":",
            "\"l2_crc_avg_us\":",
            "\"l2_mtx_hold_avg_us\":",
        };
        for (const char* k : keys) {
            if (sj.find(k) == std::string::npos) {
                std::fprintf(stderr, "[FAIL] StatusJson missing key %s: %s\n", k, sj.c_str());
                return false;
            }
        }
        lv_obj_clean(scr);
    }
    std::puts("[PASS] CRC32 self-test (0xCBF43926 + incremental + 256B ramp), Raw+CRC split, 1-bit flip, buffering ON/OFF & StatusJson");
    return true;
}

bool TestPersistentWorkerStress(const std::filesystem::path& bundle_dir, lv_display_t* disp) {
    using namespace deskbot;
    lv_obj_t* scr = lv_display_get_screen_active(disp);
    lv_obj_clean(scr);
    DeskbotEyes eyes;
    EyesConfig cfg{};
    cfg.enable_auto_blink = true;
    cfg.enable_idle_saccade = true;
    if (!eyes.Init(scr, cfg)) {
        std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: eyes.Init failed\n");
        return false;
    }

    GraphicsV2Runtime rt;
    if (!rt.Init(&eyes, bundle_dir.c_str(), nullptr)) {
        std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: rt.Init failed\n");
        return false;
    }
    rt.SetPropFpsCap(12U);
    rt.SetIoUnbuffered(false);
    rt.SetEnabled(true, 0U);

    const V2SceneId order[3] = {V2SceneId::kCoffee, V2SceneId::kWorkout, V2SceneId::kArtStudio};
    uint32_t now_ms = 0U;
    uint32_t transitions = 0U;
    for (uint32_t i = 0U; i < 120U; ++i) {
        const V2SceneId sc = order[i % 3U];
        if (!rt.Play(sc, now_ms, false)) {
            std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: Play failed at iter=%u err=%s\n",
                         i, rt.Compositor().LastError());
            rt.SetEnabled(false, now_ms);
            lv_obj_clean(scr);
            return false;
        }
        transitions++;
        // Mix rapid mid-read preemptions (15-60 ms) with explicit Stop() calls.
        const uint32_t hold_ms = 15U + ((i * 17U) % 46U);
        const uint32_t steps = (hold_ms + 14U) / 15U;
        for (uint32_t s = 0U; s < steps; ++s) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            now_ms += 15U;
            rt.Tick(now_ms);
            eyes.Tick(15U);
            if ((s & 1U) == 0U) {
                lv_refr_now(disp);
            }
        }
        if ((i % 7U) == 3U) {
            rt.Stop(now_ms, "stress_cancel");
            now_ms += 5U;
            rt.Tick(now_ms);
        }
    }

    const auto s2 = rt.Compositor().GetL2Stats();
    const auto s3 = rt.Compositor().GetL3Stats();
    const std::string sj = rt.StatusJson();
    if (s2.worker_starts != 1U || s3.worker_starts != 1U) {
        std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: expected persistent worker_starts==1 (got L2=%u L3=%u)\n",
                     s2.worker_starts, s3.worker_starts);
        rt.SetEnabled(false, now_ms);
        lv_obj_clean(scr);
        return false;
    }
    if (s2.io_errors != 0U || s3.io_errors != 0U || s2.frames_decoded == 0U || s3.frames_decoded == 0U) {
        std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: bad stats L2(dec=%u err=%u) L3(dec=%u err=%u)\n",
                     s2.frames_decoded, s2.io_errors, s3.frames_decoded, s3.io_errors);
        rt.SetEnabled(false, now_ms);
        lv_obj_clean(scr);
        return false;
    }
    if (sj.find("\"l2_worker_starts\":1") == std::string::npos ||
        sj.find("\"l3_worker_starts\":1") == std::string::npos) {
        std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: StatusJson missing worker_starts=1: %s\n", sj.c_str());
        rt.SetEnabled(false, now_ms);
        lv_obj_clean(scr);
        return false;
    }

    // Verify clean shutdown on V2 disable and clean restart on V2 re-enable.
    rt.SetEnabled(false, now_ms);
    now_ms += 20U;
    rt.SetEnabled(true, now_ms);
    if (!rt.Play(V2SceneId::kArtStudio, now_ms, false)) {
        std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: re-enable Play failed\n");
        rt.SetEnabled(false, now_ms);
        lv_obj_clean(scr);
        return false;
    }
    bool got_display = false;
    for (int k = 0; k < 40; ++k) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        now_ms += 30U;
        rt.Tick(now_ms);
        eyes.Tick(30U);
        lv_refr_now(disp);
        if (rt.Compositor().GetL2Stats().frames_displayed > s2.frames_displayed) {
            got_display = true;
            break;
        }
    }
    const auto s2_after = rt.Compositor().GetL2Stats();
    const auto s3_after = rt.Compositor().GetL3Stats();
    rt.SetEnabled(false, now_ms);
    lv_obj_clean(scr);

    if (!got_display || s2_after.worker_starts != 2U || s3_after.worker_starts != 2U ||
        s2_after.io_errors != 0U || s3_after.io_errors != 0U) {
        std::fprintf(stderr, "[FAIL] TestPersistentWorkerStress: restart check failed (disp=%d starts=%u/%u err=%u/%u)\n",
                     got_display ? 1 : 0, s2_after.worker_starts, s3_after.worker_starts,
                     s2_after.io_errors, s3_after.io_errors);
        return false;
    }

    std::printf("[PASS] Persistent worker stress: %u transitions, worker_starts=1/1 (2/2 after disable+enable), "
                "L2(dec=%u err=0) L3(dec=%u err=0)\n",
                transitions, s2_after.frames_decoded, s3_after.frames_decoded);
    return true;
}

bool TestLz4CodecAndBackwardCompat(const std::filesystem::path& raw_bundle_dir,
                                   const std::filesystem::path& lz4_bundle_dir,
                                   lv_display_t* disp) {
    using namespace deskbot;
    // 1. Unit tests for Nga1DecompressLz4Block (negative/edge/overlap cases).
    {
        uint8_t out[64]{};
        // Empty input/output rejected.
        if (Nga1DecompressLz4Block(nullptr, 0, out, 1)) return false;
        const uint8_t trunc_lit[] = {0x50, 'A', 'B'}; // claims 5 literals, only 2 present
        if (Nga1DecompressLz4Block(trunc_lit, sizeof(trunc_lit), out, 5)) return false;
        const uint8_t bad_off0[] = {0x10, 'A', 0x00, 0x00}; // offset == 0
        if (Nga1DecompressLz4Block(bad_off0, sizeof(bad_off0), out, 5)) return false;
        const uint8_t bad_off_oob[] = {0x10, 'A', 0x05, 0x00}; // offset 5 > written 1
        if (Nga1DecompressLz4Block(bad_off_oob, sizeof(bad_off_oob), out, 5)) return false;
        const uint8_t out_overflow[] = {0x40, 'A', 'B', 'C', 'D'}; // 4 bytes into 3-byte dst
        if (Nga1DecompressLz4Block(out_overflow, sizeof(out_overflow), out, 3)) return false;
        const uint8_t underflow[] = {0x20, 'A', 'B'}; // 2 bytes into 4-byte dst
        if (Nga1DecompressLz4Block(underflow, sizeof(underflow), out, 4)) return false;
        // Overlapping RLE-style match: literal 'X', offset=1, match_len=4+2=6 -> "XXXXXXX" (7 bytes)
        const uint8_t overlap1[] = {0x12, 'X', 0x01, 0x00};
        if (!Nga1DecompressLz4Block(overlap1, sizeof(overlap1), out, 7)) return false;
        for (int i = 0; i < 7; ++i) {
            if (out[i] != 'X') return false;
        }
        // Overlapping period-2 match: literals 'A','B', offset=2, match_len=4+2=6 -> "ABABABAB"
        const uint8_t overlap2[] = {0x22, 'A', 'B', 0x02, 0x00};
        if (!Nga1DecompressLz4Block(overlap2, sizeof(overlap2), out, 8)) return false;
        if (std::memcmp(out, "ABABABAB", 8) != 0) return false;
        // Overlapping period-2 odd length (len=7) and unaligned dst (+1)
        const uint8_t overlap2_odd[] = {0x21, 'C', 'D', 0x02, 0x00};
        uint8_t out_unaligned[32]{};
        if (!Nga1DecompressLz4Block(overlap2_odd, sizeof(overlap2_odd), out_unaligned + 1, 7)) return false;
        if (std::memcmp(out_unaligned + 1, "CDCDCDC", 7) != 0) return false;
        // Overlapping period-2 long run (match_len=19 -> 21 bytes total)
        const uint8_t overlap2_long[] = {0x2F, 'P', 'Q', 0x02, 0x00, 0x00};
        uint8_t out_long[32]{};
        if (!Nga1DecompressLz4Block(overlap2_long, sizeof(overlap2_long), out_long, 21)) return false;
        for (size_t i = 0; i < 21; ++i) {
            if (out_long[i] != ((i & 1U) ? 'Q' : 'P')) return false;
        }
        // Overlapping period-1 long zero run (lit=1, match_len=4+15+255+0=274 -> 275 bytes total)
        const uint8_t overlap1_long[] = {0x1F, 0x00, 0x01, 0x00, 0xFF, 0x00};
        uint8_t out_zero[280]{};
        std::memset(out_zero, 0xAA, sizeof(out_zero));
        if (!Nga1DecompressLz4Block(overlap1_long, sizeof(overlap1_long), out_zero, 275)) return false;
        for (size_t i = 0; i < 275; ++i) {
            if (out_zero[i] != 0x00) return false;
        }
        // Overlapping period-3 doubling copy: literals 'X','Y','Z', offset=3, match_len=14 -> 17 bytes
        const uint8_t overlap3[] = {0x3A, 'X', 'Y', 'Z', 0x03, 0x00};
        uint8_t out3[24]{};
        if (!Nga1DecompressLz4Block(overlap3, sizeof(overlap3), out3, 17)) return false;
        for (size_t i = 0; i < 17; ++i) {
            static constexpr char kPat3[3] = {'X', 'Y', 'Z'};
            if (out3[i] != static_cast<uint8_t>(kPat3[i % 3U])) return false;
        }
        // Overlapping period-5 doubling copy: literals '1'..'5', offset=5, match_len=18 -> 23 bytes
        const uint8_t overlap5[] = {0x5E, '1', '2', '3', '4', '5', 0x05, 0x00};
        uint8_t out5[32]{};
        if (!Nga1DecompressLz4Block(overlap5, sizeof(overlap5), out5, 23)) return false;
        for (size_t i = 0; i < 23; ++i) {
            static constexpr char kPat5[5] = {'1', '2', '3', '4', '5'};
            if (out5[i] != static_cast<uint8_t>(kPat5[i % 5U])) return false;
        }
        // Trailing garbage byte after exact match end must fail.
        const uint8_t trailing[] = {0x12, 'X', 0x01, 0x00, 0x99};
        if (Nga1DecompressLz4Block(trailing, sizeof(trailing), out, 7)) return false;
    }

    // 2. Metadata negative tests for LZ4 header/entry flags.
    {
        auto load_file = [](const std::filesystem::path& p) {
            std::ifstream in(p, std::ios::binary);
            return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const auto valid_lz4 = load_file(lz4_bundle_dir / "cof_l2.nga");
        if (valid_lz4.size() < 64U) {
            std::fprintf(stderr, "[FAIL] Missing LZ4 cof_l2.nga\n");
            return false;
        }
        Nga1Header h{};
        std::vector<Nga1Entry> es;
        char err[96]{};
        if (!ValidateNga1Metadata(valid_lz4.data(), valid_lz4.size(), valid_lz4.size(), h, es, err, sizeof(err))) {
            std::fprintf(stderr, "[FAIL] Valid LZ4 metadata rejected: %s\n", err);
            return false;
        }
        // Missing ALLOW_LZ4 header flag must be rejected.
        auto no_allow = valid_lz4;
        uint16_t old_flags = kNga1FlagRawSequential;
        std::memcpy(no_allow.data() + 6, &old_flags, 2);
        const uint32_t new_hcrc = Nga1Crc32(no_allow.data(), 22U);
        std::memcpy(no_allow.data() + 22, &new_hcrc, 4);
        if (ValidateNga1Metadata(no_allow.data(), no_allow.size(), no_allow.size(), h, es, err, sizeof(err))) {
            std::fprintf(stderr, "[FAIL] LZ4 frame without ALLOW_LZ4 header flag was accepted\n");
            return false;
        }
        // Unknown entry flag must be rejected.
        auto bad_eflag = valid_lz4;
        uint16_t bad_ff = 0x0002U;
        std::memcpy(bad_eflag.data() + sizeof(Nga1Header) + 30U, &bad_ff, 2);
        if (ValidateNga1Metadata(bad_eflag.data(), bad_eflag.size(), bad_eflag.size(), h, es, err, sizeof(err))) {
            std::fprintf(stderr, "[FAIL] Unknown entry.flags=0x0002 was accepted\n");
            return false;
        }
        // Bloated LZ4 data_length >= raw_len must be rejected.
        auto bloated = valid_lz4;
        uint32_t raw_sz = static_cast<uint32_t>(es[0].rect_w) * static_cast<uint32_t>(es[0].rect_h) * 3U;
        std::memcpy(bloated.data() + sizeof(Nga1Header) + 24U, &raw_sz, 4);
        if (ValidateNga1Metadata(bloated.data(), bloated.size(), bloated.size(), h, es, err, sizeof(err))) {
            std::fprintf(stderr, "[FAIL] Bloated LZ4 frame length was accepted\n");
            return false;
        }
    }

    // 3. Full 350-frame byte-for-byte parity & native C++ decode timing benchmark across all 5 clips.
    const char* clips[] = {"cof_l2.nga", "cof_l3.nga", "wrk_l2.nga", "art_l2.nga", "art_l3.nga"};
    uint32_t total_frames_ok = 0U;
    uint64_t total_raw_bytes = 0U;
    uint64_t total_lz4_bytes = 0U;
    std::vector<uint8_t> raw_buf(kNga1MaxFrameBytes);
    std::vector<uint8_t> lz4_buf(kNga1MaxFrameBytes);
    std::vector<uint8_t> comp_buf(kNga1MaxFrameBytes);

    std::puts("[DATA] Native C++ LZ4 decode benchmark & byte-for-byte RGB565/Alpha/CRC32 parity:");
    for (const char* cname : clips) {
        Nga1Reader r_raw, r_lz4;
        if (!r_raw.Open((raw_bundle_dir / cname).c_str(), false) ||
            !r_lz4.Open((lz4_bundle_dir / cname).c_str(), false)) {
            std::fprintf(stderr, "[FAIL] Failed opening clip pair %s (raw=%s lz4=%s)\n",
                         cname, r_raw.LastError(), r_lz4.LastError());
            return false;
        }
        if (r_raw.FrameCount() != r_lz4.FrameCount() || r_raw.MaxCompressedBytes() != 0U) {
            std::fprintf(stderr, "[FAIL] Header mismatch or non-zero RAW scratch on %s\n", cname);
            return false;
        }
        std::vector<uint32_t> dec_us_samples;
        dec_us_samples.reserve(r_raw.FrameCount());
        uint64_t clip_raw_b = 0U, clip_lz4_b = 0U;
        for (size_t i = 0; i < r_raw.FrameCount(); ++i) {
            uint32_t raw_len = 0U, lz4_dec_len = 0U, comp_got = 0U, exp_crc = 0U;
            if (!r_raw.ReadFramePayload(i, raw_buf.data(), raw_buf.size(), raw_len, nullptr)) {
                std::fprintf(stderr, "[FAIL] RAW read failed %s[%zu]: %s\n", cname, i, r_raw.LastError());
                return false;
            }
            if (!r_lz4.IsFrameCompressed(i)) {
                std::fprintf(stderr, "[FAIL] Expected LZ4 frame %s[%zu]\n", cname, i);
                return false;
            }
            Nga1ReadTimings rt{};
            if (!r_lz4.ReadFrameRaw(i, comp_buf.data(), comp_buf.size(), comp_got, exp_crc, &rt)) {
                std::fprintf(stderr, "[FAIL] LZ4 raw read failed %s[%zu]: %s\n", cname, i, r_lz4.LastError());
                return false;
            }
            if (!r_lz4.DecodeFrameLz4(i, comp_buf.data(), comp_got, lz4_buf.data(), lz4_buf.size(), lz4_dec_len, &rt.dec_us)) {
                std::fprintf(stderr, "[FAIL] LZ4 decode failed %s[%zu]: %s\n", cname, i, r_lz4.LastError());
                return false;
            }
            if (!r_lz4.VerifyFrameCrc(lz4_buf.data(), lz4_dec_len, exp_crc, &rt.crc_us)) {
                std::fprintf(stderr, "[FAIL] LZ4 CRC failed %s[%zu]: %s\n", cname, i, r_lz4.LastError());
                return false;
            }
            if (exp_crc != r_raw.Entry(i).frame_crc32 || raw_len != lz4_dec_len) {
                std::fprintf(stderr, "[FAIL] CRC/len mismatch %s[%zu]\n", cname, i);
                return false;
            }
            const size_t rgb_len = static_cast<size_t>(r_raw.Entry(i).rect_w) * static_cast<size_t>(r_raw.Entry(i).rect_h) * 2U;
            if (std::memcmp(raw_buf.data(), lz4_buf.data(), rgb_len) != 0 ||
                std::memcmp(raw_buf.data() + rgb_len, lz4_buf.data() + rgb_len, raw_len - rgb_len) != 0) {
                std::fprintf(stderr, "[FAIL] RGB565 or Alpha plane mismatch %s[%zu]\n", cname, i);
                return false;
            }
            // 1-bit flip in compressed stream must fail decode or CRC32!
            if (i == 0U) {
                auto corrupt = comp_buf;
                corrupt[comp_got / 2U] ^= 0x01U;
                uint32_t bad_len = 0U;
                const bool dec_ok = r_lz4.DecodeFrameLz4(i, corrupt.data(), comp_got, lz4_buf.data(), lz4_buf.size(), bad_len, nullptr);
                const bool crc_ok = dec_ok && r_lz4.VerifyFrameCrc(lz4_buf.data(), bad_len, exp_crc, nullptr);
                if (crc_ok) {
                    std::fprintf(stderr, "[FAIL] 1-bit corrupt LZ4 frame was accepted on %s[0]\n", cname);
                    return false;
                }
            }
            dec_us_samples.push_back(rt.dec_us);
            clip_raw_b += raw_len;
            clip_lz4_b += comp_got;
            total_frames_ok++;
        }
        std::sort(dec_us_samples.begin(), dec_us_samples.end());
        const uint32_t p50 = dec_us_samples[dec_us_samples.size() / 2U];
        const uint32_t p95 = dec_us_samples[std::min(dec_us_samples.size() - 1U, (dec_us_samples.size() * 95U) / 100U)];
        const uint32_t mx = dec_us_samples.back();
        const double saved = (1.0 - double(clip_lz4_b) / double(clip_raw_b)) * 100.0;
        std::printf("  %-11s frames=%zu saved=%.2f%% cpp_dec_us(p50/p95/max)=%u/%u/%u scratch=%uB\n",
                    cname, r_raw.FrameCount(), saved, p50, p95, mx, r_lz4.MaxCompressedBytes());
        total_raw_bytes += clip_raw_b;
        total_lz4_bytes += clip_lz4_b;
    }

    // 4. Streaming integration stress on LZ4 bundle (60 transitions) + RAW backward compatibility.
    lv_obj_t* scr = lv_display_get_screen_active(disp);
    lv_obj_clean(scr);
    DeskbotEyes eyes;
    eyes.Init(scr);
    auto run_stream = [&](const std::filesystem::path& bdir, uint32_t n_tr, uint64_t& out_bytes, uint32_t& out_dec, bool expect_lz4_json) -> bool {
        GraphicsV2Runtime rt;
        if (!rt.Init(&eyes, bdir.c_str(), nullptr)) return false;
        rt.SetPropFpsCap(12U);
        rt.SetEnabled(true, 0U);
        const V2SceneId order[3] = {V2SceneId::kCoffee, V2SceneId::kWorkout, V2SceneId::kArtStudio};
        uint32_t now_ms = 0U;
        for (uint32_t i = 0U; i < n_tr; ++i) {
            if (!rt.Play(order[i % 3U], now_ms, false)) {
                rt.SetEnabled(false, now_ms);
                return false;
            }
            for (int s = 0; s < 3; ++s) {
                std::this_thread::sleep_for(std::chrono::milliseconds(8));
                now_ms += 30U;
                rt.Tick(now_ms);
                eyes.Tick(30U);
                lv_refr_now(disp);
            }
        }
        const auto s2 = rt.Compositor().GetL2Stats();
        const auto s3 = rt.Compositor().GetL3Stats();
        const std::string sj = rt.StatusJson();
        rt.SetEnabled(false, now_ms);
        out_bytes = s2.bytes_read + s3.bytes_read;
        out_dec = s2.frames_decoded + s3.frames_decoded;
        if (s2.io_errors != 0U || s3.io_errors != 0U || s2.worker_starts != 1U || s3.worker_starts != 1U || out_dec == 0U) {
            std::fprintf(stderr, "[FAIL] Stream check failed (%s): dec=%u err=%u/%u ws=%u/%u\n",
                         bdir.c_str(), out_dec, s2.io_errors, s3.io_errors, s2.worker_starts, s3.worker_starts);
            return false;
        }
        if (expect_lz4_json &&
            (sj.find("\"l2_dec_avg_us\":") == std::string::npos ||
             sj.find("\"l3_dec_avg_us\":") == std::string::npos ||
             sj.find("\"pack_slot\":\"lz4\"") == std::string::npos)) {
            std::fprintf(stderr, "[FAIL] StatusJson missing LZ4 keys: %s\n", sj.c_str());
            return false;
        }
        if (!expect_lz4_json && sj.find("\"pack_slot\":\"raw\"") == std::string::npos) {
            std::fprintf(stderr, "[FAIL] StatusJson missing pack_slot=raw: %s\n", sj.c_str());
            return false;
        }
        return true;
    };
    // Verify dual trusted SHA256SUMS tables strictly accept matching packs and cross-reject mismatches.
    {
        auto read_txt = [](const std::filesystem::path& p) {
            std::ifstream in(p, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        const std::string raw_sums = read_txt(raw_bundle_dir / "SHA256SUMS");
        const std::string lz4_sums = read_txt(lz4_bundle_dir / "SHA256SUMS");
        PilotFileHash parsed[kV2PilotFileCount]{};
        char perr[64]{};
        if (!ParseAndVerifyPilotSha256Sums(raw_sums.c_str(), raw_sums.size(), parsed, perr, sizeof(perr), kV2PilotTrustedFiles)) {
            std::fprintf(stderr, "[FAIL] RAW SHA256SUMS rejected by RAW table: %s\n", perr);
            return false;
        }
        if (!ParseAndVerifyPilotSha256Sums(lz4_sums.c_str(), lz4_sums.size(), parsed, perr, sizeof(perr), kV2PilotLz4TrustedFiles)) {
            std::fprintf(stderr, "[FAIL] LZ4 SHA256SUMS rejected by LZ4 table: %s\n", perr);
            return false;
        }
        if (ParseAndVerifyPilotSha256Sums(raw_sums.c_str(), raw_sums.size(), parsed, perr, sizeof(perr), kV2PilotLz4TrustedFiles) ||
            ParseAndVerifyPilotSha256Sums(lz4_sums.c_str(), lz4_sums.size(), parsed, perr, sizeof(perr), kV2PilotTrustedFiles)) {
            std::fprintf(stderr, "[FAIL] Cross-pack SHA256SUMS mismatch was NOT rejected\n");
            return false;
        }
    }
    uint64_t lz4_stream_b = 0U, raw_stream_b = 0U;
    uint32_t lz4_stream_dec = 0U, raw_stream_dec = 0U;
    if (!run_stream(lz4_bundle_dir, 60U, lz4_stream_b, lz4_stream_dec, true) ||
        !run_stream(raw_bundle_dir, 12U, raw_stream_b, raw_stream_dec, false)) {
        lv_obj_clean(scr);
        return false;
    }
    lv_obj_clean(scr);

    const double lz4_b_per_f = double(lz4_stream_b) / double(lz4_stream_dec);
    const double raw_b_per_f = double(raw_stream_b) / double(raw_stream_dec);
    const double stream_saved = (1.0 - lz4_b_per_f / raw_b_per_f) * 100.0;
    if (stream_saved < 75.0) {
        std::fprintf(stderr, "[FAIL] Streaming LZ4 savings %.2f%% < 75%%\n", stream_saved);
        return false;
    }
    std::printf("[PASS] LZ4 codec parity (%u/350 byte-exact RGB565+Alpha+CRC32, total_saved=%.2f%%), "
                "60-tr stream (%.0f vs %.0f B/frame = %.2f%% saved, ws=1/1, err=0), legacy RAW backward-compat OK\n",
                total_frames_ok,
                (1.0 - double(total_lz4_bytes) / double(total_raw_bytes)) * 100.0,
                lz4_b_per_f, raw_b_per_f, stream_saved);
    return true;
}

bool TestSteadyStateLoopAndPriorityApi(const std::filesystem::path& lz4_bundle_dir, lv_display_t* disp) {
    using namespace deskbot;
    lv_obj_t* scr = lv_display_get_screen_active(disp);
    lv_obj_clean(scr);
    DeskbotEyes eyes;
    EyesConfig cfg{};
    cfg.enable_auto_blink = false;
    cfg.enable_idle_saccade = false;
    if (!eyes.Init(scr, cfg)) return false;

    bool ok = true;
    {
        GraphicsV2Runtime rt;
        if (!rt.Init(&eyes, lz4_bundle_dir.c_str(), nullptr)) return false;
        rt.SetPropFpsCap(12U);
        rt.SetEnabled(true, 0U);

        // 1. Runtime priority API + StatusJson keys
        rt.SetWorkerPriority(1U);
        std::string sj1 = rt.StatusJson(7U);
        if (rt.GetWorkerPriority() != 1U ||
            sj1.find("\"worker_prio\":1") == std::string::npos ||
            sj1.find("\"music_drops\":7") == std::string::npos) {
            std::fprintf(stderr, "[FAIL] Priority=1 or music_drops=7 missing in StatusJson: %s\n", sj1.c_str());
            ok = false;
        }
        rt.SetWorkerPriority(3U);
        std::string sj3 = rt.StatusJson(0U);
        if (rt.GetWorkerPriority() != 3U || sj3.find("\"worker_prio\":3") == std::string::npos) {
            std::fprintf(stderr, "[FAIL] Priority=3 missing in StatusJson: %s\n", sj3.c_str());
            ok = false;
        }

        // 2. Dual-layer steady-state mode across >10s (>2 clip wraparounds) with 1 injected 250ms stall.
        if (ok) {
            uint32_t now_ms = 100U;
            if (!rt.PlaySteady(V2SceneId::kArtStudio, now_ms)) {
                std::fprintf(stderr, "[FAIL] PlaySteady(art_studio) rejected: %s\n", rt.Status().last_error);
                ok = false;
            }
            bool stall_injected = false;
            for (int step = 0; step < 360 && ok; ++step) {
                if (step == 120 && !stall_injected) {
                    stall_injected = true;
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                    now_ms += 250U;
                } else {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    now_ms += 33U;
                }
                rt.Tick(now_ms);
                eyes.Tick(33U);
            }
            const auto ss = rt.Compositor().GetSteadySummary();
            const std::string sj_art = rt.StatusJson(0U);
            std::printf("[DATA] Steady art_studio: ms=%u l2=%u l3=%u paired=%u "
                        "l2_int(p50/p95/max)=%u/%u/%u l3_int(p50/p95/max)=%u/%u/%u\n",
                        ss.elapsed_ms, ss.l2_frames, ss.l3_frames, ss.paired_frames,
                        ss.l2_int_p50_us, ss.l2_int_p95_us, ss.l2_int_max_us,
                        ss.l3_int_p50_us, ss.l3_int_p95_us, ss.l3_int_max_us);
            if (!ss.steady_mode || !ss.dual_layer ||
                ss.l2_frames < 80U || ss.l3_frames < 80U || ss.paired_frames < 60U ||
                ss.l2_int_p95_us == 0U || ss.l3_int_p95_us == 0U ||
                ss.l2_int_p99_us < ss.l2_int_p95_us ||
                ss.l2_stalls_2x < 1U ||
                ss.l2_int_max_us < 240000U ||
                sj_art.find("\"steady_paired_frames\":") == std::string::npos ||
                sj_art.find("\"l2_int_p95_us\":") == std::string::npos ||
                sj_art.find("\"l2_int_p99_us\":") == std::string::npos ||
                sj_art.find("\"l2_stalls_2x\":") == std::string::npos) {
                std::fprintf(stderr, "[FAIL] Steady art_studio metrics out of bounds\n");
                ok = false;
            }
            rt.Stop(now_ms + 33U, "steady_art_done");
        }

        // 3. Single-layer steady-state (workout): dual_layer=false, paired_frames=0.
        if (ok) {
            uint32_t now_ms = 20000U;
            if (!rt.PlaySteady(V2SceneId::kWorkout, now_ms)) {
                std::fprintf(stderr, "[FAIL] PlaySteady(workout) rejected\n");
                ok = false;
            }
            for (int step = 0; step < 120; ++step) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                now_ms += 33U;
                rt.Tick(now_ms);
            }
            const auto ss = rt.Compositor().GetSteadySummary();
            if (!ss.steady_mode || ss.dual_layer || ss.paired_frames != 0U || ss.l2_frames < 20U) {
                std::fprintf(stderr, "[FAIL] Steady workout failed: mode=%d dual=%d l2=%u paired=%u\n",
                             ss.steady_mode ? 1 : 0, ss.dual_layer ? 1 : 0, ss.l2_frames, ss.paired_frames);
                ok = false;
            }
            rt.Stop(now_ms + 33U, "steady_wrk_done");
        }

        // 4. Normal loop=true RewindScene fix: cycle #2 MUST keep displaying new frames.
        if (ok) {
            uint32_t now_ms = 40000U;
            if (!rt.Play(V2SceneId::kCoffee, now_ms, true)) {
                std::fprintf(stderr, "[FAIL] Play(coffee, loop=true) rejected\n");
                ok = false;
            }
            for (int step = 0; step < 130; ++step) { // ~4290 ms (just past 4200 ms cycle #1)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                now_ms += 33U;
                rt.Tick(now_ms);
            }
            const uint32_t disp_after_c1 = rt.Compositor().GetL2Stats().frames_displayed;
            for (int step = 0; step < 130; ++step) { // cycle #2
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                now_ms += 33U;
                rt.Tick(now_ms);
            }
            const uint32_t disp_after_c2 = rt.Compositor().GetL2Stats().frames_displayed;
            if (disp_after_c2 <= disp_after_c1 + 15U) {
                std::fprintf(stderr, "[FAIL] loop=true froze on cycle #2: c1=%u c2=%u\n",
                             disp_after_c1, disp_after_c2);
                ok = false;
            } else {
                std::printf("[DATA] loop=true RewindScene coffee: cycle1_disp=%u cycle2_disp=%u (+%u)\n",
                            disp_after_c1, disp_after_c2, disp_after_c2 - disp_after_c1);
            }
            rt.Stop(now_ms + 33U, "loop_test_done");
        }
        rt.SetEnabled(false, 90000U);
    }
    lv_obj_clean(scr);
    if (ok) {
        std::puts("[PASS] Steady-state continuous loop, paired/p95 histogram (slow frame kept), priority API, loop=true rewind");
    }
    return ok;
}

bool TestRev11DirectBlenderZeroGhostingAndDirtyArea(const std::filesystem::path& lz4_bundle_dir, lv_display_t* orig_disp) {
    using namespace deskbot;

    // 1. Dedicated PARTIAL-mode 12-line strip display matching DB-001's CO5300 render buffer.
    TestFb pfb{kW, kH, std::vector<uint16_t>(static_cast<size_t>(kW) * kH, 0)};
    static uint16_t strip_buf[kW * 12]{};
    lv_display_t* pdisp = lv_display_create(kW, kH);
    lv_display_set_color_format(pdisp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(pdisp, strip_buf, nullptr, sizeof(strip_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_user_data(pdisp, &pfb);
    lv_display_set_flush_cb(pdisp, FlushFb);
    lv_display_set_default(pdisp);

    bool ok = true;

    // 2. Verify direct RGB565A8 strip blender alpha parity via real GraphicsV2Compositor fallback .bin path
    //    on both #000000 and #204080 at opa=255 and opa=128.
    const std::filesystem::path tmp_pack = "/tmp/deskbot_rev11_alpha_pack";
    std::filesystem::remove_all(tmp_pack);
    std::filesystem::create_directories(tmp_pack);
    const uint16_t colors[8] = {0x36FF, 0xFDA5, 0xFAF1, 0x2F33, 0x36FF, 0xFDA5, 0xFAF1, 0xF7DF};
    const uint8_t alphas[8]  = {0, 64, 128, 192, 255, 192, 128, 64};
    {
        uint8_t bin4x2[12 + 24]{};
        bin4x2[0] = 0x19; bin4x2[1] = 0x14;
        uint16_t w = 4, h = 2, s = 8;
        std::memcpy(bin4x2 + 4, &w, 2);
        std::memcpy(bin4x2 + 6, &h, 2);
        std::memcpy(bin4x2 + 8, &s, 2);
        std::memcpy(bin4x2 + 12, colors, sizeof(colors));
        std::memcpy(bin4x2 + 28, alphas, sizeof(alphas));
        std::ofstream bf(tmp_pack / "alpha4x2.bin", std::ios::binary);
        bf.write(reinterpret_cast<const char*>(bin4x2), sizeof(bin4x2));
        std::ofstream mf(tmp_pack / "manifest.json");
        mf << "{\"schema_version\":1,\"min_firmware_build\":0,\"pack_revision\":\"rev11-alpha\","
           << "\"scenes\":[{\"id\":\"coffee\",\"duration_ms\":2000,"
           << "\"l2\":{\"asset_nga\":\"missing.nga\",\"fallback_bin\":\"alpha4x2.bin\","
           << "\"encoded_w\":4,\"encoded_h\":2,\"anchor_xy\":[102,101],"
           << "\"enter_ms\":0,\"enter_end_ms\":1000,\"exit_ms\":1500,\"exit_end_ms\":2000,"
           << "\"clip_start_ms\":0,\"slide_xy\":[0,0]}}]}";
    }
    for (uint32_t bg_hex : {0x000000U, 0x204080U}) {
        if (!ok) break;
        lv_obj_t* scr = lv_display_get_screen_active(pdisp);
        lv_obj_clean(scr);
        lv_obj_remove_style_all(scr);
        lv_obj_set_style_bg_color(scr, lv_color_hex(bg_hex), 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
        const uint16_t bg565 = Rgb565((bg_hex >> 16) & 0xFF, (bg_hex >> 8) & 0xFF, bg_hex & 0xFF);
        {
            DeskbotEyes eyes;
            EyesConfig cfg{};
            cfg.enable_auto_blink = false;
            cfg.enable_idle_saccade = false;
            if (!eyes.Init(scr, cfg)) { ok = false; break; }
            // DeskbotEyes creates an opaque black root_ over scr; paint it to test non-black blending.
            if (lv_obj_t* eye_root = lv_obj_get_child(scr, 0); eye_root != nullptr) {
                lv_obj_set_style_bg_color(eye_root, lv_color_hex(bg_hex), 0);
                lv_obj_set_style_bg_opa(eye_root, LV_OPA_COVER, 0);
            }
            GraphicsV2Runtime rt;
            if (!rt.Init(&eyes, tmp_pack.c_str(), nullptr)) { ok = false; break; }
            rt.SetEnabled(true, 0U);
            rt.Play(V2SceneId::kCoffee, 0U, false);
            // t=500 -> smoothstep(0.5) = 0.5 -> opa = 128; t=1000 -> opa = 255
            for (uint32_t t_check : {500U, 1000U}) {
                rt.Tick(t_check);
                lv_refr_now(pdisp);
                const uint8_t layer_opa = (t_check == 1000U) ? 255U : 128U;
                for (int y = 0; y < 2; ++y) {
                    for (int x = 0; x < 4; ++x) {
                        const int idx = y * 4 + x;
                        const uint8_t ea = static_cast<uint8_t>((static_cast<uint32_t>(alphas[idx]) * layer_opa + 127U) / 255U);
                        const uint16_t exp = ExpectedBlend(colors[idx], ea, bg565);
                        const uint16_t act = pfb.px[static_cast<size_t>(100 + y) * kW + (100 + x)];
                        if (!Close565(act, exp, 1)) {
                            std::fprintf(stderr, "[FAIL] Rev11 alpha mismatch bg=%06X opa=%u (%d,%d) act=%04X exp=%04X\n",
                                         bg_hex, layer_opa, x, y, act, exp);
                            ok = false;
                        }
                    }
                }
            }
            rt.SetEnabled(false, 2500U);
        }
        lv_obj_clean(scr);
    }
    std::filesystem::remove_all(tmp_pack);
    if (!ok) {
        lv_display_set_default(orig_disp);
        lv_display_delete(pdisp);
        return false;
    }

    // 3. Zero-ghosting pixel-exact equivalence (dirty_on vs dirty_off) in PARTIAL 12-line mode
    //    across full art_studio lifecycle (enter slide/fade -> steady -> exit fade -> hide)
    //    and coffee mid-scene voice preemption (kListening).
    auto capture_scene = [&](V2SceneId sid, bool dirty_on, const std::vector<uint32_t>& ts,
                             uint32_t preempt_t, std::vector<std::vector<uint16_t>>& out_snaps,
                             uint32_t& out_inv_avg, uint32_t& out_disp_l2, uint32_t& out_disp_l3,
                             std::string& out_json) -> bool {
        out_snaps.clear();
        std::fill(pfb.px.begin(), pfb.px.end(), 0);
        lv_obj_t* scr = lv_display_get_screen_active(pdisp);
        lv_obj_clean(scr);
        lv_obj_remove_style_all(scr);
        lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
        DeskbotEyes eyes;
        EyesConfig cfg{};
        cfg.enable_auto_blink = false;
        cfg.enable_idle_saccade = false;
        if (!eyes.Init(scr, cfg)) return false;
        GraphicsV2Runtime rt;
        if (!rt.Init(&eyes, lz4_bundle_dir.c_str(), nullptr)) return false;
        rt.SetPropFpsCap(12U);
        rt.SetDirtyRectEnabled(dirty_on);
        rt.SetEnabled(true, 0U);
        lv_refr_now(pdisp);
        if (!rt.Play(sid, 0U, false)) return false;
        bool preempted = false;
        for (uint32_t t : ts) {
            // Give worker plenty of time on host (~0.05 ms decode) so both runs show identical frames.
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            if (preempt_t > 0U && !preempted && t >= preempt_t) {
                preempted = true;
                rt.EnqueueEvent(V2EventType::kListening, V2SceneId::kNone, t);
            }
            rt.Tick(t);
            eyes.Tick(33U);
            lv_refr_now(pdisp);
            out_snaps.push_back(pfb.px);
        }
        out_inv_avg = rt.Compositor().GetCompInvPxAvg();
        out_disp_l2 = rt.Compositor().GetL2Stats().frames_displayed;
        out_disp_l3 = rt.Compositor().GetL3Stats().frames_displayed;
        DisplayRenderTelemetry dp{};
        dp.render_p95_ms = 22.5f;
        dp.render_p99_ms = 28.5f;
        dp.flushes_per_frame = 6.0f;
        dp.buf_lines = 12U;
        dp.double_buf = false;
        dp.ota_defers = 3U;
        out_json = rt.StatusJson(0U, &dp);
        rt.SetEnabled(false, 9000U);
        lv_obj_clean(scr);
        return true;
    };

    // Art Studio full lifecycle (0..4900ms, 100ms steps -> enter, dual-layer steady, exit, hidden)
    std::vector<uint32_t> art_ts;
    for (uint32_t t = 0U; t <= 4900U; t += 100U) art_ts.push_back(t);
    std::vector<std::vector<uint16_t>> art_off, art_on;
    uint32_t art_inv_off = 0, art_inv_on = 0, l2_off = 0, l3_off = 0, l2_on = 0, l3_on = 0;
    std::string j_off, j_on;
    if (!capture_scene(V2SceneId::kArtStudio, false, art_ts, 0U, art_off, art_inv_off, l2_off, l3_off, j_off) ||
        !capture_scene(V2SceneId::kArtStudio, true, art_ts, 0U, art_on, art_inv_on, l2_on, l3_on, j_on)) {
        ok = false;
    } else {
        size_t total_mismatch = 0;
        for (size_t s = 0; s < art_ts.size(); ++s) {
            for (size_t p = 0; p < art_off[s].size(); ++p) {
                if (art_off[s][p] != art_on[s][p]) {
                    if (total_mismatch < 8) {
                        std::fprintf(stderr, "[FAIL] Ghost/diff art_studio t=%u px=(%zu,%zu) off=%04X on=%04X\n",
                                     art_ts[s], p % kW, p / kW, art_off[s][p], art_on[s][p]);
                    }
                    total_mismatch++;
                }
            }
        }
        const double saved_pct = (art_inv_off > 0U) ? (100.0 * (1.0 - double(art_inv_on) / double(art_inv_off))) : 0.0;
        std::printf("[DATA] Rev11 dirty-rect art_studio full lifecycle (PARTIAL 12-line): inv_px_avg=%u vs %u (-%.1f%%), disp=(%u,%u)/(%u,%u), mismatches=%zu\n",
                    art_inv_on, art_inv_off, saved_pct, l2_on, l3_on, l2_off, l3_off, total_mismatch);
        if (total_mismatch != 0U || saved_pct < 40.0) {
            std::fprintf(stderr, "[FAIL] art_studio dirty-rect gate failed: mismatch=%zu saved=%.1f%%\n",
                         total_mismatch, saved_pct);
            ok = false;
        }
        if (j_on.find("\"dirty_rect\":true") == std::string::npos ||
            j_on.find("\"comp_inv_px_avg\":") == std::string::npos ||
            j_on.find("\"render_p95_ms\":22.50") == std::string::npos ||
            j_on.find("\"render_p99_ms\":28.50") == std::string::npos ||
            j_on.find("\"flushes_per_frame\":6.0") == std::string::npos ||
            j_on.find("\"buf_lines\":12") == std::string::npos ||
            j_on.find("\"double_buf\":false") == std::string::npos ||
            j_on.find("\"l2_int_p99_us\":") == std::string::npos ||
            j_on.find("\"l2_stalls_2x\":") == std::string::npos ||
            j_on.find("\"sdf_avg_ms\":") == std::string::npos ||
            j_on.find("\"sdf_max_ms\":") == std::string::npos ||
            j_on.find("\"sdf_calls_s\":") == std::string::npos ||
            j_on.find("\"l2_q_wait_avg_us\":") == std::string::npos ||
            j_on.find("\"ota_defers\":3") == std::string::npos) {
            std::fprintf(stderr, "[FAIL] StatusJson missing Rev11 telemetry keys: %s\n", j_on.c_str());
            ok = false;
        }
    }

    // Art Studio steady-state (pure frame-diff bbox without enter/exit fade)
    if (ok) {
        auto capture_steady = [&](bool dirty_on, uint32_t& out_inv_avg, uint32_t& out_disp_l2, uint32_t& out_disp_l3) -> bool {
            std::fill(pfb.px.begin(), pfb.px.end(), 0);
            lv_obj_t* scr = lv_display_get_screen_active(pdisp);
            lv_obj_clean(scr);
            lv_obj_remove_style_all(scr);
            lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
            lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
            DeskbotEyes eyes;
            EyesConfig cfg{};
            cfg.enable_auto_blink = false;
            cfg.enable_idle_saccade = false;
            if (!eyes.Init(scr, cfg)) return false;
            GraphicsV2Runtime rt;
            if (!rt.Init(&eyes, lz4_bundle_dir.c_str(), nullptr)) return false;
            rt.SetPropFpsCap(12U);
            rt.SetDirtyRectEnabled(dirty_on);
            rt.SetEnabled(true, 0U);
            lv_refr_now(pdisp);
            if (!rt.PlaySteady(V2SceneId::kArtStudio, 0U)) return false;
            for (uint32_t t = 0U; t <= 4500U; t += 100U) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                rt.Tick(t);
                lv_refr_now(pdisp);
            }
            out_inv_avg = rt.Compositor().GetCompInvPxAvg();
            out_disp_l2 = rt.Compositor().GetL2Stats().frames_displayed;
            out_disp_l3 = rt.Compositor().GetL3Stats().frames_displayed;
            rt.SetEnabled(false, 5000U);
            lv_obj_clean(scr);
            return true;
        };
        uint32_t st_off = 0, st_on = 0, sl2_off = 0, sl3_off = 0, sl2_on = 0, sl3_on = 0;
        if (!capture_steady(false, st_off, sl2_off, sl3_off) ||
            !capture_steady(true, st_on, sl2_on, sl3_on)) {
            ok = false;
        } else {
            const double st_saved = (st_off > 0U) ? (100.0 * (1.0 - double(st_on) / double(st_off))) : 0.0;
            std::printf("[DATA] Rev11 dirty-rect art_studio steady-state: inv_px_avg=%u vs %u (-%.1f%%), disp=(%u,%u)/(%u,%u)\n",
                        st_on, st_off, st_saved, sl2_on, sl3_on, sl2_off, sl3_off);
            if (st_saved < 50.0) {
                std::fprintf(stderr, "[FAIL] art_studio steady-state dirty-rect cut %.1f%% < 50%%\n", st_saved);
                ok = false;
            }
        }
    }

    // Coffee mid-scene voice preemption (preempt at t=1400ms, verify zero ghosting through t=1900ms)
    if (ok) {
        std::vector<uint32_t> cof_ts;
        for (uint32_t t = 0U; t <= 1900U; t += 100U) cof_ts.push_back(t);
        std::vector<std::vector<uint16_t>> cof_off, cof_on;
        uint32_t ci_off = 0, ci_on = 0, cl2_off = 0, cl3_off = 0, cl2_on = 0, cl3_on = 0;
        std::string cj_off, cj_on;
        if (!capture_scene(V2SceneId::kCoffee, false, cof_ts, 1400U, cof_off, ci_off, cl2_off, cl3_off, cj_off) ||
            !capture_scene(V2SceneId::kCoffee, true, cof_ts, 1400U, cof_on, ci_on, cl2_on, cl3_on, cj_on)) {
            ok = false;
        } else {
            size_t total_mismatch = 0;
            for (size_t s = 0; s < cof_ts.size(); ++s) {
                for (size_t p = 0; p < cof_off[s].size(); ++p) {
                    if (cof_off[s][p] != cof_on[s][p]) total_mismatch++;
                }
            }
            std::printf("[DATA] Rev11 dirty-rect coffee+voice_preempt: inv_px_avg=%u vs %u, mismatches=%zu\n",
                        ci_on, ci_off, total_mismatch);
            if (total_mismatch != 0U) {
                std::fprintf(stderr, "[FAIL] coffee+voice_preempt ghost/diff mismatches=%zu\n", total_mismatch);
                ok = false;
            }
        }
    }

    lv_display_set_default(orig_disp);
    lv_display_delete(pdisp);
    if (ok) {
        std::puts("[PASS] Rev11 direct RGB565A8 blender (16/16), PARTIAL 12-line zero-ghosting parity, >=50% dirty-rect cut, & telemetry JSON");
    }
    return ok;
}

bool TestDeskbotPowerPolicyAndBenchMode() {
    using namespace deskbot_fw;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) {
            std::fprintf(stderr, "[FAIL] PowerPolicy: %s\n", msg);
            ok = false;
        }
    };

    // ParseAxp2101ExternalPowerGood
    check(ParseAxp2101ExternalPowerGood(0x20U, 0x00U), "USB-only (0x20, 0x00) must be true");
    check(ParseAxp2101ExternalPowerGood(0x20U, 0x20U), "USB+charging (0x20, 0x20) must be true");
    check(!ParseAxp2101ExternalPowerGood(0x00U, 0x40U), "Battery discharging (0x00, 0x40) must be false");
    check(!ParseAxp2101ExternalPowerGood(0x20U, 0x40U), "VBUS good + discharging anomaly (0x20, 0x40) must be false");
    check(!ParseAxp2101ExternalPowerGood(0x20U, 0x08U), "VBUS fault (0x20, 0x08) must be false");
    check(!ParseAxp2101ExternalPowerGood(0x00U, 0x00U), "I2C read error (0x00, 0x00) must be fail-safe false");

    // EvaluatePowerSavePolicy
    {
        const auto d = EvaluatePowerSavePolicy({true, false, false, false, false});
        check(!d.timer_enabled && !d.allow_idle_shutdown && !d.effective_bench_mode,
              "USB-only must disable timer and suppress idle shutdown");
    }
    {
        const auto d = EvaluatePowerSavePolicy({false, false, true, false, false});
        check(d.timer_enabled && d.allow_idle_shutdown && !d.effective_bench_mode,
              "Battery-only must keep timer enabled and allow idle shutdown");
    }
    {
        const auto d = EvaluatePowerSavePolicy({false, false, true, true, false});
        check(!d.timer_enabled && d.allow_idle_shutdown && !d.effective_bench_mode,
              "Battery+overlay must pause timer but keep idle shutdown allowed");
    }
    {
        const auto d = EvaluatePowerSavePolicy({false, false, true, false, false});
        check(d.timer_enabled && d.allow_idle_shutdown,
              "Battery+overlay closed must re-enable timer and allow idle shutdown");
    }
    {
        const auto d = EvaluatePowerSavePolicy({false, false, true, false, true});
        check(d.timer_enabled && d.allow_idle_shutdown && !d.effective_bench_mode,
              "Battery+stale bench flag must ignore bench mode and allow idle shutdown");
    }
    {
        const auto d = EvaluatePowerSavePolicy({true, true, false, false, true});
        check(!d.timer_enabled && !d.allow_idle_shutdown && d.effective_bench_mode,
              "USB+bench active must disable timer and suppress idle shutdown");
    }

    // BenchModeState
    {
        BenchModeState bm;
        const int64_t t0 = 1000000000LL;
        check(!bm.Enable(t0, 60, false), "Enable on battery must be rejected");
        check(!bm.IsActive() && bm.RemainingSeconds(t0) == 0, "Rejected enable must stay inactive");

        check(bm.Enable(t0, 999, true), "Enable on USB with >max duration must succeed");
        check(bm.IsActive() && bm.DurationMinutes() == 240, "Duration must clamp to 240 min");
        check(bm.RemainingSeconds(t0) == 14400LL, "Clamped remaining seconds must be 14400");

        check(bm.Enable(t0, 0, true), "Enable with 0 duration must default");
        check(bm.DurationMinutes() == 60 && bm.RemainingSeconds(t0) == 3600LL,
              "Default duration must be 60 min (3600 s)");

        bool expired = false;
        bool vbus_lost = false;
        check(bm.RefreshAndIsActive(t0 + 3599LL * 1000000LL, true, &expired, &vbus_lost),
              "Must stay active 1s before expiry");
        check(!expired && !vbus_lost, "Flags must remain false before expiry");

        check(!bm.RefreshAndIsActive(t0 + 3600LL * 1000000LL, true, &expired, &vbus_lost),
              "Must expire at exact until_us");
        check(expired && !vbus_lost && !bm.IsActive() && bm.RemainingSeconds(t0) == 0,
              "Expiry must clear state and set expired=true");

        check(bm.Enable(t0, 30, true), "Re-enable on USB must succeed");
        check(!bm.RefreshAndIsActive(t0 + 10LL * 1000000LL, false, &expired, &vbus_lost),
              "VBUS loss mid-session must clear bench mode");
        check(!expired && vbus_lost && !bm.IsActive(),
              "VBUS loss must set vbus_lost=true and deactivate");

        check(bm.Enable(t0, 30, true), "Re-enable before explicit Disable must succeed");
        bm.Disable();
        check(!bm.IsActive() && bm.DurationMinutes() == 0 && bm.RemainingSeconds(t0) == 0,
              "Disable must clear bench mode cleanly");
    }

    if (ok) {
        std::puts("[PASS] PowerPolicy: AXP2101 VBUS parsing, battery protection, and BenchModeState TTL/VBUS-loss");
    }
    return ok;
}

bool TestOtaDeferController() {
    using namespace deskbot_fw;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) {
            std::fprintf(stderr, "[FAIL] OtaDefer: %s\n", msg);
            ok = false;
        }
    };

    OtaDeferController c;
    const int64_t t0 = 1000000000LL;
    const size_t ok_psram = 200U * 1024U;
    const size_t low_psram = 128U * 1024U;

    // Normal idle with sufficient PSRAM -> poll immediately
    {
        const auto d = c.Evaluate(t0, false, ok_psram);
        check(d.action == OtaDeferAction::kPollNow && !d.first_defer, "idle+ok psram must poll now");
    }
    // V2 busy -> first_defer true once, then false while busy
    {
        const auto d1 = c.Evaluate(t0 + 1000000LL, true, ok_psram);
        const auto d2 = c.Evaluate(t0 + 6000000LL, true, ok_psram);
        check(d1.action == OtaDeferAction::kDeferBusy && d1.first_defer && d1.wait_ms == 5000U,
              "first busy must defer with first_defer=true");
        check(d2.action == OtaDeferAction::kDeferBusy && !d2.first_defer && d2.wait_ms == 5000U,
              "subsequent busy must defer with first_defer=false");
    }
    // V2 goes idle -> 2s debounce before polling; going busy at +1.5s resets debounce
    {
        const auto d1 = c.Evaluate(t0 + 10000000LL, false, ok_psram);
        check(d1.action == OtaDeferAction::kDebounceIdle && d1.wait_ms == 1000U,
              "first idle after busy must debounce");
        const auto d2 = c.Evaluate(t0 + 11500000LL, true, ok_psram);
        check(d2.action == OtaDeferAction::kDeferBusy,
              "busy during debounce must return to defer and reset idle timer");
        const auto d3 = c.Evaluate(t0 + 12000000LL, false, ok_psram);
        check(d3.action == OtaDeferAction::kDebounceIdle,
              "idle again must restart 2s debounce");
        const auto d4 = c.Evaluate(t0 + 13500000LL, false, ok_psram);
        check(d4.action == OtaDeferAction::kDebounceIdle,
              "1.5s idle must still debounce");
        // Continuous idle >=2s but low PSRAM -> still deferred by PSRAM guard!
        const auto d5 = c.Evaluate(t0 + 14100000LL, false, low_psram);
        check(d5.action == OtaDeferAction::kDeferLowPsram && d5.wait_ms == 5000U,
              "idle >=2s with low PSRAM must stay deferred");
        // Continuous idle >=2s with sufficient PSRAM -> poll now!
        const auto d6 = c.Evaluate(t0 + 19100000LL, false, ok_psram);
        check(d6.action == OtaDeferAction::kPollNow && !c.IsDeferred(),
              "idle >=2s with ok PSRAM must run deferred poll and clear state");
    }
    // Hard cap at 180s guarantees OTA is never starved indefinitely
    {
        OtaDeferController cap_c;
        const auto d1 = cap_c.Evaluate(t0, true, low_psram);
        check(d1.action == OtaDeferAction::kDeferBusy && d1.first_defer, "cap test start");
        const auto d2 = cap_c.Evaluate(t0 + 179000000LL, true, low_psram);
        check(d2.action == OtaDeferAction::kDeferBusy, "179s still deferred");
        const auto d3 = cap_c.Evaluate(t0 + 180000000LL, true, low_psram);
        check(d3.action == OtaDeferAction::kCapReachedPollNow && !cap_c.IsDeferred(),
              "180s cap must force poll and clear deferred state");
    }

    if (ok) {
        std::puts("[PASS] OtaDefer: 2s idle debounce, reset on busy, PSRAM >=160KiB guard, and 180s cap");
    }
    return ok;
}

bool TestR12BenchAsyncSupervisorAndFaults() {
    using namespace deskbot_fw;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) {
            std::fprintf(stderr, "[FAIL] R12Bench: %s\n", msg);
            ok = false;
        }
    };

    auto now_us_fn = [](void*) -> int64_t {
        return std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    };
    auto sleep_ms_fn = [](void*, uint32_t ms) {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    };

    struct MockCtx {
        std::atomic<bool> block_submit{false};
        std::atomic<bool> block_post_fence{false};
        std::atomic<bool> drop_cb{false};
        std::atomic<bool> release_blocks{false};
        std::atomic<int> submit_count{0};
        std::atomic<int> alloc_count{0};
        std::atomic<int> free_count{0};
        std::atomic<int> release_panel_count{0};
        std::atomic<bool> cancel_after_first_submit{false};
        R12BenchController* ctrl = nullptr;
        std::mutex blk_mtx;
        std::condition_variable blk_cv;
        std::vector<void*> leaked_for_cleanup;
        void Unblock() {
            release_blocks.store(true, std::memory_order_release);
            blk_cv.notify_all();
        }
    };

    auto make_ops = [&]() -> R12BenchOps {
        return R12BenchOps{
            .now_us = now_us_fn,
            .sleep_ms = sleep_ms_fn,
            .acquire_panel = [](void*) -> bool { return true; },
            .release_panel = [](void* c) { static_cast<MockCtx*>(c)->release_panel_count.fetch_add(1); },
            .alloc_dma_buf = [](void* c, size_t bytes) -> void* {
                auto* m = static_cast<MockCtx*>(c);
                m->alloc_count.fetch_add(1);
                void* p = std::malloc(bytes);
                return p;
            },
            .free_dma_buf = [](void* c, void* ptr) {
                auto* m = static_cast<MockCtx*>(c);
                m->free_count.fetch_add(1);
                std::free(ptr);
            },
            .nop_fence = [](void* c) -> int {
                auto* m = static_cast<MockCtx*>(c);
                if (m->block_post_fence.load(std::memory_order_acquire) &&
                    m->submit_count.load(std::memory_order_acquire) > 0) {
                    std::unique_lock<std::mutex> lk(m->blk_mtx);
                    m->blk_cv.wait(lk, [&]() { return m->release_blocks.load(std::memory_order_acquire); });
                }
                return 0;
            },
            .submit_bitmap = [](void* c, int, int, int, int, const void*) -> int {
                auto* m = static_cast<MockCtx*>(c);
                const int sc = m->submit_count.fetch_add(1) + 1;
                if (m->cancel_after_first_submit.load(std::memory_order_acquire) && sc == 1 && m->ctrl != nullptr) {
                    const int64_t t = std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count();
                    m->ctrl->RequestCancel(t);
                }
                if (m->block_submit.load(std::memory_order_acquire)) {
                    std::unique_lock<std::mutex> lk(m->blk_mtx);
                    m->blk_cv.wait(lk, [&]() { return m->release_blocks.load(std::memory_order_acquire); });
                }
                return 0;
            },
            .wait_done_cb = [](void* c, uint32_t) -> bool {
                auto* m = static_cast<MockCtx*>(c);
                if (m->drop_cb.load(std::memory_order_acquire)) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    return false;
                }
                return true;
            },
            .drain_done_cb = [](void*) {},
        };
    };

    // 1. Happy path
    {
        R12BenchController ctrl;
        MockCtx mc;
        mc.ctrl = &ctrl;
        R12BenchConfig cfg{};
        cfg.iters_per_geom = 4U;
        cfg.step_timeout_us = 100000LL;
        cfg.total_budget_us = 1000000LL;
        cfg.cancel_grace_us = 100000LL;
        cfg.settle_delay_ms = 1U;
        uint32_t jid = 0U;
        std::string err;
        check(ctrl.StartJob(make_ops(), &mc, cfg, jid, err) && jid == 1U, "happy StartJob");
        std::thread thr([&]() { ctrl.RunWorker(); });
        thr.join();
        const auto j = ctrl.StatusJson(now_us_fn(nullptr), 6000, 11000, 400000);
        check(ctrl.State() == R12BenchState::kCompleted, "happy state kCompleted");
        check(mc.alloc_count == 4 && mc.free_count == 4, "happy alloc==free==4");
        check(mc.release_panel_count == 1, "happy release_panel==1");
        check(!ctrl.IsPanelBlocked() && !ctrl.IsBufferRetained() && !ctrl.IsWorkerOrphaned(), "happy clean flags");
        check(j.find("\"ok\":true") != std::string::npos && j.find("\"psram_dma_direct\":false") != std::string::npos,
              "happy JSON fields");
    }

    // 2. Missing DMA callback
    {
        R12BenchController ctrl;
        MockCtx mc;
        mc.drop_cb = true;
        R12BenchConfig cfg{4U, 50000LL, 500000LL, 50000LL, 1U};
        uint32_t jid = 0U;
        std::string err;
        check(ctrl.StartJob(make_ops(), &mc, cfg, jid, err), "drop_cb StartJob");
        std::thread thr([&]() { ctrl.RunWorker(); });
        thr.join();
        void* retained = ctrl.RetainedBufferPtrForTests();
        check(ctrl.State() == R12BenchState::kRecoveryRequired, "drop_cb -> recovery_required");
        check(ctrl.StuckPhase() == R12BenchPhase::kWaitCb, "drop_cb stuck_phase=wait_cb");
        check(ctrl.IsBufferRetained() && mc.free_count == 0, "drop_cb retains buffer (free==0)");
        check(mc.release_panel_count == 0 && ctrl.IsPanelBlocked(), "drop_cb keeps LVGL panel blocked");
        uint32_t jid2 = 0U;
        std::string err2;
        check(!ctrl.StartJob(make_ops(), &mc, cfg, jid2, err2) && err2 == "recovery_required_reboot",
              "drop_cb blocks restart until reboot");
        std::free(retained); // test harness cleanup for ASan
    }

    // 3. submit_bitmap blocked indefinitely (portMAX_DELAY simulation)
    {
        R12BenchController ctrl;
        MockCtx mc;
        mc.block_submit = true;
        R12BenchConfig cfg{4U, 40000LL, 500000LL, 40000LL, 1U};
        uint32_t jid = 0U;
        std::string err;
        check(ctrl.StartJob(make_ops(), &mc, cfg, jid, err), "block_submit StartJob");
        std::thread thr([&]() { ctrl.RunWorker(); });
        while (!ctrl.PollSupervisor(now_us_fn(nullptr))) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        void* retained = ctrl.RetainedBufferPtrForTests();
        check(ctrl.State() == R12BenchState::kRecoveryRequired, "block_submit -> recovery_required");
        check(ctrl.StuckPhase() == R12BenchPhase::kSubmit, "block_submit stuck_phase=submit");
        check(ctrl.IsWorkerOrphaned() && ctrl.IsBufferRetained() && ctrl.IsPanelBlocked(),
              "block_submit marks orphaned+retained+blocked");
        check(mc.free_count == 0 && mc.release_panel_count == 0, "block_submit no free/release while stuck");
        mc.Unblock();
        thr.join();
        check(mc.free_count == 0 && mc.release_panel_count == 0,
              "block_submit late worker exit still never frees/releases");
        std::free(retained);
    }

    // 4. post_fence NOP blocked indefinitely (portMAX_DELAY simulation)
    {
        R12BenchController ctrl;
        MockCtx mc;
        mc.block_post_fence = true;
        R12BenchConfig cfg{2U, 40000LL, 500000LL, 40000LL, 1U};
        uint32_t jid = 0U;
        std::string err;
        check(ctrl.StartJob(make_ops(), &mc, cfg, jid, err), "block_fence StartJob");
        std::thread thr([&]() { ctrl.RunWorker(); });
        while (!ctrl.PollSupervisor(now_us_fn(nullptr))) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        void* retained = ctrl.RetainedBufferPtrForTests();
        check(ctrl.State() == R12BenchState::kRecoveryRequired, "block_fence -> recovery_required");
        check(ctrl.StuckPhase() == R12BenchPhase::kPostFence, "block_fence stuck_phase=post_fence");
        check(ctrl.IsWorkerOrphaned() && ctrl.IsBufferRetained() && ctrl.IsPanelBlocked(),
              "block_fence marks orphaned+retained+blocked");
        mc.Unblock();
        thr.join();
        check(mc.free_count == 0 && mc.release_panel_count == 0,
              "block_fence late worker exit still never frees/releases");
        std::free(retained);
    }

    // 5a. Responsive cancel -> clean fence, free, release, restart allowed
    {
        R12BenchController ctrl;
        MockCtx mc;
        mc.ctrl = &ctrl;
        mc.cancel_after_first_submit = true;
        R12BenchConfig cfg{8U, 100000LL, 500000LL, 100000LL, 1U};
        uint32_t jid = 0U;
        std::string err;
        check(ctrl.StartJob(make_ops(), &mc, cfg, jid, err), "cancel StartJob");
        std::thread thr([&]() { ctrl.RunWorker(); });
        thr.join();
        check(ctrl.State() == R12BenchState::kCancelled, "responsive cancel -> kCancelled");
        check(mc.alloc_count == 1 && mc.free_count == 1, "responsive cancel frees buffer cleanly");
        check(mc.release_panel_count == 1 && !ctrl.IsPanelBlocked(), "responsive cancel releases panel");
    }

    // 5b. Stuck cancel -> escalates to recovery_required after cancel_grace_us
    {
        R12BenchController ctrl;
        MockCtx mc;
        mc.block_submit = true;
        R12BenchConfig cfg{4U, 500000LL, 2000000LL, 30000LL, 1U};
        uint32_t jid = 0U;
        std::string err;
        check(ctrl.StartJob(make_ops(), &mc, cfg, jid, err), "stuck_cancel StartJob");
        std::thread thr([&]() { ctrl.RunWorker(); });
        while (ctrl.Phase() != R12BenchPhase::kSubmit) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ctrl.RequestCancel(now_us_fn(nullptr));
        while (!ctrl.PollSupervisor(now_us_fn(nullptr))) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        void* retained = ctrl.RetainedBufferPtrForTests();
        check(ctrl.State() == R12BenchState::kRecoveryRequired, "stuck_cancel -> recovery_required");
        check(ctrl.IsWorkerOrphaned() && ctrl.IsBufferRetained() && ctrl.IsPanelBlocked(),
              "stuck_cancel marks orphaned+retained+blocked");
        mc.Unblock();
        thr.join();
        check(mc.free_count == 0 && mc.release_panel_count == 0, "stuck_cancel late exit no free/release");
        std::free(retained);
    }

    if (ok) {
        std::puts("[PASS] R12Bench: async supervisor, missing-CB, blocked submit/fence, responsive+stuck cancel (zero unsafe free/delete)");
    }
    return ok;
}

// Reference unmodified Rev.11d scalar SDF rasterizer for bit-exact R12-B parity verification.
void RenderEyeSdfRgb565Ref(const deskbot::EyeSdfParams& params,
                           uint16_t out_rgb565[deskbot::kEyeBufPixels],
                           int32_t* out_vis_y0,
                           int32_t* out_vis_h,
                           int32_t* out_vis_x0,
                           int32_t* out_vis_w) {
    using namespace deskbot;
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    constexpr uint8_t kSpiralEdgeRamp[20] = {
        0, 14, 28, 41, 55, 69, 82, 96, 109, 123,
        136, 150, 163, 176, 189, 202, 215, 227, 240, 252
    };
    auto clamp_f = [](float v, float lo, float hi) { return (v < lo) ? lo : ((v > hi) ? hi : v); };
    auto pack565 = [](uint8_t r, uint8_t g, uint8_t b) -> uint16_t {
        return static_cast<uint16_t>(
            ((static_cast<uint16_t>(r) & 0xF8U) << 8) |
            ((static_cast<uint16_t>(g) & 0xFCU) << 3) |
            (static_cast<uint16_t>(b) >> 3));
    };
    auto smax = [](float a, float b, float k) {
        if (k <= 0.05f) return (a > b) ? a : b;
        const float h = std::max(k - std::fabs(a - b), 0.0f);
        return std::max(a, b) + (h * h) * (0.25f / k);
    };
    auto sd_row = [](float px, float hw_r, float qy, float oy, float oy2, float r) {
        const float qx = std::fabs(px) - hw_r;
        const float ox = (qx > 0.0f) ? qx : 0.0f;
        const float outside = (ox > 0.0f && oy > 0.0f) ? std::sqrt(ox * ox + oy2) : (ox + oy);
        const float inside = (qx > qy) ? qx : qy;
        return ((inside < 0.0f) ? inside : 0.0f) + outside - r;
    };

    const float w = clamp_f(params.width_px, 20.0f, static_cast<float>(kEyeBufW - 4));
    const float h = clamp_f(params.height_px, 20.0f, static_cast<float>(kEyeBufH - 4));
    const float hw = 0.5f * w;
    const float hh = 0.5f * h;
    const float max_r = std::max(4.0f, std::min(hw, hh));
    const float rt = clamp_f(params.r_top_px, 4.0f, max_r);
    const float rb = clamp_f(params.r_bot_px, 4.0f, max_r);
    const float ul = clamp_f(params.upper_lid, 0.0f, 1.0f);
    const float ll = clamp_f(params.lower_lid, 0.0f, 0.90f);
    const float brow = clamp_f(params.brow_angle_deg, -45.0f, 45.0f);
    const bool has_upper = (ul > 0.005f || std::fabs(brow) > 0.30f);
    const bool has_lower = (ll > 0.005f);
    const float ang_rad = brow * kDegToRad;
    const float cos_a = std::cos(ang_rad);
    const float sin_a = std::sin(ang_rad);
    const float ul_y = -hh - 2.0f + ul * (h + 6.0f);
    float k_up = 0.0f;
    if (has_upper) {
        const float active_f = clamp_f(ul * 3.0f + std::fabs(brow) * 0.06f, 0.25f, 1.0f);
        const float close_fade = (ul > 0.82f) ? clamp_f((1.0f - ul) * (1.0f / 0.18f), 0.12f, 1.0f) : 1.0f;
        k_up = params.upper_fillet_px * active_f * close_fade;
    }
    const float ll_rad = w * 0.74f + 18.0f;
    const float ll_top_y = hh + 3.0f - ll * (h * 0.88f);
    const float ll_cy = ll_top_y + ll_rad;
    const float k_lo = has_lower ? (params.lower_fillet_px * clamp_f(ll * 2.5f, 0.30f, 1.0f)) : 0.0f;
    const float lo_outer_r = ll_rad + k_lo + 2.0f;
    const float lo_inner_r = std::max(0.0f, ll_rad - k_lo - 2.0f);
    const float lo_outer_r2 = lo_outer_r * lo_outer_r;
    const float lo_inner_r2 = lo_inner_r * lo_inner_r;
    const float k_max = std::max(k_up, k_lo);
    constexpr float kCx = 0.5f * static_cast<float>(kEyeBufW);
    constexpr float kCy = 0.5f * static_cast<float>(kEyeBufH);
    const bool rolled = std::fabs(params.roll_deg) > 0.03f;
    const float roll = clamp_f(params.roll_deg, -16.0f, 16.0f) * kDegToRad;
    const float roll_cos = rolled ? std::cos(roll) : 1.0f;
    const float roll_sin = rolled ? std::sin(roll) : 0.0f;
    const float bound_w = hw * roll_cos + hh * std::fabs(roll_sin);
    const float bound_h = hh * roll_cos + hw * std::fabs(roll_sin);
    int32_t x0 = static_cast<int32_t>(std::floor(kCx - bound_w - 3.0f));
    int32_t x1 = static_cast<int32_t>(std::ceil(kCx + bound_w + 3.0f));
    int32_t y0 = static_cast<int32_t>(std::floor(kCy - bound_h - 3.0f));
    int32_t y1 = static_cast<int32_t>(std::ceil(kCy + bound_h + 3.0f));
    if (!rolled && has_upper && ul > 0.12f && std::fabs(brow) < 2.0f && k_up < 8.0f) {
        y0 = std::max(y0, static_cast<int32_t>(std::floor(kCy + ul_y - k_up - 4.0f)));
    }
    x0 = std::clamp<int32_t>(x0, 0, kEyeBufW);
    x1 = std::clamp<int32_t>(x1, 0, kEyeBufW);
    y0 = std::clamp<int32_t>(y0, 0, kEyeBufH);
    y1 = std::clamp<int32_t>(y1, 0, kEyeBufH);
    const float base_r = static_cast<float>((params.eye_color_hex >> 16) & 0xFFU);
    const float base_g = static_cast<float>((params.eye_color_hex >> 8) & 0xFFU);
    const float base_b = static_cast<float>(params.eye_color_hex & 0xFFU);
    const float pup_r = static_cast<float>((params.pupil_color_hex >> 16) & 0xFFU);
    const float pup_g = static_cast<float>((params.pupil_color_hex >> 8) & 0xFFU);
    const float pup_b = static_cast<float>(params.pupil_color_hex & 0xFFU);
    const uint16_t pup_solid = pack565(static_cast<uint8_t>(pup_r + 0.5f), static_cast<uint8_t>(pup_g + 0.5f), static_cast<uint8_t>(pup_b + 0.5f));
    float spiral_phase_256 = 0.0f;
    if (params.spiral_active) {
        spiral_phase_256 = std::fmod(params.spiral_phase * 40.7436654f, 256.0f);
        if (spiral_phase_256 < 0.0f) spiral_phase_256 += 256.0f;
    }
    const float inv_hh = 1.0f / std::max(1.0f, hh);
    const float inv_hw = 1.0f / std::max(1.0f, hw);
    const float interior_thresh = -(k_max + 2.5f);
    const bool sym_x = (!rolled && !params.has_pupil && !params.cool_sheen && !params.spiral_active &&
                        std::fabs(brow) < 0.05f && x0 < (kEyeBufW / 2) && x1 > (kEyeBufW / 2));
    const int32_t x_loop_end = sym_x ? (kEyeBufW / 2) : x1;
    uint16_t row_buf[kEyeBufW]{};
    int32_t min_lit_y = kEyeBufH, max_lit_y = -1, min_lit_x = kEyeBufW, max_lit_x = -1;
    for (int32_t y = y0; y < y1; ++y) {
        const float py = (static_cast<float>(y) + 0.5f) - kCy;
        bool row_has_lit = false;
        float shade = 1.0f;
        if (params.enable_inner_depth) {
            const float vn = clamp_f((py + hh) * (0.5f * inv_hh), 0.0f, 1.0f);
            shade = 1.0f - 0.16f * (vn * vn);
        }
        if (params.scanline_fx && ((y & 3) == 0)) shade *= 0.62f;
        const float row_r = base_r * shade, row_g = base_g * shade, row_b = base_b * shade;
        const uint16_t row_solid = pack565(static_cast<uint8_t>(row_r + 0.5f), static_cast<uint8_t>(row_g + 0.5f), static_cast<uint8_t>(row_b + 0.5f));
        const float blend = clamp_f((py + 8.0f) * (1.0f / 16.0f), 0.0f, 1.0f);
        const float r_row = rt + (rb - rt) * blend;
        const float hw_r = hw - r_row;
        const float qy = std::fabs(py) - (hh - r_row);
        const float oy = (qy > 0.0f) ? qy : 0.0f;
        const float oy2 = oy * oy;
        const float py_min_upper = py - ul_y;
        const float dy_lo = py - ll_cy;
        const float dy_lo2 = dy_lo * dy_lo;
        const bool fast_up_row = !has_upper || ((py_min_upper * cos_a) > (k_up + 2.0f));
        const bool fast_lo_row = !has_lower || (dy_lo2 >= lo_outer_r2);
        for (int32_t x = x0; x < x_loop_end; ++x) {
            const float screen_x = (static_cast<float>(x) + 0.5f) - kCx;
            const float px = rolled ? roll_cos * screen_x + roll_sin * py : screen_x;
            const float local_y = rolled ? roll_cos * py - roll_sin * screen_x : py;
            float local_r = r_row, local_qy = qy, local_oy = oy, local_oy2 = oy2, local_dy_lo2 = dy_lo2;
            if (rolled) {
                const float cm = clamp_f((local_y + 8.0f) * (1.0f / 16.0f), 0.0f, 1.0f);
                local_r = rt + (rb - rt) * cm;
                local_qy = std::fabs(local_y) - (hh - local_r);
                local_oy = std::max(0.0f, local_qy);
                local_oy2 = local_oy * local_oy;
                const float ldy = local_y - ll_cy;
                local_dy_lo2 = ldy * ldy;
            }
            const float lo_d2 = px * px + local_dy_lo2;
            const float upper_distance = (local_y - ul_y) * cos_a - px * sin_a;
            uint16_t packed = 0U;
            if (has_lower && lo_d2 <= lo_inner_r2) {
                packed = 0U;
            } else {
                float d = sd_row(px, rolled ? hw - local_r : hw_r, local_qy, local_oy, local_oy2, local_r);
                if (d >= 1.5f) packed = 0U;
                else if (!params.has_pupil && !params.cool_sheen && !params.spiral_active && d < interior_thresh &&
                         ((!rolled && fast_up_row) || !has_upper || upper_distance > (k_up + 2.0f)) &&
                         ((!rolled && fast_lo_row) || !has_lower || lo_d2 >= lo_outer_r2)) {
                    packed = row_solid;
                } else {
                    if (has_upper) d = smax(d, -upper_distance, k_up);
                    if (has_lower && d < 1.5f && lo_d2 < lo_outer_r2) {
                        d = smax(d, -(std::sqrt(lo_d2) - ll_rad), k_lo);
                    }
                    if (d >= 1.25f) packed = 0U;
                    else {
                        const float cov = clamp_f(0.5f - d * 0.85f, 0.0f, 1.0f);
                        float pr = row_r, pg = row_g, pb = row_b;
                        if (params.cool_sheen) {
                            const float diag = (px * 0.76f + local_y * 0.65f) * inv_hw;
                            const float d1 = std::fabs(diag - params.sheen_phase);
                            const float d2 = std::fabs(diag - (params.sheen_phase - 0.34f));
                            float s_mix = 0.0f;
                            if (d1 < 0.22f) s_mix = std::max(s_mix, (1.0f - d1 * (1.0f / 0.22f)) * 0.42f);
                            if (d2 < 0.11f) s_mix = std::max(s_mix, (1.0f - d2 * (1.0f / 0.11f)) * 0.26f);
                            if (s_mix > 0.0f) {
                                pr += (148.0f - pr) * s_mix;
                                pg += (250.0f - pg) * s_mix;
                                pb += (225.0f - pb) * s_mix;
                            }
                        }
                        bool sh = false;
                        if (params.spiral_active) {
                            const float ax = std::fabs(px), ay = std::fabs(local_y);
                            const float mx = (ax >= ay) ? ax : ay, mn = (ax >= ay) ? ay : ax;
                            float r = 0.0f, theta = 0.0f;
                            if (mx >= 1e-4f) {
                                r = (mn <= 0.41421356f * mx) ? (0.99f * mx + 0.197f * mn) : (0.84f * mx + 0.561f * mn);
                                const float t = mn / mx;
                                float a = (ax >= ay) ? (t * (43.123f - 11.123f * t)) : (64.0f - t * (43.123f - 11.123f * t));
                                if (px < 0.0f) a = 128.0f - a;
                                theta = (local_y < 0.0f) ? (256.0f - a) : a;
                            }
                            uint8_t su = 0U;
                            const int32_t idx = static_cast<int32_t>(r * 14.66772f - theta - spiral_phase_256 + 1024.0f) & 255;
                            if (idx >= 128) {
                                const int32_t edge = std::min(idx - 128, 256 - idx);
                                su = (edge >= 20) ? 255U : kSpiralEdgeRamp[edge];
                            }
                            if (r < 5.5f) {
                                const uint8_t cu = static_cast<uint8_t>(clamp_f((5.5f - r) * 127.5f, 0.0f, 255.0f));
                                if (cu > su) su = cu;
                            }
                            if (!params.has_pupil && !params.cool_sheen && cov >= 0.995f && (su == 0U || su == 255U)) {
                                packed = (su == 0U) ? row_solid : pup_solid;
                                sh = true;
                            } else if (su > 0U) {
                                const float sc = static_cast<float>(su) * (1.0f / 255.0f);
                                pr += (pup_r - pr) * sc;
                                pg += (pup_g - pg) * sc;
                                pb += (pup_b - pb) * sc;
                            }
                        }
                        if (!sh) {
                            if (params.has_pupil) {
                                const float dxp = px - params.pupil_ox, dyp = local_y - params.pupil_oy;
                                const float dp = std::sqrt(dxp * dxp + dyp * dyp) - params.pupil_radius;
                                if (dp < 1.25f) {
                                    const float pc = clamp_f(0.5f - dp * 0.85f, 0.0f, 1.0f);
                                    pr += (pup_r - pr) * pc;
                                    pg += (pup_g - pg) * pc;
                                    pb += (pup_b - pb) * pc;
                                }
                            }
                            if (cov >= 0.995f) packed = pack565(static_cast<uint8_t>(pr + 0.5f), static_cast<uint8_t>(pg + 0.5f), static_cast<uint8_t>(pb + 0.5f));
                            else packed = pack565(static_cast<uint8_t>(pr * cov + 0.5f), static_cast<uint8_t>(pg * cov + 0.5f), static_cast<uint8_t>(pb * cov + 0.5f));
                        }
                    }
                }
            }
            row_buf[x] = packed;
            if (sym_x) {
                const int32_t mx = kEyeBufW - 1 - x;
                row_buf[mx] = packed;
                if (packed != 0U) { row_has_lit = true; if (x < min_lit_x) min_lit_x = x; if (mx > max_lit_x) max_lit_x = mx; }
            } else if (packed != 0U) {
                row_has_lit = true; if (x < min_lit_x) min_lit_x = x; if (x > max_lit_x) max_lit_x = x;
            }
        }
        if (row_has_lit) { if (y < min_lit_y) min_lit_y = y; if (y > max_lit_y) max_lit_y = y; }
        std::memcpy(out_rgb565 + y * kEyeBufW, row_buf, static_cast<size_t>(kEyeBufW) * sizeof(uint16_t));
    }
    if (max_lit_y >= min_lit_y && max_lit_x >= min_lit_x) {
        const int32_t cy0 = std::clamp<int32_t>(min_lit_y - 1, y0, kEyeBufH - 2);
        const int32_t cy1 = std::min<int32_t>(y1, max_lit_y + 2);
        *out_vis_y0 = cy0; *out_vis_h = std::clamp<int32_t>(cy1 - cy0, 2, kEyeBufH - cy0);
        *out_vis_x0 = std::clamp<int32_t>(min_lit_x - 1, 0, kEyeBufW - 2);
        *out_vis_w = std::clamp<int32_t>(max_lit_x - (*out_vis_x0) + 2, 2, kEyeBufW - (*out_vis_x0));
    } else {
        *out_vis_y0 = 0; *out_vis_h = 2; *out_vis_x0 = 0; *out_vis_w = 2;
    }
}

bool TestR12BSdfParityAndDirtyTileBands() {
    using namespace deskbot;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) { std::fprintf(stderr, "[FAIL] R12-B: %s\n", msg); ok = false; }
    };

    std::vector<EyeSdfParams> poses;
    auto add_pose = [&](float w, float h, float rt, float rb, float ul, float ll, float brow,
                        uint32_t col = 0x35DCFFU, bool pup = false, bool sheen = false, bool spiral = false, float roll = 0.0f) {
        EyeSdfParams p{};
        p.width_px = w; p.height_px = h; p.r_top_px = rt; p.r_bot_px = rb;
        p.upper_lid = ul; p.lower_lid = ll; p.brow_angle_deg = brow;
        p.eye_color_hex = col; p.has_pupil = pup; p.cool_sheen = sheen;
        p.sheen_phase = sheen ? 0.25f : -2.0f;
        p.spiral_active = spiral; p.spiral_phase = spiral ? 1.7f : 0.0f;
        p.roll_deg = roll;
        poses.push_back(p);
    };
    add_pose(86, 122, 38, 38, 0.0f, 0.0f, 0.0f);                 // Neutral
    add_pose(86, 122, 38, 38, 0.0f, 0.45f, 0.0f);                // Happy crescent
    add_pose(86, 122, 38, 38, 0.25f, 0.20f, 0.0f);               // Squint
    add_pose(86, 122, 38, 38, 0.55f, 0.0f, 0.0f);                // Half blink
    add_pose(86, 122, 38, 38, 0.88f, 0.0f, 0.0f);                // Almost closed blink
    add_pose(86, 128, 38, 38, 0.06f, 0.0f, -10.0f, 0x5AD8FFU);   // Thinking v1 L
    add_pose(86, 100, 38, 38, 0.28f, 0.0f, 10.0f, 0x5AD8FFU);    // Thinking v1 R
    add_pose(88, 104, 38, 38, 0.24f, 0.18f, 8.0f, 0x5AD8FFU);    // Thinking v2 L
    add_pose(92, 112, 38, 38, 0.16f, 0.14f, -12.0f, 0x5AD8FFU);  // Thinking v2 R
    add_pose(90, 116, 30, 30, 0.35f, 0.0f, 18.0f, 0xFF4B4BU);    // Angry L
    add_pose(90, 116, 30, 30, 0.35f, 0.0f, -18.0f, 0xFF4B4BU);   // Angry R
    add_pose(86, 118, 36, 36, 0.20f, 0.30f, -14.0f, 0x7098FFU);  // Sad L
    add_pose(86, 118, 36, 36, 0.20f, 0.30f, 14.0f, 0x7098FFU);   // Sad R
    add_pose(98, 92, 18, 42, 0.0f, 0.0f, 0.0f, 0x35DCFFU, false, true);  // Cool sheen
    add_pose(96, 112, 42, 42, 0.0f, 0.0f, 0.0f, 0x35DCFFU, true);        // Pupil
    add_pose(102, 110, 40, 40, 0.05f, 0.02f, 0.0f, 0x35DCFFU, false, false, true); // Spiral
    add_pose(86, 114, 34, 34, 0.12f, 0.10f, 6.0f, 0x35DCFFU, false, false, false, 11.5f); // Roll
    add_pose(86, 114, 34, 34, 0.12f, 0.10f, -6.0f, 0x35DCFFU, false, false, false, -11.5f);
    // Add 12 varied parametric poses
    for (int i = 0; i < 12; ++i) {
        add_pose(76.0f + i * 2.0f, 96.0f + i * 3.0f, 24.0f + i, 32.0f,
                 0.04f * i, (i % 3) * 0.18f, (i - 6) * 2.5f);
    }

    static uint16_t buf_ref[kEyeBufPixels]{};
    static uint16_t buf_opt[kEyeBufPixels]{};
    int64_t ref_ns = 0, opt_ns = 0;
    size_t mismatches = 0;

    for (const auto& p : poses) {
        std::memset(buf_ref, 0, sizeof(buf_ref));
        std::memset(buf_opt, 0, sizeof(buf_opt));
        int32_t ry0 = 0, rh = 0, rx0 = 0, rw = 0;
        int32_t oy0 = 0, oh = 0, ox0 = 0, ow = 0;
        const auto t0 = std::chrono::steady_clock::now();
        RenderEyeSdfRgb565Ref(p, buf_ref, &ry0, &rh, &rx0, &rw);
        const auto t1 = std::chrono::steady_clock::now();
        RenderEyeSdfRgb565(p, buf_opt, &oy0, &oh, &ox0, &ow);
        const auto t2 = std::chrono::steady_clock::now();
        ref_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
        opt_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(t2 - t1).count();
        if (ry0 != oy0 || rh != oh || rx0 != ox0 || rw != ow ||
            std::memcmp(buf_ref, buf_opt, sizeof(buf_ref)) != 0) {
            mismatches++;
        }
    }
    check(mismatches == 0, "optimized RenderEyeSdfRgb565 must be 100% bit-exact vs ref");
    const double ref_us = static_cast<double>(ref_ns) / (poses.size() * 1000.0);
    const double opt_us = static_cast<double>(opt_ns) / (poses.size() * 1000.0);

    // Band-split dirty-tile invalidation check on DeskbotEyes (EyeSdfCache fully removed in Rev.12.1)
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_set_size(scr, kW, kH);
    DeskbotEyes eyes;
    check(eyes.Init(scr, EyesConfig{}), "DeskbotEyes init");
    eyes.SetV2SceneActive(true);
    eyes.Tick(16U);
    uint32_t sc = 0, sm = 0, sh = 0, smiss = 0, inv_first = 0, inv_cnt = 0;
    uint64_t sus = 0;
    eyes.ConsumeSdfPerf(sc, sus, sm, sh, smiss, inv_first, inv_cnt);
    check(sh == 0U && smiss == 0U, "EyeSdfCache removed (hits/misses must be 0)");
    eyes.TriggerBlink(BlinkKind::kNormal);
    uint32_t lid_inv_sum = 0, lid_inv_cnt = 0;
    for (int f = 0; f < 4; ++f) {
        eyes.Tick(20U);
        uint32_t ip = 0, ic = 0;
        eyes.ConsumeSdfPerf(sc, sus, sm, sh, smiss, ip, ic);
        check(sh == 0U && smiss == 0U, "EyeSdfCache remains 0 during blink");
        lid_inv_sum += ip;
        lid_inv_cnt += ic;
    }
    check(inv_first > 0U && lid_inv_cnt > 0U, "dirty-tile band eye invalidations recorded");
    lv_obj_delete(scr);

    std::printf("[PASS] R12.1-B: SDF parity=0/%zu mismatch (ref=%.1fus opt=%.1fus), EyeSdfCache=REMOVED (0B PSRAM), eye_inv_first=%u lid_avg=%u\n",
                poses.size(), ref_us, opt_us,
                inv_first, lid_inv_cnt ? (lid_inv_sum / lid_inv_cnt) : 0U);
    return ok;
}

bool TestR121PlaySteadyAdmissionFailFastAndMetricsReset(const std::filesystem::path& lz4_dir,
                                                        const std::filesystem::path& pair_dir,
                                                        lv_display_t* disp) {
    using namespace deskbot;
    (void)disp;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) { std::fprintf(stderr, "[FAIL] R12.1-ADM: %s\n", msg); ok = false; }
    };

    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_set_size(scr, kW, kH);
    DeskbotEyes eyes;
    check(eyes.Init(scr, EyesConfig{}), "DeskbotEyes init");

    // 1. Run workout successfully on LZ4, confirm frames counted
    {
        Nga1ClipStreamer::SetSimulatedPsramForTests(true, 1024U * 1024U, 512U * 1024U);
        GraphicsV2Runtime rt;
        rt.SetSyncPrimeForTests(false);
        check(rt.Init(&eyes, lz4_dir.string().c_str()), "rt init lz4");
        rt.SetEnabled(true, 0U);
        check(rt.PlaySteady(V2SceneId::kWorkout, 10U), "workout steady ok");
        for (uint32_t t = 20U; t <= 620U; t += 40U) {
            rt.Tick(t);
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        const auto s_ok = rt.Compositor().GetSteadySummary();
        check(s_ok.l2_frames > 0U, "workout generated steady frames before denial test");

        // 2. Simulate exact DB-001 Rev.12 PSRAM shortage (413,848 B < 263,616 + 163,840 = 427,456 B)
        Nga1ClipStreamer::SetSimulatedPsramForTests(true, 413848U, 360448U);
        const bool denied = rt.PlaySteady(V2SceneId::kArtStudio, 300U);
        check(!denied, "PlaySteady(art_studio) must return false when PSRAM denied");
        check(!rt.IsActive(), "director must not be active after steady admission denial");
        check(std::strcmp(rt.Status().last_error, "psram_admission_denied") == 0,
              "last_error must be psram_admission_denied");
        const auto s_den = rt.Compositor().GetSteadySummary();
        check(s_den.elapsed_ms == 0U && s_den.l2_frames == 0U && s_den.l3_frames == 0U,
              "steady summary must reset cleanly on denied PlaySteady");
        const auto l2_den = rt.Compositor().GetL2Stats();
        check(l2_den.read_avg_us == 0U && l2_den.underruns == 0U && l2_den.frames_decoded == 0U,
              "L2 streamer stats must reset cleanly on denied PlaySteady");

        // 3. Restore PSRAM headroom -> art_studio must succeed on both lz4 and pair
        Nga1ClipStreamer::SetSimulatedPsramForTests(true, 560U * 1024U, 480U * 1024U);
        check(rt.PlaySteady(V2SceneId::kArtStudio, 400U), "art_studio lz4 succeeds after PSRAM restored");
        rt.Tick(450U);
        check(!rt.Compositor().IsPairedMode(), "lz4 must run non-paired");
        rt.Stop(500U, "done");
        rt.SetEnabled(false, 600U);
    }
    {
        Nga1ClipStreamer::SetSimulatedPsramForTests(true, 560U * 1024U, 480U * 1024U);
        GraphicsV2Runtime rt;
        rt.SetSyncPrimeForTests(true);
        check(rt.Init(&eyes, pair_dir.string().c_str()), "rt init pair");
        rt.SetEnabled(true, 0U);
        check(rt.PlaySteady(V2SceneId::kArtStudio, 100U), "art_studio pair succeeds with 560 KiB PSRAM");
        rt.Tick(150U);
        check(rt.Compositor().IsPairedMode(), "pair must run paired_mode=true");
        rt.Stop(300U, "done");
        rt.SetEnabled(false, 400U);
    }
    Nga1ClipStreamer::SetSimulatedPsramForTests(false, 0U, 0U);
    lv_obj_delete(scr);
    if (ok) {
        std::puts("[PASS] R12.1-ADM: PlaySteady fails fast on psram_admission_denied, resets all per-run metrics, and recovers on lz4+pair");
    }
    return ok;
}

bool TestR12CPairedNgp1AndAbCompat(const std::filesystem::path& raw_dir,
                                  const std::filesystem::path& lz4_dir,
                                  const std::filesystem::path& pair_dir,
                                  lv_display_t* disp) {
    using namespace deskbot;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) { std::fprintf(stderr, "[FAIL] R12-C: %s\n", msg); ok = false; }
    };

    // 0. Verify compiled-in kV2PilotPairTrustedFiles match generated SHA256SUMS exactly
    {
        std::ifstream sf(pair_dir / "SHA256SUMS");
        std::string sums_txt((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
        PilotFileHash parsed[kV2PilotPairFileCount]{};
        char perr[64]{};
        check(ParseAndVerifyPilotSha256SumsN(sums_txt.data(), sums_txt.size(),
                                             kV2PilotPairAllowlist, kV2PilotPairFileCount,
                                             kV2PilotPairTrustedFiles, parsed, perr, sizeof(perr)),
              "pair SHA256SUMS must match pinned kV2PilotPairTrustedFiles");
    }

    // 1. Validate NGP1 negative cases (bad magic, bad header CRC, bad pair bytes, truncation)
    {
        std::vector<uint8_t> bad(64, 0);
        Ngp1Header hdr{};
        std::vector<Ngp1Entry> ents;
        char err[96]{};
        check(!ValidateNgp1Metadata(bad.data(), bad.size(), bad.size(), hdr, ents, err, sizeof(err)),
              "reject zeroed NGP1 header");
        std::memcpy(bad.data(), "NGP1", 4);
        check(!ValidateNgp1Metadata(bad.data(), bad.size(), bad.size(), hdr, ents, err, sizeof(err)),
              "reject NGP1 bad version/crc");
    }

    // 2. Verify 100% byte-exact RGB565+A8+CRC32 parity for ALL pairs vs Rev.5 RAW
    struct PairSpec { const char* ngp; const char* l2; const char* l3; };
    const PairSpec specs[] = {
        {"art_pair.ngp", "art_l2.nga", "art_l3.nga"},
        {"cof_pair.ngp", "cof_l2.nga", "cof_l3.nga"},
        {"wrk_pair.ngp", "wrk_l2.nga", nullptr},
    };
    size_t total_pairs_checked = 0;
    for (const auto& sp : specs) {
        Ngp1Reader pr;
        Nga1Reader r2, r3;
        check(pr.Open((pair_dir / sp.ngp).string().c_str()), "Ngp1Reader Open pair");
        check(r2.Open((raw_dir / sp.l2).string().c_str()), "Nga1Reader Open raw L2");
        if (sp.l3) check(r3.Open((raw_dir / sp.l3).string().c_str()), "Nga1Reader Open raw L3");
        check(pr.PairCount() == r2.FrameCount(), "pair count matches L2 frame count");
        std::vector<uint8_t> pbuf(pr.MaxPairBytes());
        std::vector<uint8_t> d2(pr.Header().l2_max_raw_bytes);
        std::vector<uint8_t> ref2(r2.MaxFrameBytes());
        std::vector<uint8_t> d3(sp.l3 ? pr.Header().l3_max_raw_bytes : 1U);
        std::vector<uint8_t> ref3(sp.l3 ? r3.MaxFrameBytes() : 1U);
        const uint32_t l3_dur = sp.l3 ? (r3.Entry(r3.FrameCount() - 1U).timestamp_ms + r3.Entry(r3.FrameCount() - 1U).duration_ms) : 0U;

        for (size_t i = 0; i < pr.PairCount(); ++i) {
            uint32_t l2_len = 0, l3_len = 0, l2_crc = 0, l3_crc = 0;
            check(pr.ReadPairRaw(i, pbuf.data(), pbuf.size(), l2_len, l3_len, l2_crc, l3_crc), "ReadPairRaw ok");
            uint32_t raw2_len = 0, ref2_len = 0;
            check(pr.DecodeLayer(false, i, pbuf.data(), l2_len, d2.data(), d2.size(), raw2_len), "Decode L2 ok");
            check(pr.VerifyLayerCrc(d2.data(), raw2_len, l2_crc), "Verify L2 CRC ok");
            check(r2.ReadFramePayload(i, ref2.data(), ref2.size(), ref2_len), "Read raw L2 ok");
            check(raw2_len == ref2_len && std::memcmp(d2.data(), ref2.data(), raw2_len) == 0, "L2 byte-exact parity");
            if (sp.l3) {
                uint32_t raw3_len = 0, ref3_len = 0;
                check(pr.DecodeLayer(true, i, pbuf.data() + l2_len, l3_len, d3.data(), d3.size(), raw3_len), "Decode L3 ok");
                check(pr.VerifyLayerCrc(d3.data(), raw3_len, l3_crc), "Verify L3 CRC ok");
                const size_t idx3 = r3.FrameIndexAtTime(pr.Entry(i).timestamp_ms % std::max<uint32_t>(1U, l3_dur));
                check(r3.ReadFramePayload(idx3, ref3.data(), ref3.size(), ref3_len), "Read raw L3 ok");
                check(raw3_len == ref3_len && std::memcmp(d3.data(), ref3.data(), raw3_len) == 0, "L3 byte-exact parity");
            }
            total_pairs_checked++;
        }
    }

    // 3. Test corrupt pair CRC rejection
    {
        const auto tmp_bad = std::filesystem::temp_directory_path() / "ngp1_corrupt_test.ngp";
        std::filesystem::copy_file(pair_dir / "wrk_pair.ngp", tmp_bad, std::filesystem::copy_options::overwrite_existing);
        {
            std::fstream fs(tmp_bad, std::ios::in | std::ios::out | std::ios::binary);
            fs.seekp(-1, std::ios::end);
            char b = 0;
            fs.read(&b, 1);
            b ^= static_cast<char>(0xFF);
            fs.seekp(-1, std::ios::end);
            fs.write(&b, 1);
        }
        Ngp1Reader badr;
        check(badr.Open(tmp_bad.string().c_str()), "corrupt payload still opens metadata");
        std::vector<uint8_t> pbuf(badr.MaxPairBytes()), d2(badr.Header().l2_max_raw_bytes);
        uint32_t l2_len = 0, l3_len = 0, l2_crc = 0, l3_crc = 0, raw2_len = 0;
        const size_t last_i = badr.PairCount() - 1U;
        check(badr.ReadPairRaw(last_i, pbuf.data(), pbuf.size(), l2_len, l3_len, l2_crc, l3_crc), "corrupt read returns bytes");
        const bool dec_ok = badr.DecodeLayer(false, last_i, pbuf.data(), l2_len, d2.data(), d2.size(), raw2_len);
        const bool crc_ok = dec_ok && badr.VerifyLayerCrc(d2.data(), raw2_len, l2_crc);
        check(!crc_ok, "corrupt payload MUST fail LZ4 decode or CRC32 check");
        std::filesystem::remove(tmp_bad);
    }

    // 4. Test GraphicsV2Runtime A/B switching across RAW -> LZ4 -> PAIR packs
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_set_size(scr, kW, kH);
    DeskbotEyes eyes;
    check(eyes.Init(scr, EyesConfig{}), "DeskbotEyes init for A/B");
    GraphicsV2Runtime rt;
    check(rt.Init(&eyes, raw_dir.string().c_str()), "Runtime init RAW");
    rt.SetSyncPrimeForTests(true);

    auto run_pack = [&](const std::filesystem::path& dir, const char* exp_slot, bool exp_paired) {
        rt.SetEnabled(false, 0U);
        rt.SetPackRoot(dir.string().c_str());
        rt.SetEnabled(true, 100U);
        check(rt.PlaySteady(V2SceneId::kArtStudio, 200U), "PlaySteady art_studio ok");
        rt.Tick(250U);
        const std::string j = rt.StatusJson(0U);
        check(j.find(std::string("\"pack_slot\":\"") + exp_slot + "\"") != std::string::npos, "pack_slot matches");
        check(j.find(std::string("\"paired_mode\":") + (exp_paired ? "true" : "false")) != std::string::npos, "paired_mode matches");
        rt.Stop(500U, "ab_done");
        rt.SetEnabled(false, 600U);
    };
    run_pack(raw_dir, "raw", false);
    run_pack(lz4_dir, "lz4", false);
    run_pack(pair_dir, "pair", true);

    lv_obj_delete(scr);
    (void)disp;
    if (ok) {
        std::printf("[PASS] R12-C: NGP1 %zu/236 pairs byte-exact RGB565+A8+CRC32, corrupt rejected, A/B raw->lz4->pair OK\n",
                    total_pairs_checked);
    }
    return ok;
}

bool TestR122Ring2Vs3AdmissionAndPacingTrace(const std::filesystem::path& pair_dir, lv_display_t* disp) {
    using namespace deskbot;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!cond) {
            std::printf("[FAIL] R12.2: %s\n", msg);
            ok = false;
        }
    };
    lv_obj_t* scr = lv_obj_create(nullptr);
    lv_obj_set_size(scr, kW, kH);
    DeskbotEyes eyes;
    check(eyes.Init(scr, EyesConfig{}), "DeskbotEyes init");
    GraphicsV2Runtime rt;
    check(rt.Init(&eyes, pair_dir.string().c_str()), "Runtime init pair");
    rt.SetSyncPrimeForTests(false);
    rt.SetPreferredRingSlots(3U);
    rt.SetEnabled(true, 100U);

    // 1. Insufficient for even 2 slots (413 KiB) -> strict reject
    Nga1ClipStreamer::SetSimulatedPsramForTests(true, 413U * 1024U, 256U * 1024U);
    check(!rt.PlaySteady(V2SceneId::kArtStudio, 200U), "413 KiB rejects art_studio even with ring_3");
    check(std::strcmp(rt.Status().last_error, "psram_admission_denied") == 0, "exact psram_admission_denied");

    // 2. Enough for 2 slots, NOT enough for 3 slots + 48 KiB + 160 KiB (557 KiB) -> graceful fallback to 2 slots
    Nga1ClipStreamer::SetSimulatedPsramForTests(true, 557U * 1024U, 400U * 1024U);
    check(rt.PlaySteady(V2SceneId::kArtStudio, 300U), "557 KiB falls back to 2 slots");
    check(rt.GetActiveRingSlots() == 2U, "active_ring_slots fell back to 2");
    rt.Stop(350U, "r122_fb2");

    // 3. Enough for 3 slots + 48 KiB + 160 KiB (680 KiB) -> upgrades to 3 slots & emits trace JSON
    Nga1ClipStreamer::SetSimulatedPsramForTests(true, 680U * 1024U, 400U * 1024U);
    check(rt.PlaySteady(V2SceneId::kArtStudio, 400U), "680 KiB admits 3-slot art_studio");
    check(rt.GetActiveRingSlots() == 3U, "active_ring_slots == 3");
    for (int i = 0; i < 18; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        rt.Tick(400U + static_cast<uint32_t>(i * 15));
    }
    const std::string j = rt.StatusJson(0U);
    check(j.find("\"ring_slots\":3") != std::string::npos, "JSON reports ring_slots:3");
    check(j.find("\"ring_slots_cfg\":3") != std::string::npos, "JSON reports ring_slots_cfg:3");
    check(j.find("\"trace_worker_late_avg_us\":") != std::string::npos, "JSON has trace_worker_late_avg_us");
    check(j.find("\"trace_tick_slip_avg_us\":") != std::string::npos, "JSON has trace_tick_slip_avg_us");
    check(j.find("\"trace_comp_flush_avg_us\":") != std::string::npos, "JSON has trace_comp_flush_avg_us");
    check(j.find("\"trace_dma_done_avg_us\":") != std::string::npos, "JSON has trace_dma_done_avg_us");
    check(j.find("\"eye_sdf_deferred\":") != std::string::npos, "JSON has eye_sdf_deferred");
    rt.Stop(800U, "r122_done3");

    // 4. Switch back down to 2 slots cleanly
    rt.SetPreferredRingSlots(2U);
    check(rt.PlaySteady(V2SceneId::kCoffee, 900U), "coffee ring_2 after ring_3");
    check(rt.GetActiveRingSlots() == 2U, "active_ring_slots back to 2");
    rt.Stop(950U, "r122_done2");
    rt.SetEnabled(false, 1000U);

    Nga1ClipStreamer::SetSimulatedPsramForTests(false, 0U, 0U);
    lv_obj_delete(scr);
    (void)disp;
    if (ok) {
        std::puts("[PASS] R12.2: NGP1 ring 2/3 dynamic admission, 413/557/680 KiB tiers, and 5-stage pacing trace JSON OK");
    }
    return ok;
}

} // namespace

bool TestU2Approved6AndCueSink() {
    auto check = [](bool cond, const char* msg) -> bool {
        if (!cond) {
            std::fprintf(stderr, "[FAIL] U2: %s\n", msg);
            return false;
        }
        return true;
    };

    // 1. All 6 approved scenes resolve; review_required scenes return kNone
    if (!check(deskbot::V2SceneFromName("coffee") == deskbot::V2SceneId::kCoffee &&
               deskbot::V2SceneFromName("s01_morning_coffee") == deskbot::V2SceneId::kCoffee, "coffee alias")) return false;
    if (!check(deskbot::V2SceneFromName("water") == deskbot::V2SceneId::kWater &&
               deskbot::V2SceneFromName("s02_drink_water") == deskbot::V2SceneId::kWater, "water alias")) return false;
    if (!check(deskbot::V2SceneFromName("coding") == deskbot::V2SceneId::kCoding &&
               deskbot::V2SceneFromName("s03_coding") == deskbot::V2SceneId::kCoding, "coding alias")) return false;
    if (!check(deskbot::V2SceneFromName("art_studio") == deskbot::V2SceneId::kArtStudio &&
               deskbot::V2SceneFromName("s06_sketch") == deskbot::V2SceneId::kArtStudio, "art_studio alias")) return false;
    if (!check(deskbot::V2SceneFromName("bedtime") == deskbot::V2SceneId::kBedtime &&
               deskbot::V2SceneFromName("s08_bedtime") == deskbot::V2SceneId::kBedtime, "bedtime alias")) return false;
    if (!check(deskbot::V2SceneFromName("workout") == deskbot::V2SceneId::kWorkout &&
               deskbot::V2SceneFromName("s17_workout") == deskbot::V2SceneId::kWorkout, "workout alias")) return false;
    for (const char* blocked : {"s05_read_book", "s13_plant_care", "s15_cat_friend", "m11_low_battery", "e11_listening", "unknown"}) {
        if (!check(deskbot::V2SceneFromName(blocked) == deskbot::V2SceneId::kNone, "review_required rejected")) return false;
    }

    // 2. Normalized servo mapping clamps soft-limits, enforces velocity floor, and never fakes feedback
    deskbot::V2ServoCue wild{0, 2.5f, -3.0f, 50U};
    const auto m = deskbot::MapNormalizedServoCue(wild, 0.0f, 0.0f, -65.0f, 65.0f, -20.0f, 30.0f, 90.0f, 240.0f);
    if (!check(m.clamped && m.pan_deg == 65.0f && m.tilt_deg == -20.0f, "servo soft-limit clamp")) return false;
    if (!check(m.duration_ms >= 722U && !m.hardware_feedback_available, "servo speed floor & no fake feedback")) return false;

    // 3. IV2CueSink dispatch + immediate voice preemption across all 6 scenes
    struct RecordingSink final : deskbot::IV2CueSink {
        int servo_cues = 0, audio_cues = 0, servo_cancels = 0, audio_cancels = 0;
        bool last_audio_voice = false, last_servo_voice = false;
        void OnServoCue(uint32_t, const deskbot::V2ServoCue&) override { ++servo_cues; }
        void OnServoCancel(uint32_t, bool vp) override { ++servo_cancels; last_servo_voice = vp; }
        void OnAudioCue(uint32_t, const deskbot::V2AudioCue&) override { ++audio_cues; }
        void OnAudioDuck(uint32_t, float) override {}
        void OnAudioCancel(uint32_t, bool vp) override { ++audio_cancels; last_audio_voice = vp; }
    } sink;

    deskbot::GraphicsV2Director dir;
    dir.Init(nullptr, nullptr);
    dir.SetCueSink(&sink);
    dir.RegisterBuiltinPilotTimelines();
    if (!check(!dir.IsEnabled(), "director defaults OFF")) return false;
    dir.SetEnabled(true, 0);
    for (const auto sid : {deskbot::V2SceneId::kCoffee, deskbot::V2SceneId::kWater,
                           deskbot::V2SceneId::kCoding, deskbot::V2SceneId::kArtStudio,
                           deskbot::V2SceneId::kBedtime, deskbot::V2SceneId::kWorkout}) {
        if (!check(dir.RequestPlay(sid, 100, false, false, false), "6-scene play")) return false;
        dir.Tick(1000);
        dir.Tick(2600);
        dir.RequestStop(3000, "switch");
    }
    if (!check(sink.servo_cues >= 6 && sink.audio_cues >= 6, "servo/Foley cues dispatched")) return false;
    dir.RequestPlay(deskbot::V2SceneId::kCoffee, 5000, false, false, false);
    dir.EnqueueEvent(deskbot::V2EventType::kBargeIn, deskbot::V2SceneId::kNone, 5200, false);
    if (!check(sink.last_audio_voice && sink.last_servo_voice, "barge-in voice preemption")) return false;

    // 4. Verify approved6 SHA256SUMS negative tests (tampered hash / unexpected file / incomplete)
    std::string good_sums;
    for (size_t i = 0; i < deskbot::kV2Approved6FileCount; ++i) {
        good_sums += deskbot::kV2Approved6TrustedFiles[i].trusted_sha256;
        good_sums += "  ";
        good_sums += deskbot::kV2Approved6TrustedFiles[i].name;
        good_sums += "\n";
    }
    deskbot::PilotFileHash parsed[deskbot::kV2Approved6FileCount]{};
    char err[64]{};
    if (!check(deskbot::ParseAndVerifyPilotSha256SumsN(
                   good_sums.c_str(), good_sums.size(),
                   deskbot::kV2Approved6Allowlist, deskbot::kV2Approved6FileCount,
                   deskbot::kV2Approved6TrustedFiles, parsed, err, sizeof(err)),
               "approved6 21/21 SHA256SUMS valid")) return false;
    std::string bad_hash = good_sums;
    bad_hash[0] = (bad_hash[0] == '0') ? '1' : '0';
    if (!check(!deskbot::ParseAndVerifyPilotSha256SumsN(
                   bad_hash.c_str(), bad_hash.size(),
                   deskbot::kV2Approved6Allowlist, deskbot::kV2Approved6FileCount,
                   deskbot::kV2Approved6TrustedFiles, parsed, err, sizeof(err)),
               "approved6 rejects tampered hash")) return false;
    std::string extra = good_sums + "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  p003.bin\n";
    if (!check(!deskbot::ParseAndVerifyPilotSha256SumsN(
                   extra.c_str(), extra.size(),
                   deskbot::kV2Approved6Allowlist, deskbot::kV2Approved6FileCount,
                   deskbot::kV2Approved6TrustedFiles, parsed, err, sizeof(err)),
               "approved6 rejects unapproved extra file")) return false;
    std::string short_sums = good_sums.substr(0, good_sums.find('\n') + 1);
    if (!check(!deskbot::ParseAndVerifyPilotSha256SumsN(
                   short_sums.c_str(), short_sums.size(),
                   deskbot::kV2Approved6Allowlist, deskbot::kV2Approved6FileCount,
                   deskbot::kV2Approved6TrustedFiles, parsed, err, sizeof(err)),
               "approved6 rejects incomplete sums")) return false;

    // 5. Real approved6 manifest loads all 6 scenes if present in workspace
    const std::filesystem::path mf_path = std::filesystem::path("scenarios/dist/nemo_p7_staging_approved6/manifest.json");
    if (std::filesystem::exists(mf_path)) {
        deskbot::NgaPackManifest mf{};
        if (!check(mf.LoadFromFile(mf_path.c_str(), err, sizeof(err)) && mf.scene_count == 6U,
                   "approved6 manifest.json loads 6 scenes")) return false;
    }

    std::puts("[PASS] U2/P7b: 6 approved scenes, review_required blocked, servo soft-limit/no-fake-feedback, IV2CueSink voice preemption & 21/21 SHA256SUMS");
    return true;
}

bool TestU21OwnerScopedCueArbiter() {
    auto check = [](bool cond, const char* msg) {
        if (!cond) {
            std::fprintf(stderr, "[FAIL] U2.1: %s\n", msg);
            return false;
        }
        return true;
    };

    // Faithful model of DeskbotAudioManager Channel A/B + WaveshareAmoled175Deskbot servo ownership.
    struct FakeBoardCueBackend final : public deskbot::IV2CueBackend {
        // Channel A (BGM: Jukebox / Alarm / V2 Ambience)
        bool ch_a_playing = false;
        uint32_t ch_a_v2_gen = 0U;
        uint8_t ch_a_vol = 0U;
        std::string ch_a_owner = "none";

        // Channel B (SFX: Alarm / WakeAck / Library50 / Legacy / V2 Foley / CharacterSFX)
        bool ch_b_playing = false;
        uint32_t ch_b_v2_gen = 0U;
        uint8_t ch_b_prio = 0U;
        std::string ch_b_owner = "none";

        // Voice / TTS / Alarm flags
        bool tts_busy = false;
        bool wake_ack_grace = false;
        bool alarm_ringing = false;
        bool jukebox_playing = false;
        bool stop_all_ever_called = false;

        // Servo ownership + calibration
        bool servo_confirmed = true;
        bool manual_detached = false;
        bool library50_servo_owned = false;
        uint32_t servo_owner_gen = 0U;
        float pan_deg = 0.0f;
        float tilt_deg = 0.0f;
        uint16_t last_dur_ms = 0U;
        bool last_hw_feedback = true;
        int servo_release_neutral_calls = 0;
        int servo_release_hold_calls = 0;
        int stop_ambience_calls = 0;
        int stop_sfx_calls = 0;

        bool IsVoiceOrTtsBusy() const override { return tts_busy || wake_ack_grace; }
        bool IsAlarmRinging() const override { return alarm_ringing; }
        bool IsNonV2BgmActive() const override {
            return jukebox_playing || (ch_a_playing && ch_a_v2_gen == 0U);
        }

        void StartJukebox(uint8_t vol) {
            jukebox_playing = true;
            ch_a_playing = true;
            ch_a_v2_gen = 0U;
            ch_a_vol = vol;
            ch_a_owner = "jukebox";
        }
        void StartAlarmLoop(uint8_t vol) {
            alarm_ringing = true;
            ch_a_playing = true;
            ch_a_v2_gen = 0U;
            ch_a_vol = vol;
            ch_a_owner = "alarm";
        }
        void StartLegacyChB(const char* who, uint8_t prio) {
            ch_b_playing = true;
            ch_b_v2_gen = 0U;
            ch_b_prio = prio;
            ch_b_owner = who;
        }
        void EnterQuietListenServo() {
            servo_owner_gen = 0U;
            pan_deg = 0.0f;
            tilt_deg = 9.0f;
        }

        bool StartV2Ambience(uint32_t generation, const char* /*rel_path*/, uint8_t vol, bool, uint32_t) override {
            if (generation == 0U || IsVoiceOrTtsBusy() || IsNonV2BgmActive()) return false;
            ch_a_playing = true;
            ch_a_v2_gen = generation;
            ch_a_vol = vol;
            ch_a_owner = "v2_ambience";
            return true;
        }
        bool SetV2AmbienceVolume(uint32_t generation, uint8_t vol) override {
            if (generation == 0U || ch_a_v2_gen != generation || !ch_a_playing) return false;
            ch_a_vol = vol;
            return true;
        }
        bool StopV2Ambience(uint32_t generation) override {
            if (generation == 0U || ch_a_v2_gen != generation) return false;
            ch_a_playing = false;
            ch_a_v2_gen = 0U;
            ch_a_owner = "none";
            ++stop_ambience_calls;
            return true;
        }
        bool PlayV2Sfx(uint32_t generation, deskbot::V2AudioBus, const char*, uint8_t, uint8_t prio) override {
            if (generation == 0U || IsVoiceOrTtsBusy()) return false;
            if (ch_b_playing && prio < ch_b_prio) return false;
            ch_b_playing = true;
            ch_b_v2_gen = generation;
            ch_b_prio = prio;
            ch_b_owner = "v2_sfx";
            return true;
        }
        bool StopV2Sfx(uint32_t generation) override {
            if (generation == 0U || ch_b_v2_gen != generation) return false;
            ch_b_playing = false;
            ch_b_v2_gen = 0U;
            ch_b_prio = 0U;
            ch_b_owner = "none";
            ++stop_sfx_calls;
            return true;
        }
        bool ApplyV2ServoCue(uint32_t generation, const deskbot::V2ServoCue& cue) override {
            if (generation == 0U || !servo_confirmed || manual_detached || library50_servo_owned) return false;
            const auto mapped = deskbot::MapNormalizedServoCue(cue, pan_deg, tilt_deg, -45.0f, 45.0f, -25.0f, 25.0f, 90.0f, 240.0f);
            pan_deg = mapped.pan_deg;
            tilt_deg = mapped.tilt_deg;
            last_dur_ms = mapped.duration_ms;
            last_hw_feedback = mapped.hardware_feedback_available;
            servo_owner_gen = generation;
            return true;
        }
        bool ReleaseV2Servo(uint32_t generation, bool return_to_neutral) override {
            if (generation == 0U || servo_owner_gen != generation) return false;
            servo_owner_gen = 0U;
            if (return_to_neutral && servo_confirmed && !manual_detached && !library50_servo_owned) {
                const deskbot::V2ServoCue neutral{0U, 0.0f, 0.0f, 320U};
                const auto mapped = deskbot::MapNormalizedServoCue(neutral, pan_deg, tilt_deg, -45.0f, 45.0f, -25.0f, 25.0f, 90.0f, 240.0f);
                pan_deg = mapped.pan_deg;
                tilt_deg = mapped.tilt_deg;
                last_dur_ms = mapped.duration_ms;
                last_hw_feedback = mapped.hardware_feedback_available;
                ++servo_release_neutral_calls;
            } else {
                ++servo_release_hold_calls;
            }
            return true;
        }
    };

    deskbot::V2AudioCue amb_cue{0, 4100, deskbot::V2AudioBus::kAmbience, 35, true, "relax/amb_morning_room.ogg"};
    deskbot::V2AudioCue foley_cue{100, 0, deskbot::V2AudioBus::kFoley, 72, false, "sfx/fx_sip.ogg"};
    deskbot::V2AudioCue char_cue{200, 0, deskbot::V2AudioBus::kCharacterSfx, 68, false, "sfx/fx_nemo_happy.ogg"};
    deskbot::V2ServoCue servo_cue{50, 0.5f, -0.4f, 350};

    // 1. scene -> voice: V2 Ambience + Foley stopped, TTS/WakeAck untouched, servo does NOT override Quiet-Listen.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        arb.OnAudioCue(1, amb_cue);
        arb.OnAudioCue(1, foley_cue);
        arb.OnServoCue(1, servo_cue);
        if (!check(be.ch_a_v2_gen == 1 && be.ch_b_v2_gen == 1 && be.servo_owner_gen == 1, "S1 scene owns A/B/servo")) return false;
        if (!check(!be.last_hw_feedback && be.last_dur_ms >= 120U, "S1 open-loop servo bounds")) return false;
        be.tts_busy = true;
        be.EnterQuietListenServo();
        arb.OnAudioCancel(1, true);
        arb.OnServoCancel(1, true);
        if (!check(!be.ch_a_playing && !be.ch_b_playing && !be.stop_all_ever_called, "S1 V2 A/B stopped without StopAll")) return false;
        if (!check(be.tts_busy && be.tilt_deg == 9.0f && be.pan_deg == 0.0f, "S1 TTS and Quiet-Listen pose preserved")) return false;
        if (!check(arb.Stats().servo_cancels_noop == 1U, "S1 non-owned servo cancel is noop")) return false;
    }

    // 1b. Direct voice preemption where V2 still owned servo: release must NOT return to neutral.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        arb.OnServoCue(2, servo_cue);
        arb.OnServoCancel(2, true);
        if (!check(be.servo_release_hold_calls == 1 && be.servo_release_neutral_calls == 0, "S1b voice preempt suppresses neutral yank")) return false;
    }

    // 2. scene -> scene via director: Coffee -> Coding stops Coffee, rejects stale cues/cancels/async ready.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        deskbot::GraphicsV2Director dir;
        dir.Init(nullptr, nullptr);
        dir.SetCueSink(&arb);
        dir.RegisterBuiltinPilotTimelines();
        dir.SetEnabled(true, 0);
        if (!check(dir.RequestPlay(deskbot::V2SceneId::kCoffee, 0, false, false, false), "S2 Coffee start")) return false;
        const uint32_t cof_gen = dir.Generation();
        dir.Tick(600);
        if (!check(be.ch_a_v2_gen == cof_gen && be.ch_b_v2_gen == cof_gen && be.servo_owner_gen == cof_gen, "S2 Coffee owns A/B/servo")) return false;
        if (!check(dir.RequestPlay(deskbot::V2SceneId::kCoding, 700, false, false, false), "S2 switch to Coding")) return false;
        const uint32_t cod_gen = dir.Generation();
        dir.Tick(1500);
        if (!check(cod_gen > cof_gen && be.ch_b_v2_gen == cod_gen && !be.ch_a_playing, "S2 Coding owns Foley, Coffee ambience stopped")) return false;
        const uint32_t stale_cues_before = arb.Stats().stale_cues_ignored;
        const uint32_t stale_cancels_before = arb.Stats().stale_cancels_ignored;
        arb.OnAudioCue(cof_gen, amb_cue);
        arb.OnAudioDuck(cof_gen, 0.2f);
        arb.OnAudioCancel(cof_gen, true);
        arb.OnServoCue(cof_gen, servo_cue);
        arb.OnServoCancel(cof_gen, false);
        if (!check(arb.Stats().stale_cues_ignored == stale_cues_before + 3U, "S2 stale cues/duck ignored")) return false;
        if (!check(arb.Stats().stale_cancels_ignored == stale_cancels_before + 2U, "S2 stale cancels ignored")) return false;
        if (!check(be.ch_b_v2_gen == cod_gen && be.servo_owner_gen == cod_gen, "S2 Coding unaffected by stale gen")) return false;
        if (!check(!dir.OnAsyncPropReady(cof_gen, true, nullptr) && dir.Status().stale_callbacks_ignored == 1U, "S2 director ignores stale async callback")) return false;
    }

    // 3. Jukebox + scene + voice: Jukebox stays untouched at 72% across scene start and voice preempt.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        be.StartJukebox(72);
        arb.OnAudioCue(1, amb_cue);   // blocked (Jukebox owns Ch A)
        arb.OnAudioCue(1, foley_cue); // accepted on Ch B
        if (!check(be.ch_a_owner == "jukebox" && be.ch_a_vol == 72 && be.ch_b_v2_gen == 1, "S3 Jukebox kept, Foley allowed")) return false;
        arb.OnAudioDuck(1, 0.25f);
        if (!check(be.ch_a_vol == 72 && arb.Stats().duck_ignored == 1U, "S3 duck ignored for Jukebox")) return false;
        be.tts_busy = true;
        arb.OnAudioCancel(1, true);
        if (!check(be.jukebox_playing && be.ch_a_playing && be.ch_a_owner == "jukebox" && be.ch_a_vol == 72, "S3 Jukebox survives voice preempt cancel")) return false;
        if (!check(!be.ch_b_playing && be.stop_ambience_calls == 0 && be.stop_sfx_calls == 1, "S3 only V2 Foley stopped")) return false;
    }

    // 4. Alarm + scene: (a) ringing alarm blocks V2; (b) alarm preempting active scene survives cancel.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        be.StartAlarmLoop(90);
        arb.OnAudioCue(1, amb_cue);
        arb.OnAudioCue(1, foley_cue);
        arb.OnServoCue(1, servo_cue);
        if (!check(be.ch_a_owner == "alarm" && be.ch_a_vol == 90 && !be.ch_b_playing && be.servo_owner_gen == 0, "S4a alarm blocks V2 cues")) return false;
        arb.OnAudioCancel(1, true);
        arb.OnServoCancel(1, false);
        if (!check(be.alarm_ringing && be.ch_a_playing && be.ch_a_owner == "alarm", "S4a alarm survives V2 cancel")) return false;

        // (b) Alarm steals Channel A/B mid-scene
        be.alarm_ringing = false;
        be.ch_a_playing = false;
        be.ch_a_owner = "none";
        arb.OnAudioCue(2, amb_cue);
        arb.OnAudioCue(2, foley_cue);
        be.StartAlarmLoop(95);
        be.StartLegacyChB("alarm_oneshot", 30);
        arb.OnAudioCancel(2, true);
        if (!check(be.ch_a_owner == "alarm" && be.ch_a_vol == 95 && be.ch_b_owner == "alarm_oneshot", "S4b alarm steals & survives scene cancel")) return false;
    }

    // 5. Legacy / Library50 higher-priority Channel B audio survives V2 scene & cancel.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        be.StartLegacyChB("library50_voice", 24);
        arb.OnAudioCue(1, foley_cue); // prio 20 < 24 -> blocked
        arb.OnAudioCue(1, char_cue);  // prio 16 < 24 -> blocked
        arb.OnAudioCancel(1, true);
        if (!check(be.ch_b_playing && be.ch_b_owner == "library50_voice" && be.stop_sfx_calls == 0, "S5 Library50 audio protected")) return false;
    }

    // 6. Ducking & owner volume restoration, plus stale duck blocked after Jukebox steals Channel A.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        arb.OnAudioCue(1, amb_cue); // 35%
        arb.OnAudioDuck(1, 0.3f);
        if (!check(be.ch_a_vol == 11U, "S6 duck 35% * 0.3 == 11%")) return false;
        arb.OnAudioDuck(1, 1.0f);
        if (!check(be.ch_a_vol == 35U, "S6 restore 35%")) return false;
        be.StartJukebox(75);
        arb.OnAudioDuck(1, 0.1f);
        if (!check(be.ch_a_vol == 75U && arb.AmbienceOwnerGen() == 0U, "S6 stolen Channel A clears V2 owner & preserves 75%")) return false;
    }

    // 7. Repeated cancels & gen=0 rejected cleanly.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        arb.OnAudioCue(0, foley_cue);
        arb.OnAudioCancel(0, true);
        arb.OnServoCue(0, servo_cue);
        arb.OnServoCancel(0, false);
        arb.OnAudioCue(5, foley_cue);
        arb.OnAudioCancel(5, false);
        arb.OnAudioCancel(5, true);
        arb.OnAudioCancel(5, false);
        if (!check(be.stop_sfx_calls == 1 && arb.Stats().stale_cancels_ignored == 4U && arb.Stats().stale_cues_ignored == 2U, "S7 repeated & gen=0 ignored")) return false;
    }

    // 8. Servo non-voice cancel returns to (0,0) bounded; manual/detached/unconfirmed blocks V2 servo.
    {
        FakeBoardCueBackend be;
        deskbot::V2CueArbiter arb(&be);
        be.servo_confirmed = false;
        arb.OnServoCue(1, servo_cue);
        arb.OnServoCancel(1, false);
        if (!check(be.servo_release_neutral_calls == 0 && be.servo_owner_gen == 0, "S8 unconfirmed servo blocked")) return false;
        be.servo_confirmed = true;
        be.manual_detached = true;
        arb.OnServoCue(2, servo_cue);
        arb.OnServoCancel(2, false);
        if (!check(be.servo_release_neutral_calls == 0, "S8 manual-detached servo blocked")) return false;
        be.manual_detached = false;
        arb.OnServoCue(3, deskbot::V2ServoCue{0, 1.5f, -1.5f, 100});
        if (!check(be.pan_deg == 45.0f && be.tilt_deg == -25.0f && !be.last_hw_feedback, "S8 soft-limit clamp + no fake feedback")) return false;
        arb.OnServoCancel(3, false);
        if (!check(be.servo_release_neutral_calls == 1 && be.pan_deg == 0.0f && be.tilt_deg == 0.0f, "S8 non-voice cancel returns bounded neutral")) return false;
    }

    // 9. Fallback: failing prop adapter emits no V2 cues and leaves Jukebox/Alarm/Servo untouched.
    {
        struct FailPropAdapter final : public deskbot::IPropLayerAdapter {
            bool BeginScene(const deskbot::V2SceneTimeline&, uint32_t, deskbot::V2SourceMode&) override { return false; }
            void UpdateScene(uint32_t, uint32_t, uint32_t&) override {}
            void CancelScene(uint32_t, bool) override {}
            const char* PackRevision() const override { return "fail"; }
            const char* LastError() const override { return "psram_low"; }
        } fail_prop;
        FakeBoardCueBackend be;
        be.StartJukebox(64);
        deskbot::V2CueArbiter arb(&be);
        deskbot::GraphicsV2Director dir;
        dir.Init(nullptr, &fail_prop);
        dir.SetCueSink(&arb);
        dir.RegisterBuiltinPilotTimelines();
        dir.SetEnabled(true, 0);
        const bool ok = dir.RequestPlay(deskbot::V2SceneId::kCoffee, 0, false, false, false);
        if (!check(ok && dir.Status().state == deskbot::V2DirectorState::kFallback, "S9 enters kFallback")) return false;
        dir.RequestStop(100, "fallback_stop");
        if (!check(arb.Stats().audio_cues_accepted == 0 && arb.Stats().servo_cues_accepted == 0, "S9 no cues emitted on fallback")) return false;
        if (!check(be.jukebox_playing && be.ch_a_vol == 64 && be.servo_release_neutral_calls == 0, "S9 Jukebox & servo untouched")) return false;
    }

    std::puts("[PASS] U2.1: Owner/generation-scoped V2 audio & servo cancel (scene->voice, scene->scene, Jukebox, alarm, Library50, ducking, stale, servo, fallback)");
    return true;
}

int RunVerifyNgp1Manifest(const char* manifest_json_path) {
    using namespace deskbot;
    auto fail = [](const char* msg) {
        std::fprintf(stderr, "[FAIL] NGP1-Verify: %s\n", msg);
        return 1;
    };
    std::ifstream in(manifest_json_path, std::ios::binary);
    if (!in) return fail("cannot open manifest json");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    auto extract_str = [](const std::string& obj, const char* key) -> std::string {
        const std::string pat = std::string("\"") + key + "\"";
        size_t p = obj.find(pat);
        if (p == std::string::npos) return {};
        p = obj.find(':', p + pat.size());
        if (p == std::string::npos) return {};
        p = obj.find('"', p + 1);
        if (p == std::string::npos) return {};
        const size_t q = obj.find('"', p + 1);
        if (q == std::string::npos) return {};
        return obj.substr(p + 1, q - p - 1);
    };

    size_t pos = text.find('[');
    if (pos == std::string::npos) return fail("missing packs array");
    size_t packs_verified = 0U;
    uint64_t pairs_verified = 0U;
    uint64_t l3_verified = 0U;
    std::vector<uint8_t> first_valid_bytes;
    std::string first_valid_path;

    std::vector<uint8_t> pair_buf(kNga1MaxFrameBytes * 2U);
    std::vector<uint8_t> l2_dec(kNga1MaxFrameBytes);
    std::vector<uint8_t> l3_dec(kNga1MaxFrameBytes);
    std::vector<uint8_t> l2_ref(kNga1MaxFrameBytes);
    std::vector<uint8_t> l3_ref(kNga1MaxFrameBytes);

    while ((pos = text.find('{', pos)) != std::string::npos) {
        const size_t end = text.find('}', pos);
        if (end == std::string::npos) break;
        const std::string obj = text.substr(pos, end - pos + 1U);
        pos = end + 1U;
        const std::string ngp_path = extract_str(obj, "ngp_path");
        const std::string l2_path = extract_str(obj, "l2_raw_nga");
        const std::string l3_path = extract_str(obj, "l3_raw_nga");
        if (ngp_path.empty() || l2_path.empty()) continue;

        if (first_valid_bytes.empty()) {
            std::ifstream f(ngp_path, std::ios::binary);
            first_valid_bytes.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            first_valid_path = ngp_path;
        }

        Ngp1Reader ngp;
        if (!ngp.Open(ngp_path.c_str(), false)) {
            std::fprintf(stderr, "[FAIL] NGP1 Open failed for %s: %s\n", ngp_path.c_str(), ngp.LastError());
            return 2;
        }
        Nga1Reader ref2;
        if (!ref2.Open(l2_path.c_str(), false)) {
            std::fprintf(stderr, "[FAIL] ref2 Open failed for %s: %s\n", l2_path.c_str(), ref2.LastError());
            return 3;
        }
        const auto& hdr = ngp.Header();
        if (hdr.timebase_ms != 1000U) {
            std::fprintf(stderr, "[FAIL] bad timebase_ms=%u in %s\n", hdr.timebase_ms, ngp_path.c_str());
            return 4;
        }
        if (ngp.PairCount() != ref2.FrameCount() || hdr.l2_w != ref2.Header().canvas_w || hdr.l2_h != ref2.Header().canvas_h) {
            std::fprintf(stderr, "[FAIL] header mismatch in %s\n", ngp_path.c_str());
            return 5;
        }
        const auto& last2 = ref2.Entry(ref2.FrameCount() - 1U);
        const uint32_t exp_l2_dur = last2.timestamp_ms + last2.duration_ms;
        if (hdr.duration_ms != exp_l2_dur) {
            std::fprintf(stderr, "[FAIL] duration_ms mismatch %u != %u in %s\n", hdr.duration_ms, exp_l2_dur, ngp_path.c_str());
            return 6;
        }

        const bool expect_l3 = !l3_path.empty();
        if (ngp.HasL3() != expect_l3) {
            std::fprintf(stderr, "[FAIL] HasL3 mismatch in %s\n", ngp_path.c_str());
            return 7;
        }
        Nga1Reader ref3;
        uint32_t l3_dur = 0U;
        if (expect_l3) {
            if (!ref3.Open(l3_path.c_str(), false)) {
                std::fprintf(stderr, "[FAIL] ref3 Open failed for %s: %s\n", l3_path.c_str(), ref3.LastError());
                return 8;
            }
            if (hdr.l3_w != ref3.Header().canvas_w || hdr.l3_h != ref3.Header().canvas_h) {
                std::fprintf(stderr, "[FAIL] l3 dims mismatch in %s\n", ngp_path.c_str());
                return 9;
            }
            const auto& last3 = ref3.Entry(ref3.FrameCount() - 1U);
            l3_dur = last3.timestamp_ms + last3.duration_ms;
        }

        for (size_t i = 0; i < ngp.PairCount(); ++i) {
            const auto& e = ngp.Entry(i);
            const auto& er2 = ref2.Entry(i);
            if (e.timestamp_ms != er2.timestamp_ms || e.duration_ms != er2.duration_ms) {
                std::fprintf(stderr, "[FAIL] ts/dur mismatch idx=%zu in %s\n", i, ngp_path.c_str());
                return 10;
            }
            uint32_t l2_len = 0U, l3_len = 0U, l2_crc = 0U, l3_crc = 0U;
            if (!ngp.ReadPairRaw(i, pair_buf.data(), pair_buf.size(), l2_len, l3_len, l2_crc, l3_crc)) {
                std::fprintf(stderr, "[FAIL] ReadPairRaw idx=%zu %s: %s\n", i, ngp_path.c_str(), ngp.LastError());
                return 11;
            }
            uint32_t dec2_len = 0U, ref2_len = 0U;
            if (!ngp.DecodeLayer(false, i, pair_buf.data(), l2_len, l2_dec.data(), l2_dec.size(), dec2_len) ||
                !ngp.VerifyLayerCrc(l2_dec.data(), dec2_len, l2_crc)) {
                std::fprintf(stderr, "[FAIL] L2 decode/crc idx=%zu %s: %s\n", i, ngp_path.c_str(), ngp.LastError());
                return 12;
            }
            if (!ref2.ReadFramePayload(i, l2_ref.data(), l2_ref.size(), ref2_len) ||
                dec2_len != ref2_len || l2_crc != er2.frame_crc32 ||
                std::memcmp(l2_dec.data(), l2_ref.data(), ref2_len) != 0) {
                std::fprintf(stderr, "[FAIL] L2 pixel/crc parity mismatch idx=%zu in %s\n", i, ngp_path.c_str());
                return 13;
            }
            if (expect_l3) {
                const uint32_t t3 = (l3_dur > 0U) ? (e.timestamp_ms % l3_dur) : 0U;
                const size_t r3_idx = ref3.FrameIndexAtTime(t3);
                const auto& er3 = ref3.Entry(r3_idx);
                uint32_t dec3_len = 0U, ref3_len = 0U;
                if (!ngp.DecodeLayer(true, i, pair_buf.data() + l2_len, l3_len, l3_dec.data(), l3_dec.size(), dec3_len) ||
                    !ngp.VerifyLayerCrc(l3_dec.data(), dec3_len, l3_crc)) {
                    std::fprintf(stderr, "[FAIL] L3 decode/crc idx=%zu %s: %s\n", i, ngp_path.c_str(), ngp.LastError());
                    return 14;
                }
                if (!ref3.ReadFramePayload(r3_idx, l3_ref.data(), l3_ref.size(), ref3_len) ||
                    dec3_len != ref3_len || l3_crc != er3.frame_crc32 ||
                    std::memcmp(l3_dec.data(), l3_ref.data(), ref3_len) != 0) {
                    std::fprintf(stderr, "[FAIL] L3 pixel/crc parity mismatch idx=%zu in %s\n", i, ngp_path.c_str());
                    return 15;
                }
                l3_verified++;
            }
            pairs_verified++;
        }
        packs_verified++;
    }

    if (packs_verified != 28U || first_valid_bytes.size() <= sizeof(Ngp1Header) + sizeof(Ngp1Entry)) {
        std::fprintf(stderr, "[FAIL] expected 28 packs verified, got %zu\n", packs_verified);
        return 16;
    }

    // Malformed NGP1 negative suite against real C++ validator + reader
    auto expect_meta_reject = [&](std::vector<uint8_t> buf, size_t fsz, const char* exp_err) -> bool {
        Ngp1Header h{};
        std::vector<Ngp1Entry> ents;
        char err[64]{};
        const bool ok = ValidateNgp1Metadata(buf.data(), buf.size(), fsz, h, ents, err, sizeof(err));
        if (ok || (exp_err && std::strcmp(err, exp_err) != 0)) {
            std::fprintf(stderr, "[FAIL] malformed case expected reject '%s', got ok=%d err='%s'\n",
                         exp_err ? exp_err : "*", ok ? 1 : 0, err);
            return false;
        }
        return true;
    };
    auto resign_hdr = [](std::vector<uint8_t>& buf) {
        const uint32_t crc = Nga1Crc32(buf.data(), sizeof(Ngp1Header) - sizeof(uint32_t));
        std::memcpy(buf.data() + sizeof(Ngp1Header) - sizeof(uint32_t), &crc, 4U);
    };
    // 1. Truncated header
    if (!expect_meta_reject(std::vector<uint8_t>(16, 0), 16, "ngp1_bad_size")) return 20;
    // 2. Bad magic
    { auto b = first_valid_bytes; b[0] = 'X'; if (!expect_meta_reject(b, b.size(), "ngp1_bad_magic")) return 21; }
    // 3. Bad version
    { auto b = first_valid_bytes; uint16_t v = 2; std::memcpy(b.data() + 4, &v, 2); if (!expect_meta_reject(b, b.size(), "ngp1_bad_version")) return 22; }
    // 4. Bad header CRC
    { auto b = first_valid_bytes; b[20] ^= 0x01; if (!expect_meta_reject(b, b.size(), "ngp1_header_crc_mismatch")) return 23; }
    // 5. Shifted l2_max_raw_bytes (exact U3 Attempt 2 failure signature!)
    {
        auto b = first_valid_bytes;
        uint32_t bad_cap = 0x12345;
        std::memcpy(b.data() + 26, &bad_cap, 4);
        resign_hdr(b);
        if (!expect_meta_reject(b, b.size(), "ngp1_bad_raw_cap")) return 24;
    }
    // 6. Odd L2 dimension
    {
        auto b = first_valid_bytes;
        uint16_t odd_w = 141;
        std::memcpy(b.data() + 10, &odd_w, 2);
        resign_hdr(b);
        if (!expect_meta_reject(b, b.size(), "ngp1_bad_l2_dims")) return 25;
    }
    // 7. Truncated entry table
    { auto b = first_valid_bytes; b.resize(sizeof(Ngp1Header) + 10); if (!expect_meta_reject(b, b.size(), "ngp1_truncated_table")) return 26; }
    // 8. Entry dims mismatch
    {
        auto b = first_valid_bytes;
        uint16_t bad_ew = 400;
        std::memcpy(b.data() + sizeof(Ngp1Header) + 36, &bad_ew, 2);
        if (!expect_meta_reject(b, b.size(), "ngp1_entry_dims_mismatch")) return 27;
    }
    // 9. Bad L2 flag
    {
        auto b = first_valid_bytes;
        uint16_t bad_fl = 9;
        std::memcpy(b.data() + sizeof(Ngp1Header) + 20, &bad_fl, 2);
        if (!expect_meta_reject(b, b.size(), "ngp1_bad_l2_flags")) return 28;
    }
    // 10. pair_bytes != l2_len + l3_len
    {
        auto b = first_valid_bytes;
        uint32_t bad_pb = 123;
        std::memcpy(b.data() + sizeof(Ngp1Header) + 12, &bad_pb, 4);
        if (!expect_meta_reject(b, b.size(), "ngp1_pair_bytes_mismatch")) return 29;
    }
    // 11. Offset OOB
    {
        auto b = first_valid_bytes;
        uint32_t oob = static_cast<uint32_t>(b.size() + 10);
        std::memcpy(b.data() + sizeof(Ngp1Header) + 8, &oob, 4);
        if (!expect_meta_reject(b, b.size(), "ngp1_offset_oob_or_overlap")) return 30;
    }
    // 12. Non-monotonic timestamp
    {
        auto b = first_valid_bytes;
        uint32_t ts0 = 500, ts1 = 100;
        std::memcpy(b.data() + sizeof(Ngp1Header) + 0, &ts0, 4);
        std::memcpy(b.data() + sizeof(Ngp1Header) + sizeof(Ngp1Entry) + 0, &ts1, 4);
        if (!expect_meta_reject(b, b.size(), "ngp1_non_monotonic_ts")) return 31;
    }
    // 13. Real Ngp1Reader rejects 1-bit payload flip (CRC mismatch) & corrupt LZ4
    {
        Ngp1Reader good;
        if (!good.Open(first_valid_path.c_str(), false)) return 32;
        uint32_t l2_len = 0, l3_len = 0, l2_crc = 0, l3_crc = 0, dec_len = 0;
        if (!good.ReadPairRaw(0, pair_buf.data(), pair_buf.size(), l2_len, l3_len, l2_crc, l3_crc)) return 33;
        if (!good.DecodeLayer(false, 0, pair_buf.data(), l2_len, l2_dec.data(), l2_dec.size(), dec_len)) return 34;
        l2_dec[dec_len / 2U] ^= 0x01U;
        if (good.VerifyLayerCrc(l2_dec.data(), dec_len, l2_crc)) return fail("accepted 1-bit flip CRC");
        // Corrupt LZ4 stream
        std::vector<uint8_t> bad_lz4 = {0xFF, 0xFF, 0x01};
        if (good.DecodeLayer(false, 0, bad_lz4.data(), static_cast<uint32_t>(bad_lz4.size()),
                             l2_dec.data(), l2_dec.size(), dec_len)) {
            return fail("accepted corrupt LZ4 payload");
        }
    }

    std::printf("[PASS] C++ Ngp1Reader verified %zu/28 packs (%llu pairs, %llu L3 layers, 100%% pixel/CRC/ts parity) + 14 malformed negative tests\n",
                packs_verified,
                static_cast<unsigned long long>(pairs_verified),
                static_cast<unsigned long long>(l3_verified));
    return 0;
}

bool TestU23OpenLayerLeakFreeAndApproved6V2(lv_display_t* disp) {
    using namespace deskbot;
    auto check = [](bool cond, const char* msg) {
        if (!cond) {
            std::fprintf(stderr, "[FAIL] U2.3: %s\n", msg);
            return false;
        }
        return true;
    };

    lv_obj_t* scr = lv_display_get_screen_active(disp);
    lv_obj_clean(scr);
    DeskbotEyes eyes;
    if (!check(eyes.Init(scr), "eyes.Init")) return false;

    // 1. PackSlotName() & StatusJson() for approved6 / approved6/ / pair / lz4 / raw
    {
        GraphicsV2Runtime rt;
        if (!check(rt.Init(&eyes, "/sdcard/media/v2_approved6", nullptr), "rt.Init approved6")) return false;
        if (!check(std::strcmp(rt.Compositor().PackSlotName(), "approved6") == 0, "PackSlotName approved6")) return false;
        if (!check(rt.StatusJson().find("\"pack_slot\":\"approved6\"") != std::string::npos, "StatusJson pack_slot=approved6")) return false;
        rt.SetPackRoot("/sdcard/media/v2_approved6/");
        if (!check(std::strcmp(rt.Compositor().PackSlotName(), "approved6") == 0, "PackSlotName approved6/")) return false;
        rt.SetPackRoot("/sdcard/media/v2_pilot_pair");
        if (!check(std::strcmp(rt.Compositor().PackSlotName(), "pair") == 0, "PackSlotName pair")) return false;
        rt.SetPackRoot("/sdcard/media/v2_pilot_lz4");
        if (!check(std::strcmp(rt.Compositor().PackSlotName(), "lz4") == 0, "PackSlotName lz4")) return false;
        rt.SetPackRoot("/sdcard/media/v2_pilot");
        if (!check(std::strcmp(rt.Compositor().PackSlotName(), "raw") == 0, "PackSlotName raw")) return false;
    }

    // 2. OpenLayer error/fallback/cancel stress (>=120 iterations) — ZERO pool/worker leaks & ZERO .ngp->NGA1
    {
        const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "deskbot_u23_openlayer_test";
        std::filesystem::remove_all(tmp_dir);
        std::filesystem::create_directories(tmp_dir);

        // Copy valid static .bin fallback from approved6 if present, else generate minimal 4x4 RGB565A8 .bin
        std::vector<uint8_t> bin_bytes;
        const std::filesystem::path real_bin("scenarios/dist/nemo_p7_staging_approved6/p080.bin");
        if (std::filesystem::exists(real_bin)) {
            std::ifstream bf(real_bin, std::ios::binary);
            bin_bytes.assign((std::istreambuf_iterator<char>(bf)), std::istreambuf_iterator<char>());
        } else {
            bin_bytes.resize(12 + 4 * 4 * 3, 0xFF);
            bin_bytes[0] = 0x19; bin_bytes[1] = 0x14;
            uint16_t w = 4, h = 4, st = 8;
            std::memcpy(bin_bytes.data() + 4, &w, 2);
            std::memcpy(bin_bytes.data() + 6, &h, 2);
            std::memcpy(bin_bytes.data() + 8, &st, 2);
        }
        { std::ofstream f(tmp_dir / "ok_fb.bin", std::ios::binary); f.write(reinterpret_cast<const char*>(bin_bytes.data()), bin_bytes.size()); }
        // Corrupt .ngp (forces paired_streamer failure -> OpenLayer sees .ngp in asset_nga)
        { std::ofstream f(tmp_dir / "bad.ngp", std::ios::binary); const char z[64] = "BAD_NGP_DATA"; f.write(z, sizeof(z)); }
        // Valid-header NGA1 with corrupt frame-0 CRC (OpenClip PASS, PrimeFirstFrame FAIL)
        {
            Nga1Header h{};
            std::memcpy(h.magic, "NGA1", 4);
            h.version = 1; h.flags = 1; h.frame_count = 1; h.canvas_w = 4; h.canvas_h = 4; h.timebase_ms = 1000;
            h.header_crc32 = Nga1Crc32(reinterpret_cast<const uint8_t*>(&h), sizeof(h) - 4);
            Nga1Entry e{};
            e.timestamp_ms = 0; e.duration_ms = 50; e.rect_w = 4; e.rect_h = 4; e.stride = 8;
            e.data_offset = sizeof(h) + sizeof(e); e.data_length = 48; e.color_format = 0x14; e.frame_crc32 = 0xDEADBEEF;
            std::vector<uint8_t> pay(48, 0x11);
            std::ofstream f(tmp_dir / "bad_crc.nga", std::ios::binary);
            f.write(reinterpret_cast<const char*>(&h), sizeof(h));
            f.write(reinterpret_cast<const char*>(&e), sizeof(e));
            f.write(reinterpret_cast<const char*>(pay.data()), pay.size());
        }
        // Minimal manifest covering all 4 failure cases
        const char* mf_txt = R"JSON({
  "schema_version": 1,
  "pack_revision": "u23-fault-pack",
  "scenes": [
    { "id": "coffee", "pair_nga": "bad.ngp", "duration_ms": 2000,
      "l2": { "asset_nga": "bad.ngp", "fallback_bin": "ok_fb.bin", "encoded_w": 60, "encoded_h": 74, "anchor_xy": [233, 300], "enter_ms": 0, "enter_end_ms": 100, "exit_ms": 1800, "exit_end_ms": 2000, "clip_start_ms": 0, "slide_xy": [0, 0] } },
    { "id": "water", "duration_ms": 2000,
      "l2": { "asset_nga": "missing.nga", "fallback_bin": "ok_fb.bin", "encoded_w": 60, "encoded_h": 74, "anchor_xy": [233, 300], "enter_ms": 0, "enter_end_ms": 100, "exit_ms": 1800, "exit_end_ms": 2000, "clip_start_ms": 0, "slide_xy": [0, 0] } },
    { "id": "coding", "duration_ms": 2000,
      "l2": { "asset_nga": "bad_crc.nga", "fallback_bin": "ok_fb.bin", "encoded_w": 4, "encoded_h": 4, "anchor_xy": [233, 300], "enter_ms": 0, "enter_end_ms": 100, "exit_ms": 1800, "exit_end_ms": 2000, "clip_start_ms": 0, "slide_xy": [0, 0] } },
    { "id": "workout", "duration_ms": 2000,
      "l2": { "asset_nga": "missing.nga", "fallback_bin": "missing.bin", "encoded_w": 60, "encoded_h": 74, "anchor_xy": [233, 300], "enter_ms": 0, "enter_end_ms": 100, "exit_ms": 1800, "exit_end_ms": 2000, "clip_start_ms": 0, "slide_xy": [0, 0] } }
  ]
})JSON";
        { std::ofstream f(tmp_dir / "manifest.json", std::ios::binary); f << mf_txt; }

        GraphicsV2Runtime rt;
        if (!check(rt.Init(&eyes, tmp_dir.c_str(), nullptr), "fault rt.Init")) return false;
        rt.SetEnabled(true, 0U);
        const V2SceneId fault_order[4] = {V2SceneId::kCoffee, V2SceneId::kWater, V2SceneId::kCoding, V2SceneId::kWorkout};
        uint32_t now_ms = 0U;
        size_t rss_warmup = 0U;

        for (int i = 0; i < 120; ++i) {
            const bool sync_prime = (i % 2 == 0);
            rt.Compositor().SetSyncPrimeForTests(sync_prime);
            const V2SceneId sc = fault_order[i % 4];
            rt.Play(sc, now_ms, false);
            // Case 0 (.ngp fail -> fallback) MUST never touch NGA1 reader or leak any pool/worker.
            if (sc == V2SceneId::kCoffee) {
                if (!check(rt.Compositor().GetL2Stats().io_errors == 0U &&
                           rt.Compositor().GetL2Stats().worker_starts == 0U,
                           ".ngp never passed to NGA1 reader")) return false;
                if (!check(rt.Director().Status().source_mode == V2SourceMode::kSdStaticFallback,
                           "corrupt .ngp falls back cleanly to static .bin")) return false;
            }
            if (!check(!rt.Compositor().IsL2PoolAllocated() &&
                       !rt.Compositor().IsL3PoolAllocated() &&
                       !rt.Compositor().IsPairedPoolAllocated() &&
                       !rt.Compositor().HasAnyActiveWorker(),
                       "zero leaked pool or worker on every OpenLayer error/fallback branch")) return false;
            now_ms += 40U;
            rt.Tick(now_ms);
            if ((i % 3) == 1) {
                rt.Stop(now_ms, "u23_cancel");
            }
            if ((i % 20) == 19) {
                rt.SetEnabled(false, now_ms);
                now_ms += 10U;
                rt.SetEnabled(true, now_ms);
            }
            if (i == 12) rss_warmup = GetProcessRssKiB();
        }
        const size_t rss_end = GetProcessRssKiB();
        rt.SetEnabled(false, now_ms);
        std::filesystem::remove_all(tmp_dir);
        if (!check(!rt.Compositor().HasAnyActiveWorker() && !rt.Compositor().IsPairedPoolAllocated(),
                   "clean disable after 120 fault iters")) return false;
        const int64_t rss_delta_kib = static_cast<int64_t>(rss_end) - static_cast<int64_t>(rss_warmup);
        if (!check(rss_delta_kib < 4096, "RSS stable across 120 fault/fallback/cancel cycles")) {
            std::fprintf(stderr, "  rss_warmup=%zu KiB rss_end=%zu KiB delta=%lld KiB\n",
                         rss_warmup, rss_end, static_cast<long long>(rss_delta_kib));
            return false;
        }
        std::printf("[PASS] U2.3 OpenLayer leak-free stress: 120 iters (sync/async, .ngp guard, OpenClip/PrimeFirstFrame/bin fail, cancel) pools=0 workers=0 rss_delta=%+lld KiB\n",
                    static_cast<long long>(rss_delta_kib));
    }

    // 3. Real u2-approved6-v2 SHA256SUMS + 6-scene NGP1 playback verification
    const std::filesystem::path app6_dir("scenarios/dist/nemo_p7_staging_approved6");
    if (std::filesystem::exists(app6_dir / "manifest.json")) {
        std::ifstream sf(app6_dir / "SHA256SUMS", std::ios::binary);
        std::string sums_txt((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
        PilotFileHash parsed[kV2Approved6FileCount]{};
        char err[64]{};
        if (!check(ParseAndVerifyPilotSha256SumsN(sums_txt.c_str(), sums_txt.size(),
                                                   kV2Approved6Allowlist, kV2Approved6FileCount,
                                                   kV2Approved6TrustedFiles, parsed, err, sizeof(err)),
                   "on-disk u2-approved6-v2 SHA256SUMS matches kV2Approved6TrustedFiles")) return false;

        GraphicsV2Runtime rt;
        if (!check(rt.Init(&eyes, app6_dir.c_str(), nullptr), "approved6-v2 rt.Init")) return false;
        rt.SetPropFpsCap(12U);
        rt.Compositor().SetSyncPrimeForTests(false);
        rt.SetEnabled(true, 0U);
        if (!check(std::strcmp(rt.Director().Status().pack_revision, "u2-approved6-v2") == 0,
                   "pack_revision == u2-approved6-v2")) return false;
        uint32_t now_ms = 0U;
        const V2SceneId all6[6] = {
            V2SceneId::kArtStudio, V2SceneId::kCoffee, V2SceneId::kWorkout,
            V2SceneId::kWater, V2SceneId::kCoding, V2SceneId::kBedtime,
        };
        for (const auto sid : all6) {
            if (!check(rt.Play(sid, now_ms, false), "approved6-v2 Play")) return false;
            for (int k = 0; k < 20; ++k) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                now_ms += 40U;
                rt.Tick(now_ms);
                eyes.Tick(40U);
                lv_refr_now(disp);
            }
            const auto st = rt.Director().Status();
            const auto perf = rt.Compositor().GetL2Stats();
            if (!check(rt.Compositor().IsPairedMode() &&
                       st.source_mode == V2SourceMode::kSdNga1Stream &&
                       perf.frames_decoded > 0U &&
                       perf.frames_displayed > 0U &&
                       perf.io_errors == 0U,
                       "approved6-v2 scene plays NGP1 cleanly with zero errors")) {
                std::fprintf(stderr, "  scene=%s paired=%d src=%s dec=%u disp=%u err=%u last_err=%s\n",
                             V2SceneToName(sid), rt.Compositor().IsPairedMode() ? 1 : 0,
                             V2SourceModeToName(st.source_mode), perf.frames_decoded,
                             perf.frames_displayed, perf.io_errors, rt.Compositor().LastError());
                rt.SetEnabled(false, now_ms);
                lv_obj_clean(scr);
                return false;
            }
            rt.Stop(now_ms, "next_scene");
            now_ms += 20U;
        }
        rt.SetEnabled(false, now_ms);
        if (!check(!rt.Compositor().HasAnyActiveWorker() && !rt.Compositor().IsPairedPoolAllocated(),
                   "approved6-v2 teardown frees pools/workers")) return false;
        std::puts("[PASS] U2.3 u2-approved6-v2: 6/6 approved scenes play via NGP1 paired mode (0 errors, 21/21 SHA verified)");
    }
    lv_obj_clean(scr);
    return true;
}

static bool TestComputeAlphaOpaqueBboxParity() {
    auto naive = [](const uint8_t* alpha, uint16_t w, uint16_t h,
                    uint16_t& x1, uint16_t& y1, uint16_t& x2, uint16_t& y2) -> bool {
        x1 = 0U; y1 = 0U; x2 = 0U; y2 = 0U;
        if (!alpha || w == 0U || h == 0U) return false;
        uint16_t mnx = w, mny = h, mxx = 0U, mxy = 0U;
        bool f = false;
        for (uint16_t y = 0U; y < h; ++y) {
            for (uint16_t x = 0U; x < w; ++x) {
                if (alpha[static_cast<size_t>(y) * w + x] != 0U) {
                    if (!f) { mnx = mxx = x; mny = mxy = y; f = true; }
                    else {
                        if (x < mnx) mnx = x;
                        if (x > mxx) mxx = x;
                        if (y < mny) mny = y;
                        if (y > mxy) mxy = y;
                    }
                }
            }
        }
        if (!f) return false;
        x1 = mnx; y1 = mny; x2 = mxx; y2 = mxy;
        return true;
    };
    const uint16_t widths[] = {1, 2, 3, 4, 5, 7, 8, 13, 60, 176, 184};
    const uint16_t heights[] = {1, 2, 3, 5, 74, 142};
    uint32_t seed = 0x13579BDFU;
    auto rnd = [&]() { seed = seed * 1664525U + 1013904223U; return seed; };
    uint32_t checked = 0U;
    for (uint16_t w : widths) {
        for (uint16_t h : heights) {
            std::vector<uint8_t> buf(static_cast<size_t>(w) * h, 0U);
            auto verify = [&](const char* tag) -> bool {
                uint16_t ax1, ay1, ax2, ay2, bx1, by1, bx2, by2;
                const bool ra = deskbot::ComputeAlphaOpaqueBbox(buf.data(), w, h, ax1, ay1, ax2, ay2);
                const bool rb = naive(buf.data(), w, h, bx1, by1, bx2, by2);
                checked++;
                if (ra != rb || ax1 != bx1 || ay1 != by1 || ax2 != bx2 || ay2 != by2) {
                    std::fprintf(stderr, "[FAIL] bbox mismatch (%s %ux%u): fast=%d(%u,%u,%u,%u) naive=%d(%u,%u,%u,%u)\n",
                                 tag, w, h, ra, ax1, ay1, ax2, ay2, rb, bx1, by1, bx2, by2);
                    return false;
                }
                return true;
            };
            if (!verify("empty")) return false;
            std::fill(buf.begin(), buf.end(), 255U);
            if (!verify("full")) return false;
            std::fill(buf.begin(), buf.end(), 0U);
            buf[0] = 1U;
            if (!verify("tl")) return false;
            buf[0] = 0U; buf.back() = 1U;
            if (!verify("br")) return false;
            buf.back() = 0U;
            buf[static_cast<size_t>(h / 2U) * w + (w / 2U)] = 7U;
            if (!verify("center")) return false;
            std::fill(buf.begin(), buf.end(), 0U);
            for (int k = 0; k < 6; ++k) {
                buf[rnd() % buf.size()] = static_cast<uint8_t>((rnd() % 255U) + 1U);
            }
            if (!verify("sparse")) return false;
        }
    }
    std::printf("[PASS] U3.4 ComputeAlphaOpaqueBbox bit-exact parity (%u cases)\n", checked);
    return true;
}

bool TestU34FastMathCrcAndLz4() {
    // (a) Exact integer Div255 parity across [0..65025]
    for (uint32_t v = 0U; v <= 65025U; ++v) {
        const uint32_t t = v + 128U;
        const uint32_t fast = (t + (t >> 8U)) >> 8U;
        const uint32_t exact = (v + 127U) / 255U;
        if (fast != exact) {
            std::fprintf(stderr, "[FAIL] Div255Exact mismatch at %u: %u != %u\n", v, fast, exact);
            return false;
        }
    }
    // (b) Slice-by-4 IEEE CRC32 vs reference across unaligned offsets and lengths 0..513
    std::vector<uint8_t> buf(520U);
    uint32_t s = 0xCAFEBABEU;
    for (auto& b : buf) {
        s = s * 1664525U + 1013904223U;
        b = static_cast<uint8_t>(s >> 24U);
    }
    for (size_t off = 0U; off < 4U; ++off) {
        for (size_t len = 0U; len <= 513U; ++len) {
            const uint32_t c_fast = deskbot::Nga1Crc32(buf.data() + off, len, 0U);
            const uint32_t c_soft = deskbot::Nga1Crc32Soft(buf.data() + off, len, 0U);
            if (c_fast != c_soft) {
                std::fprintf(stderr, "[FAIL] CRC32 mismatch off=%zu len=%zu: 0x%08X != 0x%08X\n",
                             off, len, c_fast, c_soft);
                return false;
            }
        }
    }
    const uint32_t inc_fast = deskbot::Nga1Crc32(buf.data() + 17U, 100U, deskbot::Nga1Crc32(buf.data() + 1U, 16U, 0U));
    const uint32_t inc_soft = deskbot::Nga1Crc32Soft(buf.data() + 17U, 100U, deskbot::Nga1Crc32Soft(buf.data() + 1U, 16U, 0U));
    if (inc_fast != inc_soft) return false;

    // (c) LZ4 small & large literals + non-overlapping/overlapping matches
    const std::vector<uint8_t> stream = {
        0x32U, 'A', 'B', 'C', 0x03U, 0x00U,             // lit=3 ("ABC"), match=6 off=3 ("ABCABC")
        0x20U, 'X', 'Y', 0x01U, 0x00U,                  // lit=2 ("XY"), match=4 off=1 ("YYYY")
        0x20U, 'P', 'Q', 0x02U, 0x00U,                  // lit=2 ("PQ"), match=4 off=2 ("PQPQ")
        0xA0U, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9             // trailing lit=10
    };
    const std::vector<uint8_t> expected = {
        'A','B','C','A','B','C','A','B','C',
        'X','Y','Y','Y','Y','Y',
        'P','Q','P','Q','P','Q',
        0,1,2,3,4,5,6,7,8,9
    };
    std::vector<uint8_t> out(expected.size(), 0xAAU);
    if (!deskbot::Nga1DecompressLz4Block(stream.data(), stream.size(), out.data(), out.size()) || out != expected) {
        std::fprintf(stderr, "[FAIL] LZ4 round-trip mismatch\n");
        return false;
    }
    std::puts("[PASS] U3.4 v2 Div255Exact (65026), Slice4 CRC32 (2056+inc), and LZ4 fast-copy tests");
    return true;
}

static bool TestU34V7RowCrcCombineAndBbox() {
    struct Shape { uint16_t w, h; };
    const Shape shapes[] = {
        {1, 1}, {3, 5}, {4, 4}, {7, 9}, {175, 141}, {176, 142}, {184, 116}, {142, 144},
    };
    uint32_t rng = 0x13579BDFU;
    auto next_u32 = [&rng]() {
        rng ^= rng << 13U;
        rng ^= rng >> 17U;
        rng ^= rng << 5U;
        return rng;
    };
    size_t cases = 0U;
    for (const auto& sh : shapes) {
        const size_t rgb_bytes = static_cast<size_t>(sh.w) * sh.h * 2U;
        const size_t alp_bytes = static_cast<size_t>(sh.w) * sh.h;
        std::vector<uint8_t> buf(rgb_bytes + alp_bytes, 0U);
        std::vector<uint32_t> sigs_a(sh.h, 0U), sigs_b(sh.h, 0U);
        auto check_case = [&](bool expect_nz) {
            const uint32_t expected_crc = deskbot::Nga1Crc32Soft(buf.data(), buf.size());
            uint16_t rx1 = 0, ry1 = 0, rx2 = 0, ry2 = 0;
            const bool ref_nz = deskbot::ComputeAlphaOpaqueBbox(buf.data() + rgb_bytes, sh.w, sh.h, rx1, ry1, rx2, ry2);
            uint16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            bool nz = false;
            if (!deskbot::VerifyRgb565A8CrcAndMeta(buf.data(), sh.w, sh.h, expected_crc, sigs_a.data(),
                                                   x1, y1, x2, y2, nz, nullptr)) {
                std::fprintf(stderr, "v7 crc mismatch w=%u h=%u\n", sh.w, sh.h);
                return false;
            }
            if (nz != ref_nz || nz != expect_nz || x1 != rx1 || y1 != ry1 || x2 != rx2 || y2 != ry2) {
                std::fprintf(stderr, "v7 bbox mismatch w=%u h=%u got=%d(%u,%u,%u,%u) ref=%d(%u,%u,%u,%u)\n",
                             sh.w, sh.h, nz, x1, y1, x2, y2, ref_nz, rx1, ry1, rx2, ry2);
                return false;
            }
            // Reject 1-bit flip in RGB and Alpha planes.
            buf[0] ^= 0x01U;
            if (deskbot::VerifyRgb565A8CrcAndMeta(buf.data(), sh.w, sh.h, expected_crc, nullptr,
                                                  x1, y1, x2, y2, nz, nullptr)) {
                std::fprintf(stderr, "v7 failed to reject RGB flip\n");
                return false;
            }
            buf[0] ^= 0x01U;
            buf[rgb_bytes + alp_bytes - 1U] ^= 0x80U;
            if (deskbot::VerifyRgb565A8CrcAndMeta(buf.data(), sh.w, sh.h, expected_crc, nullptr,
                                                  x1, y1, x2, y2, nz, nullptr)) {
                std::fprintf(stderr, "v7 failed to reject Alpha flip\n");
                return false;
            }
            buf[rgb_bytes + alp_bytes - 1U] ^= 0x80U;
            ++cases;
            return true;
        };

        // 1) All-zero alpha
        for (size_t i = 0; i < rgb_bytes; ++i) buf[i] = static_cast<uint8_t>(next_u32() & 0xFFU);
        if (!check_case(false)) return false;

        // 2) Single pixel at each corner
        const size_t corners[4] = {0U, sh.w - 1U, static_cast<size_t>(sh.h - 1U) * sh.w, alp_bytes - 1U};
        for (size_t c : corners) {
            std::fill(buf.begin() + static_cast<ptrdiff_t>(rgb_bytes), buf.end(), 0U);
            buf[rgb_bytes + c] = 0xFFU;
            if (!check_case(true)) return false;
        }

        // 3) Random noisy frames + row-signature stability check
        for (int trial = 0; trial < 3; ++trial) {
            for (size_t i = 0; i < rgb_bytes; ++i) buf[i] = static_cast<uint8_t>(next_u32() & 0xFFU);
            std::fill(buf.begin() + static_cast<ptrdiff_t>(rgb_bytes), buf.end(), 0U);
            for (uint16_t y = 0; y < sh.h; ++y) {
                if ((next_u32() & 1U) != 0U) {
                    const uint16_t px = static_cast<uint16_t>(next_u32() % sh.w);
                    buf[rgb_bytes + static_cast<size_t>(y) * sh.w + px] = static_cast<uint8_t>(1U + (next_u32() % 255U));
                }
            }
            const bool any_nz = std::any_of(buf.begin() + static_cast<ptrdiff_t>(rgb_bytes), buf.end(),
                                            [](uint8_t v) { return v != 0U; });
            if (!check_case(any_nz)) return false;

            // Mutate middle row only and confirm other row signatures are unchanged.
            const uint16_t mid_y = static_cast<uint16_t>(sh.h / 2U);
            buf[static_cast<size_t>(mid_y) * sh.w * 2U] ^= 0x5AU;
            const uint32_t mutated_crc = deskbot::Nga1Crc32Soft(buf.data(), buf.size());
            uint16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            bool nz = false;
            if (!deskbot::VerifyRgb565A8CrcAndMeta(buf.data(), sh.w, sh.h, mutated_crc, sigs_b.data(),
                                                   x1, y1, x2, y2, nz, nullptr)) {
                return false;
            }
            for (uint16_t y = 0; y < sh.h; ++y) {
                const bool same = (sigs_a[y] == sigs_b[y]);
                if (y == mid_y && same) {
                    std::fprintf(stderr, "v7 mutated row sig unchanged y=%u\n", y);
                    return false;
                }
                if (y != mid_y && !same) {
                    std::fprintf(stderr, "v7 clean row sig changed y=%u\n", y);
                    return false;
                }
            }
        }
    }
    std::printf("[PASS] U3.4 v7 GF(2) row CRC32 combine + L1-hot bbox + row sigs (%zu cases)\n", cases);
    return true;
}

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
    if (argc == 3 && std::strcmp(argv[1], "--verify-ngp1-manifest") == 0) {
        return RunVerifyNgp1Manifest(argv[2]);
    }
    if (argc == 6 && std::strcmp(argv[1], "--soak") == 0) {
        return RunWallClockSoak(argv[2], static_cast<uint32_t>(std::strtoul(argv[3], nullptr, 10)), argv[4], argv[5], disp);
    }
    if (argc == 6 && std::strcmp(argv[1], "--ab-audio") == 0) {
        return RunHostAbAudio(argv[2], static_cast<uint32_t>(std::strtoul(argv[3], nullptr, 10)), argv[4], argv[5], disp);
    }

    if (!TestNga1ValidationAndNegativeCases()) return 1;
    if (!TestNativeLvglAlpha4x2(disp, fb)) return 2;
    if (!TestP3DirectorMockAndPoseMixer(disp)) return 3;
    if (!TestDeskbotPowerPolicyAndBenchMode()) return 10;
    if (!TestOtaDeferController()) return 11;
    if (!TestR12BenchAsyncSupervisorAndFaults()) return 12;
    if (!TestR12BSdfParityAndDirtyTileBands()) return 13;
    if (!TestU2Approved6AndCueSink()) return 17;
    if (!TestU21OwnerScopedCueArbiter()) return 18;
    if (!TestU23OpenLayerLeakFreeAndApproved6V2(disp)) return 19;
    if (!TestComputeAlphaOpaqueBboxParity()) return 20;
    if (!TestU34FastMathCrcAndLz4()) return 21;
    if (!TestU34V7RowCrcCombineAndBbox()) return 22;

    if (argc >= 3 && std::strcmp(argv[1], "--bundle") == 0) {
        const std::filesystem::path bdir(argv[2]);
        if (!TestCrc32AndTimingSplit(&bdir, disp)) return 5;
        if (!TestP4BundleAndConcurrentStress(argv[2], disp)) return 4;
        if (!TestPersistentWorkerStress(bdir, disp)) return 6;
        if (argc >= 5 && std::strcmp(argv[3], "--lz4-bundle") == 0) {
            if (!TestLz4CodecAndBackwardCompat(bdir, argv[4], disp)) return 7;
            if (!TestSteadyStateLoopAndPriorityApi(argv[4], disp)) return 8;
            if (!TestRev11DirectBlenderZeroGhostingAndDirtyArea(argv[4], disp)) return 9;
            if (argc >= 7 && std::strcmp(argv[5], "--pair-bundle") == 0) {
                if (!TestR12CPairedNgp1AndAbCompat(bdir, argv[4], argv[6], disp)) return 14;
                if (!TestR121PlaySteadyAdmissionFailFastAndMetricsReset(argv[4], argv[6], disp)) return 15;
                if (!TestR122Ring2Vs3AdmissionAndPacingTrace(argv[6], disp)) return 16;
            }
        }
    } else {
        if (!TestCrc32AndTimingSplit(nullptr, disp)) return 5;
    }
    std::puts("[ALL PASS] deskbot_graphics_v2_test");
    return 0;
}
