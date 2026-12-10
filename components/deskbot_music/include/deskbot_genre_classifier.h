#pragma once

#include "deskbot_music_types.h"

namespace deskbot {

struct GenreInput {
    float           bpm = 0.0f;
    TimeSignature   meter = TimeSignature::kUnknown;
    float           meter_conf = 0.0f;
    BeatSubdivision subdivision = BeatSubdivision::kUnknown;
    float           swing_ratio = 0.50f;
    float           four_on_floor = 0.0f;
    float           backbeat = 0.0f;
    float           bass = 0.0f;
    float           centroid_hz = 600.0f;
    float           hi_mid = 0.0f;
    float           flatness = 0.3f;
    float           energy = 0.0f;
    float           onset = 0.0f;
};

struct GenreOutput {
    MusicVibe vibe = MusicVibe::kNone;
    float     conf = 0.0f;
};

// Rule-based multi-feature genre scorer with hysteresis (>=16s hold + >=4s confirmation + >=0.15 margin).
class GenreClassifier {
public:
    GenreClassifier() = default;

    void Reset();
    GenreOutput Update(const GenreInput& in, bool external_music_active, float dt_s);

private:
    MusicVibe current_ = MusicVibe::kNone;
    MusicVibe cand_ = MusicVibe::kNone;
    float     hold_s_ = 0.0f;
    float     cand_s_ = 0.0f;
    bool      refined_initial_ = false;
};

} // namespace deskbot
