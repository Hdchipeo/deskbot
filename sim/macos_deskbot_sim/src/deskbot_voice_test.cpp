#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include "deskbot_rig_registry.h"
#include "deskbot_scenario_engine.h"
#include "round_display_bridge.h"
#include "sd_voice_audio.h"

namespace {
struct Probe {
    deskbot_sim::SdVoiceAudio audio;
    deskbot::VoiceCommand events[512]{};
    unsigned count = 0, starts = 0, skips = 0;
    static bool Callback(const deskbot::VoiceCommand& command, void* ptr) {
        auto& self = *static_cast<Probe*>(ptr);
        if (self.count < 512)
            self.events[self.count++] = command;
        if (command.kind == deskbot::VoiceCommand::Kind::kStart)
            ++self.starts;
        if (command.kind == deskbot::VoiceCommand::Kind::kSkip)
            ++self.skips;
        return self.audio.Command(command);
    }
};
#define REQUIRE(condition)                                                    \
    do {                                                                      \
        if (!(condition)) {                                                   \
            std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
            return 1;                                                         \
        }                                                                     \
    } while (false)
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    lv_init();
    deskbot_sim::RoundDisplayBridge display;
    deskbot::DeskbotEyes eyes;
    REQUIRE(display.Init(nullptr, 0, 0) && eyes.Init(display.GetScreen()));
    const auto original = eyes.GetConfig();
    Probe probe;
    REQUIRE(probe.audio.Init(argv[1]));
    REQUIRE(probe.audio.LoadedCount() == 88);
    deskbot::ScenarioEngine engine;
    REQUIRE(engine.Init(&eyes));
    engine.SetVoiceCallback(Probe::Callback, &probe);
    unsigned total = 0;
    for (size_t i = 0; i < deskbot::kLibrarySceneCount; ++i) {
        const auto& recipe = deskbot::RigRecipeAt(i);
        deskbot::ScenarioDef def{};
        REQUIRE(deskbot::LoadLibraryScenario(recipe.name, def));
        const unsigned before = probe.starts;
        REQUIRE(engine.PlayCustomScenario(def, 30));
        uint64_t energy = 0;
        const uint32_t length = def.duration_ms * (def.loop ? 3 : 1);
        for (uint32_t ms = 0; ms < length; ms += 20) {
            engine.Tick(20, deskbot::DeviceUiState::kIdle);
            int16_t pcm[480]{};
            probe.audio.Render(pcm, 480);
            for (auto sample : pcm)
                energy += static_cast<uint64_t>(std::abs(static_cast<int>(sample)));
            eyes.SetSceneVoiceActive(probe.audio.IsPlaying());
            eyes.SetAudioRms(probe.audio.Rms());
            eyes.Tick(20);
            REQUIRE(std::memcmp(&original, &eyes.GetConfig(), sizeof(original)) == 0);
        }
        REQUIRE(probe.starts - before == recipe.voice->count);
        REQUIRE((energy > 0) == (recipe.voice->count > 0));
        engine.StopScenario(false);
        REQUIRE(!probe.audio.IsPlaying());
        total += recipe.voice->count;
        std::printf("PASS %s: %u voices, %s, PCM energy=%llu\n", recipe.name, recipe.voice->count,
                    def.loop ? "3 loops / intro once" : "one shot",
                    static_cast<unsigned long long>(energy));
    }
    REQUIRE(total == 88);

    auto reset = [&]() {
        engine.StopScenario(false);
        engine.Tick(61000, deskbot::DeviceUiState::kIdle);
    };
    deskbot::ScenarioDef def{};
    REQUIRE(deskbot::LoadLibraryScenario("greet_hello__v1", def));
    reset();
    probe.count = 0;
    REQUIRE(engine.PlayCustomScenario(def, 30));
    for (int i = 0; i < 65; ++i) {
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
        int16_t pcm[480]{};
        probe.audio.Render(pcm, 480);
    }
    REQUIRE(probe.audio.IsPlaying());
    const auto old_start = probe.events[probe.count - 1];
    engine.StopScenario(false);
    REQUIRE(!probe.audio.IsPlaying());
    REQUIRE(engine.PlayCustomScenario(def, 30));
    REQUIRE(!probe.audio.Command(
        old_start));  // Stale generation rejected even before the new first cue.
    const unsigned before_cooldown = probe.starts;
    for (int i = 0; i < 240; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.starts == before_cooldown && probe.skips > 0);

