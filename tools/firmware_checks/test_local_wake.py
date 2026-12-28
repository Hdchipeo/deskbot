"""Run the actual Deskbot wake continuation with fake audio, state, telemetry, and async worker."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "firmware/xiaozhi-esp32/main/application.cc").read_text()
start = source.index("void Application::BeginWakeWordInvoke(")
end = source.index("void Application::HandleStateChangedEvent()", start)
functions = source[start:end]
harness = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#define CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT 1
// Test the board guard even if a stale config enabled wake data.
#define CONFIG_SEND_WAKE_WORD_DATA 1
#define ESP_LOGI(...) ((void)0)
#define DESKBOT_VOICE_NET_HOST_TEST 1
#include "voice_net_worker.h"
#include "voice_wake_telemetry.h"

enum DeviceState { kDeviceStateIdle, kDeviceStateConnecting, kDeviceStateListening };
enum class PowerSaveLevel { PERFORMANCE };
static int64_t g_fake_us = 1000000;
static int64_t esp_timer_get_time() { return g_fake_us++; }
static bool g_wake_greeting_enabled = false;
namespace deskbot_fw {
static bool IsWakeGreetingEnabled() { return g_wake_greeting_enabled; }
}
std::vector<std::string> events;
struct Board {
    static Board& GetInstance() { static Board b; return b; }
    void SetPowerSaveLevel(PowerSaveLevel) { events.push_back("radio_perf"); }
    void NotifyWakeDetectedFeedback() { events.push_back("local_ack"); }
};
struct Audio {
    bool running=false;
    bool reuse=false;
    int send_queue=2;
    void EncodeWakeWord(){ assert(false); }
    void EnableWakeWordDetection(bool enable){ events.push_back(enable?"wake_on":"wake_off"); }
    void EnableVoiceProcessing(bool enabled,bool reuse_input=false) {
        running=enabled;reuse=reuse_input;
        events.push_back(enabled?"mic_on":"mic_off");
    }
    bool IsAudioProcessorRunning(){ return running; }
    std::unique_ptr<int> PopPacketFromSendQueue(){
        if(send_queue<=0) return nullptr;
        --send_queue;return std::make_unique<int>(1);
    }
};
struct Protocol {
    bool opened=false;
    bool success=true;
    Audio* audio=nullptr;
    bool IsAudioChannelOpened(){return opened;}
    bool OpenAudioChannel(){
        assert(audio && audio->running);
        events.push_back("connect");opened=success;return success;
    }
    void SendStartListening(ListeningMode){
        assert(opened && audio->running);
        events.push_back("start");
    }
    void SendWakeWordDetected(const std::string&){assert(false);}
    void CancelPendingIo(){events.push_back("cancel_preconnect");}
};
struct Application {
    Audio audio_service_;
    Protocol network;
    Protocol* protocol_=&network;
    DeviceState state=kDeviceStateIdle;
    ListeningMode listening_mode_=kListeningModeAutoStop;
    bool play_popup_on_listening_=true;
    bool transition=true;
    std::atomic<bool> voice_io_running_{false};
    std::atomic<bool> preconnect_in_flight_{false};
    std::atomic<bool> has_opened_voice_once_{false};
    std::atomic<bool> voice_wake_speech_detected_{false};
    std::atomic<uint32_t> active_voice_gen_{0};
    std::atomic<uint32_t> wake_seq_{0};
    std::mutex wake_sample_mutex_;
    deskbot_fw::WakeLatencySample wake_sample_;
    deskbot_fw::WakeEarlySpeechTracker wake_early_speech_;
    deskbot_fw::VoiceNetQueue voice_net_queue_;
    Application(){network.audio=&audio_service_;}
    Protocol* GetProtocolCopy(){return protocol_;}
    bool SetDeviceState(DeviceState next){if(!transition)return false;state=next;return true;}
    DeviceState GetDeviceState(){return state;}
    ListeningMode GetDefaultListeningMode(){return kListeningModeAutoStop;}
    void SetListeningMode(ListeningMode mode){listening_mode_=mode;state=kDeviceStateListening;}
    void ConfigureWakeWordForListening(){events.push_back("configured");}
    void Schedule(std::function<void()>){assert(false);}
    void BeginWakeWordInvoke(const std::string&);
    void ContinueWakeWordInvoke(const std::string&);
};
''' + functions + r'''
int main(){
    // 1. Inline fallback path (when voice_io worker is inactive).
    Application app;
    app.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"local_ack","radio_perf","wake_off","mic_on","radio_perf","connect","start","configured"}));
    assert(app.state==kDeviceStateListening && app.audio_service_.reuse &&
        !app.play_popup_on_listening_ && app.audio_service_.send_queue==2);
    assert(app.wake_sample_.t_local_ack_us >= app.wake_sample_.t_wake_detect_us);

    // 2. Async off-loop voice_io path: immediate local ack + mic + queued open (never blocks main task).
    events.clear();
    g_wake_greeting_enabled = true;
    Application async_app;
    async_app.voice_io_running_.store(true);
    async_app.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"local_ack","radio_perf","wake_off","mic_on","radio_perf"}));
    assert(async_app.state==kDeviceStateConnecting && async_app.audio_service_.send_queue==2);
    deskbot_fw::VoiceNetWorkItem queued{};
    assert(async_app.voice_net_queue_.WaitPop(queued));
    assert(queued.is_control && queued.control.type==deskbot_fw::VoiceNetCmdType::kOpen);
    assert(queued.control.greeting_enabled && !queued.control.wake_id.empty());
    assert(queued.control.wake_word=="Nemo");
    g_wake_greeting_enabled = false;

    // 3. Existing open channel inline.
    events.clear();
    Application existing;
    existing.network.opened=true;
    existing.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"local_ack","radio_perf","wake_off","mic_on","radio_perf","start","configured"}));

    // 4. Connection failure recovery.
    events.clear();
    Application failed;
    failed.network.success=false;
    failed.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"local_ack","radio_perf","wake_off","mic_on","radio_perf","connect","mic_off"}));
    assert(failed.state==kDeviceStateIdle && !failed.audio_service_.running && failed.audio_service_.send_queue==0);

    // 5. Rejected transition restores wake word.
    events.clear();
    Application rejected;
    rejected.transition=false;
    rejected.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"wake_on"}));
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    (p / "test.cc").write_text(harness)
    inc = root / "firmware/xiaozhi-esp32/main/protocols"
    subprocess.run(["c++", "-std=c++17", f"-I{inc}", str(p / "test.cc"), "-o", str(p / "test")], check=True)
    subprocess.run([str(p / "test")], check=True)
print("PASS local wake: immediate local ack, immediate mic, async queued open, retained speech, greeting flag, no wake payload, and failure recovery")
