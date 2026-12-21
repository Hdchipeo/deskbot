#include "sd_bundle_media.h"
#include "deskbot_scenario_codec.h"
#include "round_display_bridge.h"
#include "deskbot_motion.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <fstream>

namespace deskbot_sim {
namespace fs = std::filesystem;
namespace {
std::string Extension(const fs::path& path) {
    auto ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    return ext;
}

bool Inside(const fs::path& root, const fs::path& path) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
}
} // namespace

bool SdBundleMedia::InitSlot(Slot& slot, lv_obj_t* parent) {
    slot.image = lv_image_create(parent);
    slot.gif = lv_gif_create(parent);
    if (!slot.image || !slot.gif) return false;
    for (auto* obj : {slot.image, slot.gif}) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
    lv_gif_set_color_format(slot.gif, LV_COLOR_FORMAT_ARGB8888);
    lv_gif_set_auto_pause_invisible(slot.gif, true);
    return true;
}

bool SdBundleMedia::Init(const fs::path& root, deskbot::DeskbotEyes& eyes) {
    std::error_code ec;
    root_ = fs::weakly_canonical(root, ec);
    if (ec || !fs::is_directory(root_, ec)) {
        std::snprintf(status_, sizeof(status_), "SD root missing: %.180s", root.string().c_str());
        return false;
    }
    if (!InitSlot(bg_, eyes.GetBackgroundLayer()) || !InitSlot(fg_, eyes.GetForegroundLayer())) return false;
    lv_obj_add_event_cb(bg_.gif, [](lv_event_t* event) {
        auto& self = *static_cast<SdBundleMedia*>(lv_event_get_user_data(event));
        if (self.story_clock_) self.story_complete_ = true;
    }, LV_EVENT_READY, this);
    std::ifstream marker(root_/"config/rig-registry.txt");
    std::string identity;std::getline(marker,identity);
    const auto expected=std::to_string(deskbot::kRigRegistryVersion)+" "+deskbot::kRigRegistrySha256;
    const bool compatible=identity==expected;
    std::array<bool,deskbot::kLibrarySceneCount> seen{};
    size_t scene_count=0;
    for (const auto& folder : {"scenarios", "media"}) {
        if(folder==std::string("scenarios")&&!compatible)continue;
        const auto base = root_ / folder;
        if (!fs::is_directory(base, ec)) continue;
        for (fs::recursive_directory_iterator it(base, fs::directory_options::skip_permission_denied, ec), end;
             it != end && !ec; it.increment(ec)) {
            if (!it->is_regular_file(ec) || it->path().filename().string().front() == '.') continue;
            const auto canonical = fs::weakly_canonical(it->path(), ec);
            if (ec || !Inside(root_, canonical)) continue;
            const auto ext = Extension(canonical);
            if ((folder == std::string("scenarios") && ext == ".dbs") ||
                (folder == std::string("media") && (ext == ".gif" || ext == ".bin" || ext == ".png"))) {
                if(ext==".dbs") {
                    std::array<uint8_t,deskbot::kDbsMaxPacketSize+1> bytes{};
                    std::ifstream packet(canonical,std::ios::binary);packet.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
                    deskbot::ScenarioDef def{};
                    const auto count=static_cast<size_t>(packet.gcount());
                    if(!deskbot::DecodeBinaryScenario(bytes.data(),count,def))continue;
                    const auto* recipe=deskbot::FindRigRecipe(def.name);
                    if(!recipe||std::strcmp(recipe->name,def.name)||count!=recipe->bytes||std::memcmp(bytes.data(),recipe->packet,count))continue;
                    size_t idx=0;while(idx<deskbot::kLibrarySceneCount && &deskbot::RigRecipeAt(idx)!=recipe)++idx;
                    if(idx<deskbot::kLibrarySceneCount) { if(seen[idx])continue; seen[idx]=true;++scene_count; }
                }
                entries_.push_back({it->path().lexically_relative(root_).generic_string(), ext == ".dbs"});
            }
        }
    }
    registry_compatible_=compatible && scene_count==deskbot::kLibrarySceneCount;
    if(!registry_compatible_)entries_.erase(std::remove_if(entries_.begin(),entries_.end(),[](const auto& e){return e.scenario;}),entries_.end());
    std::sort(entries_.begin(), entries_.end(), [](const auto& a, const auto& b) { return a.path < b.path; });
    std::snprintf(status_, sizeof(status_), registry_compatible_?"SD ready: %zu files":"Rig registry mismatch/incomplete: media only (%zu files)", entries_.size());
    return true;
}