    reset();
    REQUIRE(engine.PlayCustomScenario(def, 30));
    for (int i = 0; i < 65; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.audio.IsPlaying());
    eyes.SetDeviceState(deskbot::DeviceUiState::kSpeaking);
    engine.Tick(20, deskbot::DeviceUiState::kSpeaking);
    REQUIRE(!probe.audio.IsPlaying());
    eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);
    const unsigned blocked_starts = probe.starts;
    for (int i = 0; i < 100; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.starts == blocked_starts);  // No catch-up.

    reset();
    const unsigned late_starts = probe.starts;
    REQUIRE(engine.PlayCustomScenario(def, 30));
    engine.Tick(1600, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.starts ==
            late_starts);  // Late onset skipped instead of desynchronizing the scene.

    reset();
    engine.SetServoCallbacks([](const deskbot::SceneServoReference&, void*) {},
                             [](float& pan, float& tilt, float& pv, float& tv, void*) {
                                 pan = 40;
                                 tilt = -14;
                                 pv = tv = 0;
                             },
                             nullptr);
    REQUIRE(engine.PlayCustomScenario(def, 30));
    REQUIRE(engine.IsPreparingServo());
    const unsigned pre_roll_starts = probe.starts;
    while (engine.IsPreparingServo())
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.starts == pre_roll_starts);
    for (int i = 0; i < 65; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.audio.IsPlaying());
    engine.OnUserActivity();
    REQUIRE(!probe.audio.IsPlaying());
    engine.SetServoCallbacks(nullptr, nullptr, nullptr);

    reset();
    REQUIRE(deskbot::LoadLibraryScenario("mus_edm_rave__v1", def));
    REQUIRE(engine.PlayCustomScenario(def, 30));
    deskbot::MusicFrame music{};
    music.external_music_active = true;
    engine.SetMusicFrame(music);
    const unsigned music_starts = probe.starts;
    for (int i = 0; i < 100; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.starts == music_starts);
    music.external_music_active = false;
    engine.SetMusicFrame(music);

    reset();
    deskbot::ActingRig::Inputs inputs{};
    inputs.weather = deskbot::WeatherCondition::kSunny;
    engine.SetRigInputs(inputs);
    REQUIRE(deskbot::LoadLibraryScenario("weather_rainy__v1", def));
    REQUIRE(engine.PlayCustomScenario(def, 30));
    for (int i = 0; i < 80; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.audio.IsPlaying());
    REQUIRE(probe.events[probe.count - 1].cue ==
            &deskbot::FindRigRecipe("weather_sunny__v1")->voice->cues[0]);
    reset();
    inputs.weather = deskbot::WeatherCondition::kSnow;
    engine.SetRigInputs(inputs);
    REQUIRE(engine.PlayCustomScenario(def, 30));
    const unsigned snow_starts = probe.starts;
    for (int i = 0; i < 100; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.starts == snow_starts);  // No umbrella/sun words over a snow scene.
    reset();
    inputs.weather = deskbot::WeatherCondition::kUnknown;
    engine.SetRigInputs(inputs);
    REQUIRE(deskbot::LoadLibraryScenario("greet_hello__v1", def));
    REQUIRE(engine.PlayCustomScenario(def, 30));
    for (int i = 0; i < 65; ++i)
        engine.Tick(20, deskbot::DeviceUiState::kIdle);
    REQUIRE(probe.audio.IsPlaying());
    eyes.SetDeviceState(deskbot::DeviceUiState::kListening);
    engine.Tick(20, deskbot::DeviceUiState::kListening);
    REQUIRE(!probe.audio.IsPlaying());
    eyes.SetDeviceState(deskbot::DeviceUiState::kIdle);

    // Bounded/CRC/path validation: missing and byte-corrupt files must not become PCM.
    const auto negative =
        std::filesystem::temp_directory_path() /
        ("deskbot-voice-negative-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(std::filesystem::create_directory(negative));
    std::filesystem::create_directories(negative / "sounds/voice");
    {
        deskbot_sim::SdVoiceAudio bad;
        REQUIRE(!bad.Init(negative));
    }
    std::filesystem::create_directory(negative / "config");
    std::filesystem::copy_file(std::filesystem::path(argv[1]) / "config/rig-registry.txt",
                               negative / "config/rig-registry.txt");
    for (size_t i = 0; i < deskbot::kLibrarySceneCount; ++i) {
        const auto* plan = deskbot::RigRecipeAt(i).voice;
        for (unsigned k = 0; k < plan->count; ++k)
            std::filesystem::copy_file(
                std::filesystem::path(argv[1]) / "sounds" / plan->cues[k].asset,
                negative / "sounds" / plan->cues[k].asset);
    }
    {
        deskbot_sim::SdVoiceAudio valid;
        REQUIRE(valid.Init(negative));
    }
    const auto* cue = &deskbot::RigRecipeAt(0).voice->cues[0];
    std::filesystem::remove(negative / "sounds" / cue->asset);
    {
        deskbot_sim::SdVoiceAudio bad;
        REQUIRE(!bad.Init(negative));
    }
    std::filesystem::copy_file(std::filesystem::path(argv[1]) / "sounds" / cue->asset,
                               negative / "sounds" / cue->asset,
                               std::filesystem::copy_options::overwrite_existing);
    {
        std::fstream file(negative / "sounds" / cue->asset,
                          std::ios::binary | std::ios::in | std::ios::out);
        file.put('X');
    }
    {
        deskbot_sim::SdVoiceAudio bad;
        REQUIRE(!bad.Init(negative));
    }
    std::filesystem::remove_all(negative);
    std::printf(
        "PASS 50 timelines / 88 decoded voices; intro-once, cooldown, stale/cancel, AI preemption, "
        "no catch-up, pre-roll, touch, external music, CRC/missing guard, unchanged eye config; "
        "PCM cache %zu bytes\n",
        probe.audio.PcmBytes());
    return 0;
}
