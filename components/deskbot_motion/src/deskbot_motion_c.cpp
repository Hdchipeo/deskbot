#include "deskbot_motion_c.h"
#include "deskbot_motion.h"

namespace {

class NullHal : public deskbot::IServoHal {
public:
    void SetPulseUs(deskbot::ServoAxis, uint16_t) override {}
    void Detach(deskbot::ServoAxis) override {}
};

} // namespace

struct DeskbotMotionHandle {
    NullHal hal;
    deskbot::MotionEngine engine;
};

extern "C" {

DeskbotMotionHandle* deskbot_motion_create(void) {
    auto* h = new DeskbotMotionHandle();
    h->engine.Init(&h->hal);
    return h;
}

void deskbot_motion_destroy(DeskbotMotionHandle* h) {
    delete h;
}

void deskbot_motion_play_emotion(DeskbotMotionHandle* h, const char* emotion_name) {
    if (h != nullptr) {
        h->engine.PlayEmotion(deskbot::EmotionFromName(emotion_name));
    }
}

void deskbot_motion_play_gesture(DeskbotMotionHandle* h, uint8_t gesture_id) {
    if (h != nullptr && gesture_id < static_cast<uint8_t>(deskbot::GestureId::kCount)) {
        h->engine.PlayGesture(static_cast<deskbot::GestureId>(gesture_id));
    }
}

void deskbot_motion_set_state(DeskbotMotionHandle* h, uint8_t device_state_id) {
    if (h != nullptr && device_state_id <= static_cast<uint8_t>(deskbot::DeviceUiState::kError)) {
        h->engine.SetDeviceState(static_cast<deskbot::DeviceUiState>(device_state_id));
    }
}

void deskbot_motion_set_target(DeskbotMotionHandle* h, float pan_deg, float tilt_deg, float duration_ms) {
    if (h != nullptr) {
        h->engine.SetTargetPose(pan_deg, tilt_deg, duration_ms);
    }
}

void deskbot_motion_tick(DeskbotMotionHandle* h, uint32_t dt_ms, DeskbotMotionStateC* out_state) {
    if (h == nullptr) {
        return;
    }
    h->engine.Tick(dt_ms);
    if (out_state != nullptr) {
        const auto& t = h->engine.GetTelemetry();
        out_state->pan_deg        = t.pan_deg;
        out_state->tilt_deg       = t.tilt_deg;
        out_state->pan_target_deg = t.pan_target_deg;
        out_state->tilt_target_deg= t.tilt_target_deg;
        out_state->pan_vel_dps    = t.pan_vel_dps;
        out_state->tilt_vel_dps   = t.tilt_vel_dps;
        out_state->pan_pulse_us   = t.pan_pulse_us;
        out_state->tilt_pulse_us  = t.tilt_pulse_us;
        out_state->pan_attached   = t.pan_attached ? 1U : 0U;
        out_state->tilt_attached  = t.tilt_attached ? 1U : 0U;
        out_state->est_current_ma = h->engine.GetEstimatedCurrentMa();
    }
}

} // extern "C"
