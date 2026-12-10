#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DeskbotMotionHandle DeskbotMotionHandle;

typedef struct {
    float    pan_deg;
    float    tilt_deg;
    float    pan_target_deg;
    float    tilt_target_deg;
    float    pan_vel_dps;
    float    tilt_vel_dps;
    uint16_t pan_pulse_us;
    uint16_t tilt_pulse_us;
    uint8_t  pan_attached;
    uint8_t  tilt_attached;
    float    est_current_ma;
} DeskbotMotionStateC;

DeskbotMotionHandle* deskbot_motion_create(void);
void deskbot_motion_destroy(DeskbotMotionHandle* h);
void deskbot_motion_play_emotion(DeskbotMotionHandle* h, const char* emotion_name);
void deskbot_motion_play_gesture(DeskbotMotionHandle* h, uint8_t gesture_id);
void deskbot_motion_set_state(DeskbotMotionHandle* h, uint8_t device_state_id);
void deskbot_motion_set_target(DeskbotMotionHandle* h, float pan_deg, float tilt_deg, float duration_ms);
void deskbot_motion_tick(DeskbotMotionHandle* h, uint32_t dt_ms, DeskbotMotionStateC* out_state);

#ifdef __cplusplus
}
#endif
