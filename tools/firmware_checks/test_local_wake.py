"""Run the actual Deskbot wake continuation with fake audio, state and protocol."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "firmware/xiaozhi-esp32/main/application.cc").read_text()
start = source.index("void Application::BeginWakeWordInvoke(")
end = source.index("void Application::HandleStateChangedEvent()", start)
functions = source[start:end]
harness = r'''
#include <cassert>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#define CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT 1
// Test the board guard even if a stale config enabled wake data.
#define CONFIG_SEND_WAKE_WORD_DATA 1
#define ESP_LOGI(...) ((void)0)
enum DeviceState { kDeviceStateIdle, kDeviceStateConnecting, kDeviceStateListening };
enum class PowerSaveLevel { PERFORMANCE };
enum ListeningMode { AutoStop };
struct Board {
    static Board& GetInstance() { static Board b; return b; }
    void SetPowerSaveLevel(PowerSaveLevel) {}
};
std::vector<std::string> events;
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
};
struct Application {
    Audio audio_service_;
    Protocol network;
    Protocol* protocol_=&network;
    DeviceState state=kDeviceStateIdle;
    ListeningMode listening_mode_=AutoStop;
    bool play_popup_on_listening_=true;
    bool transition=true;
    Application(){network.audio=&audio_service_;}
    bool SetDeviceState(DeviceState next){if(!transition)return false;state=next;return true;}
    DeviceState GetDeviceState(){return state;}
    ListeningMode GetDefaultListeningMode(){return AutoStop;}
    void SetListeningMode(ListeningMode mode){listening_mode_=mode;state=kDeviceStateListening;}
    void ConfigureWakeWordForListening(){events.push_back("configured");}
    void Schedule(std::function<void()>){assert(false);}
    void BeginWakeWordInvoke(const std::string&);
    void ContinueWakeWordInvoke(const std::string&);
};
''' + functions + r'''
int main(){
    Application app;
    app.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"wake_off","mic_on","connect","start","configured"}));
    assert(app.state==kDeviceStateListening && app.audio_service_.reuse &&
        !app.play_popup_on_listening_ && app.audio_service_.send_queue==2);
    events.clear();
    Application existing;
    existing.network.opened=true;
    existing.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"wake_off","mic_on","start","configured"}));
    events.clear();
    Application failed;
    failed.network.success=false;
    failed.BeginWakeWordInvoke("Nemo");
    assert((events==std::vector<std::string>{"wake_off","mic_on","connect","mic_off"}));
    assert(failed.state==kDeviceStateIdle && !failed.audio_service_.running && failed.audio_service_.send_queue==0);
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
    subprocess.run(["c++", "-std=c++17", str(p / "test.cc"), "-o", str(p / "test")], check=True)
    subprocess.run([str(p / "test")], check=True)
print("PASS local wake: immediate mic, retained speech, start-listening after connect, no wake payload, no popup, and connection failure recovery")