bool SdBundleMedia::Resolve(const char* relative_path, fs::path& out) const {
    if (!relative_path || !*relative_path) return false;
    const fs::path relative(relative_path);
    if (relative.is_absolute()) return false;
    for (const auto& part : relative) if (part == "..") return false;
    for (const auto& prefix : {"", "media", "sounds"}) {
        std::error_code ec;
        auto candidate = fs::weakly_canonical(root_ / prefix / relative, ec);
        if (!ec && Inside(root_, candidate) && fs::is_regular_file(candidate, ec)) {
            out = std::move(candidate);
            return true;
        }
    }
    return false;
}

void SdBundleMedia::Bind(deskbot::ScenarioEngine& scenarios) {
    scenarios.SetMediaCallback([](const char* path, uint8_t placement, bool active, void* user) {
        auto& self = *static_cast<SdBundleMedia*>(user);
        if (active) self.Show(false, path, placement); else self.Hide(false);
    }, this);
    scenarios.SetBgMediaCallback([](const char* path, uint8_t opacity, bool active, void* user) {
        auto& self = *static_cast<SdBundleMedia*>(user);
        if (active) self.Show(true, path, 1, opacity); else self.Hide(true);
    }, this);
}

void SdBundleMedia::Hide(bool background) {
    if (background) story_clock_ = false;
    auto& slot = background ? bg_ : fg_;
    if (slot.image) lv_obj_add_flag(slot.image, LV_OBJ_FLAG_HIDDEN);
    if (slot.gif) {
        lv_gif_pause(slot.gif);
        lv_obj_add_flag(slot.gif, LV_OBJ_FLAG_HIDDEN);
    }
    slot.visible = false;
}

void SdBundleMedia::HideAll() {
    Hide(true);
    Hide(false);
    std::snprintf(status_, sizeof(status_), "SD media stopped");
}
bool SdBundleMedia::IsVisible(bool background) const { return (background ? bg_ : fg_).visible; }
lv_obj_t* SdBundleMedia::GifObject(bool background) const { return (background ? bg_ : fg_).gif; }

uint32_t SdBundleMedia::ScenarioDelta(uint32_t wall_dt_ms, const char* scenario_name) {
    if (!story_clock_ || !scenario_name || std::strncmp(scenario_name, "story_", 6)) return wall_dt_ms;
    const auto index = lv_gif_get_current_frame_index(bg_.gif);
    const uint32_t clock = story_complete_ ? 64000U :
        std::max(1U, static_cast<uint32_t>(std::max(0, index - 1)) * 125U);
    const auto delta = clock > story_elapsed_ms_ ? clock - story_elapsed_ms_ : 0U;
    story_elapsed_ms_ = clock;
    return delta;
}

bool SdBundleMedia::Show(bool background, const char* relative_path, uint8_t placement, uint8_t opacity) {
    auto& slot = background ? bg_ : fg_;
    Hide(background); // A failed replacement must not leave the old media visible.
    fs::path path;
    if (!slot.image || !Resolve(relative_path, path)) {
        std::snprintf(status_, sizeof(status_), "Missing/unsafe media: %.180s", relative_path ? relative_path : "(null)");
        std::fprintf(stderr, "[SD] %s\n", status_);
        return false;
    }
    const auto ext = Extension(path);
    const bool gif = ext == ".gif";
    if (!gif && ext != ".png" && ext != ".bin") return false;
    if (gif) {
        std::array<uint8_t, 10> header{};
        std::ifstream input(path, std::ios::binary);
        input.read(reinterpret_cast<char*>(header.data()), header.size());
        const unsigned w = header[6] | (header[7] << 8U), h = header[8] | (header[9] << 8U);
        if (!input || (std::memcmp(header.data(), "GIF87a", 6) && std::memcmp(header.data(), "GIF89a", 6)) ||
            !w || !h || w > 466 || h > 466 || w % 2 || h % 2) {
            std::snprintf(status_, sizeof(status_), "Invalid GIF header/bounds: %.170s", relative_path);
            return false;
        }
    }
    if (path.generic_string().size() >= 256) {
        std::snprintf(status_, sizeof(status_), "Media path exceeds LVGL stdio limit (255 bytes)");
        return false;
    }
    slot.source = "S:" + path.generic_string();
    lv_obj_t* obj = gif ? slot.gif : slot.image;
    if (gif) {
        // set_src decodes synchronously, before LVGL has laid out a newly sized
        // image. Do not let auto-pause skip that first frame while it is hidden.
        lv_gif_set_auto_pause_invisible(obj, false);
        lv_gif_set_src(obj, slot.source.c_str());
        if (!lv_gif_is_loaded(obj)) {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
            std::snprintf(status_, sizeof(status_), "GIF decode failed: %.180s", relative_path);
            return false;
        }
        lv_image_set_scale(obj, 256);
        if (background || placement == 1) {
            // Background and centre GIFs cover the viewport. Small top/bottom
            // animated icons retain their authored size and eye-safe placement.
            const auto* buffer = static_cast<const lv_draw_buf_t*>(lv_image_get_src(obj));
            const auto shorter = std::min(buffer->header.w, buffer->header.h);
            lv_image_set_scale(obj, (466U * 256U + shorter - 1U) / shorter);
        }
    } else {
        lv_image_header_t header{};
        if (lv_image_decoder_get_info(slot.source.c_str(), &header) != LV_RESULT_OK) {
            std::snprintf(status_, sizeof(status_), "Image decode failed: %.180s", relative_path);
            return false;
        }
        lv_image_set_src(obj, slot.source.c_str());
    }
    if (placement == 0) lv_obj_align(obj, LV_ALIGN_TOP_MID, 0, 44);
    else if (placement == 2) lv_obj_align(obj, LV_ALIGN_BOTTOM_MID, 0, -44);
    else lv_obj_align(obj, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_opa(obj, opacity, 0);
    if (background) lv_obj_move_background(obj); else lv_obj_move_foreground(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    if (gif) {
        lv_obj_update_layout(obj);
        lv_gif_set_auto_pause_invisible(obj, true);
    }
    slot.visible = true;
    if (background && gif && std::strstr(relative_path, "gifs/stories/") != nullptr) {
        // LVGL 9.5 set_src replaces the stream but retains cur_frame_index.
        // Reset explicitly on every story (including UDP replacement), then
        // restore a single play because restart changes loop_count to -1.
        lv_gif_restart(obj);
        story_clock_ = true;
        story_complete_ = false;
        story_elapsed_ms_ = 0;
        lv_gif_set_loop_count(obj, 1);
    }
    std::snprintf(status_, sizeof(status_), "%s: %.200s", background ? "BG" : "FG", relative_path);
    std::printf("[SD] %s\n", status_);
    return true;
}

bool SdBundleMedia::PlayScenario(const char* relative_path, deskbot::ScenarioEngine& scenarios) {
    fs::path path;
    if (!registry_compatible_ || !Resolve(relative_path, path) || Extension(path) != ".dbs") return false;
    std::array<uint8_t, deskbot::kDbsMaxPacketSize + 1> data{};
    std::ifstream file(path, std::ios::binary);
    file.read(reinterpret_cast<char*>(data.data()), data.size());
    deskbot::ScenarioDef def{};
    if (!deskbot::DecodeBinaryScenario(data.data(), static_cast<size_t>(file.gcount()), def)) {
        std::snprintf(status_, sizeof(status_), "Scenario CRC/decode failed: %.170s", relative_path);
        return false;
    }
    const auto* recipe=deskbot::FindRigRecipe(def.name);
    if(!recipe || std::strcmp(recipe->name,def.name) || recipe->bytes!=static_cast<size_t>(file.gcount()) ||
       std::memcmp(data.data(),recipe->packet,recipe->bytes))return false;
    std::ifstream marker(root_/"config/rig-registry.txt");std::string identity;std::getline(marker,identity);
    if(identity!=std::to_string(deskbot::kRigRegistryVersion)+" "+deskbot::kRigRegistrySha256)return false;
    scenarios.StopScenario(false);
    HideAll();
    const bool ok = scenarios.PlayCustomScenario(def, 30);
    if (ok) std::snprintf(status_, sizeof(status_), "Playing: %s", def.name);
    return ok;
}

int VerifySdMedia(const fs::path& root) {
    lv_init();
    RoundDisplayBridge display;
    deskbot::DeskbotEyes eyes;
    SdBundleMedia media;
    if (!display.Init(nullptr, 0, 0) || !eyes.Init(display.GetScreen()) || !media.Init(root, eyes)) return 1;
    size_t gifs = 0, images = 0, reaction_cards = 0;
    unsigned completed_cycles = 0;
    lv_obj_add_event_cb(media.GifObject(false), [](lv_event_t* e) {
        ++*static_cast<unsigned*>(lv_event_get_user_data(e));
    }, LV_EVENT_READY, &completed_cycles);
    auto tick = [&]() { lv_tick_inc(20); lv_timer_handler(); };
    for (const auto& entry : media.Entries()) {
        if (entry.scenario) continue;
        if (!media.Show(false, entry.path.c_str())) {
            std::fprintf(stderr, "[FAIL] %s\n", media.Status());
            return 2;
        }
        tick();
        if (Extension(entry.path) == ".gif") {
            auto* gif = media.GifObject(false);
            const auto frames = lv_gif_get_frame_count(gif);
            lv_gif_restart(gif); // get_frame_count scans the stream; start again.
            lv_gif_set_loop_count(gif, 0);
            if (frames < 1) return 3;
            bool completed = false;
            completed_cycles = 0;
            int max_index = 0;
            const bool reaction_card = entry.path.rfind("media/gifs/giphy/", 0) == 0;
            for (int ms = 0; ms < 90000; ms += 20) {
                tick();
                if (reaction_card) {
                    // Verify the decoded LVGL pixels, not Pillow's composited
                    // preview. Delta transparency used to expose the live face.
                    const auto* buffer = static_cast<const lv_draw_buf_t*>(lv_image_get_src(gif));
                    if (!buffer || (buffer->header.w != 300 && buffer->header.w != 466) ||
                        buffer->header.h != buffer->header.w ||
                        buffer->header.cf != LV_COLOR_FORMAT_ARGB8888) return 14;
                    for (uint32_t y = 0; y < buffer->header.h; ++y) {
                        for (uint32_t x = 0; x < buffer->header.w; ++x) {
                            if (buffer->data[y * buffer->header.stride + x * 4 + 3] != 255) {
                                std::fprintf(stderr, "[FAIL] Reaction mat became transparent: %s, frame=%d, x=%u y=%u\n",
                                             entry.path.c_str(), lv_gif_get_current_frame_index(gif), x, y);
                                return 15;
                            }
                        }
                    }
                }
                max_index = std::max(max_index, lv_gif_get_current_frame_index(gif));
                // The decoder returns 0 on the final frame, resetting its index
                // before READY. Check a full cycle and the preceding indices.
                if (completed_cycles && max_index >= frames - 1) { completed = true; break; }
            }
            if (!completed || !lv_gif_is_loaded(gif)) {
                std::fprintf(stderr, "[FAIL] GIF timeline did not decode: %s (%d frames, reached=%d, visible=%d)\n", entry.path.c_str(), frames, max_index, lv_obj_is_visible(gif));
                return 4;
            }
            ++gifs;
            if (reaction_card) ++reaction_cards;
        } else ++images;
        media.Hide(false);
    }
    struct MotionProbe {
        deskbot::MotionEngine engine;
        unsigned calls = 0;
    } probe;
    probe.engine.Init(nullptr);
    deskbot::ScenarioEngine scenarios;
    if (!scenarios.Init(&eyes, [](float pan, float tilt, float duration, deskbot::EaseType ease, void* user) {
        auto& p = *static_cast<MotionProbe*>(user);
        ++p.calls;
        p.engine.SetTargetPose(pan, tilt, duration, ease);
    }, &probe)) return 5;
    media.Bind(scenarios);
    // The library rig does not hide the native face with GIF layers. Independently
    // exercise SD media callbacks with a transient fixture, not a 51st scene.
    deskbot::ScenarioDef fixture{};fixture.id=deskbot::kCustomScenarioId;fixture.duration_ms=3000;
    std::snprintf(fixture.name,sizeof(fixture.name),"media_fixture");
    std::snprintf(fixture.bg_media_asset,sizeof(fixture.bg_media_asset),"gifs/bg/neon_stars.gif");
    std::snprintf(fixture.media_asset,sizeof(fixture.media_asset),"gifs/emotion/happy_bounce.gif");
    fixture.bg_media_opacity=145;fixture.media_placement=1;
    if (!scenarios.PlayCustomScenario(fixture,30) || !media.IsVisible(true) || !media.IsVisible(false)) return 6;
    const int first=lv_gif_get_current_frame_index(media.GifObject(true));
    for(int i=0;i<20;++i)tick();
    if(lv_gif_get_current_frame_index(media.GifObject(true))==first)return 7;
    scenarios.StopScenario(false);
    if(media.IsVisible(true)||media.IsVisible(false))return 8;
    if(!scenarios.PlayCustomScenario(fixture,30))return 9;
    if (media.Show(false, "../outside.gif") || media.IsVisible(false)) return 11;
    if (media.Show(false, "gifs/missing.gif")) return 12;
    media.HideAll();
    size_t stories = 0;
    for (const auto& entry : media.Entries()) {
        if (!entry.scenario || entry.path.find("/story_") == std::string::npos) continue;
        std::array<uint8_t, deskbot::kDbsMaxPacketSize + 1> bytes{};
        std::ifstream file(root / entry.path, std::ios::binary);
        file.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
        deskbot::ScenarioDef def{};
        if (!deskbot::DecodeBinaryScenario(bytes.data(), static_cast<size_t>(file.gcount()), def)) return 16;
        if (def.duration_ms != 64000 || def.loop || def.eye_key_count != 8 || def.motion_key_count != 8) return 17;
        if (!media.PlayScenario(entry.path.c_str(), scenarios)) return 18;
        if (lv_gif_get_current_frame_index(media.GifObject(true)) != 0) return 24;
        probe.calls = 0; // Exclude the explicit home command while replacing the previous scene.
        uint32_t elapsed = 0;
        uint32_t wall_ms = 0;
        for (; wall_ms < 90000 && scenarios.IsActive(); wall_ms += 20) {
            const auto dt = media.ScenarioDelta(20, def.name);
            elapsed += dt;
            scenarios.Tick(dt, deskbot::DeviceUiState::kIdle);
            probe.engine.Tick(20);
            eyes.Tick(20);
            tick();
            const auto& telemetry = probe.engine.GetTelemetry();
            if (!std::isfinite(telemetry.pan_deg) || !std::isfinite(telemetry.tilt_deg) ||
                std::fabs(telemetry.pan_deg) > 22.1f || std::fabs(telemetry.tilt_deg) > 12.1f) return 19;
            // At each act check the real eye state and target command after the
            // shared timeline has fired, rather than only checking JSON counts.
            if (scenarios.IsActive()) {
                const auto k = std::min<uint32_t>(7, elapsed / 8000);
                if (eyes.GetEmotion() != def.eye_keys[k].emotion) return 20;
                if (std::fabs(telemetry.pan_target_deg - def.motion_keys[k].pan_deg) > .01f ||
                    std::fabs(telemetry.tilt_target_deg - def.motion_keys[k].tilt_deg) > .01f) return 21;
            }
        }
        // Eight authored commands plus the normal home command at completion.
        if (scenarios.IsActive() || media.IsVisible(true) || media.IsVisible(false) || probe.calls != 9) return 22;
        if (std::fabs(probe.engine.GetTelemetry().pan_deg) > .5f ||
            std::fabs(probe.engine.GetTelemetry().tilt_deg) > .5f) return 23;
        ++stories;
        std::printf("[PASS] Full story: %s (64s authored, %ums decoder clock, 8 eye + 8 min-jerk servo acts, clean end)\n", def.name, wall_ms);
    }
    if (!display.GetStats().all_aligned_2px) return 13;
    std::printf("[PASS] SD media: %zu GIF timelines + %zu images; dual GIF, scenario callbacks, replacement, stop, missing/path guards, CO5300 2px\n", gifs, images);
    if (reaction_cards) std::printf("[PASS] %zu reactions retain a fully opaque square in every decoded LVGL frame\n", reaction_cards);
    if (stories) std::printf("[PASS] %zu complete story timelines, %zu servo commands, finite poses, return to centre\n", stories, stories * 8);
    return 0;
}
} // namespace deskbot_sim
