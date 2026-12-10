#include "deskbot_sound_bank.h"

namespace deskbot {

namespace {

// Exact EMO Non-Verbal Chirp helper (Sine / Triangle / SoftSaw + full ADSR + Comb Filter)
constexpr SyllableDef MakeChirp(
    uint16_t delay_ms, uint16_t dur_ms,
    ChirpWave wave,
    float f0, float fmid, float f1, PitchCurve curve,
    float vib_hz, float vib_semi,
    uint16_t att_ms, uint16_t dec_ms, float sus_lvl, uint16_t rel_ms,
    float gain,
    float fm_ratio = 1.0f, float fm_idx = 0.0f,
    float lpf_hz = 2800.0f, float noise_mix = 0.0f,
    float comb_wet_scale = 0.75f,
    FilterMode fmode = FilterMode::kLowPass, float filter_q = 0.90f) {
    return SyllableDef{
        delay_ms, dur_ms, f0, fmid, f1, curve,
        fm_ratio, fm_idx, fm_idx * 0.65f, vib_hz, vib_semi,
        0.0f, 0.0f, noise_mix, lpf_hz, filter_q, fmode,
        att_ms, rel_ms, gain,
        SynthMode::kEmoChirp, VowelId::kUh, VowelId::kUh,
        0U, 1.22f, 0.0f, 0.0f, 0.0f,
        wave, dec_ms, sus_lvl, comb_wet_scale
    };
}

// Exact EMO Vocal-Tract Voice helper (+20% formant shift, Rosenberg pulse + 3 parallel formants)
constexpr SyllableDef MakeVoice(
    uint16_t delay_ms, uint16_t dur_ms,
    float f0, float fmid, float f1, PitchCurve curve,
    VowelId v0, VowelId v1,
    uint16_t asp_ms, float formant_scale, float sheen, float breath, float tail,
    float vib_hz, float vib_semi,
    float am_hz, float am_depth,
    uint16_t att_ms, uint16_t dec_ms, float sus_lvl, uint16_t rel_ms,
    float gain, float comb_wet_scale = 0.85f) {
    return SyllableDef{
        delay_ms, dur_ms, f0, fmid, f1, curve,
        1.0f, 0.0f, 0.0f, vib_hz, vib_semi,
        am_hz, am_depth, 0.0f, 2400.0f, 1.0f, FilterMode::kLowPass,
        att_ms, rel_ms, gain,
        SynthMode::kVoiceFormant, v0, v1,
        asp_ms, formant_scale, sheen, breath, tail,
        ChirpWave::kSine, dec_ms, sus_lvl, comb_wet_scale
    };
}

// =============================================================================
// 1. EMO WAKEUP VOICE BANK ("Huuuh?", "Wha-aat?", "Ye-aaah?", "Mmm-hmmm?")
//    All extended (240..340 ms + 280 ms velvet comb tail).
// =============================================================================
constexpr SyllableDef kPhraseWakeHuh[] = {
    MakeVoice(0, 245, 390.0f, 465.0f, 625.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kAh, 32U, 1.22f, 0.14f, 0.14f, 0.06f,
              10.0f, 0.16f, 0.0f, 0.0f, 16U, 45U, 0.82f, 95U, 0.90f, 0.85f),
};

constexpr SyllableDef kPhraseWakeWhat[] = {
    MakeVoice(0, 265, 365.0f, 355.0f, 595.0f, PitchCurve::kDip,
              VowelId::kOo, VowelId::kAh, 16U, 1.24f, 0.15f, 0.10f, 0.26f,
              8.0f, 0.14f, 0.0f, 0.0f, 18U, 45U, 0.84f, 90U, 0.92f, 0.85f),
};

constexpr SyllableDef kPhraseWakeYeah[] = {
    MakeVoice(0, 255, 405.0f, 555.0f, 515.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 12U, 1.22f, 0.15f, 0.08f, 0.08f,
              11.0f, 0.18f, 0.0f, 0.0f, 16U, 50U, 0.80f, 98U, 0.90f, 0.85f),
};

constexpr SyllableDef kPhraseWakeMmHmm[] = {
    MakeVoice(0, 120, 360.0f, 395.0f, 415.0f, PitchCurve::kSCurve,
              VowelId::kMm, VowelId::kMm, 0U, 1.20f, 0.10f, 0.06f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 18U, 25U, 0.85f, 35U, 0.80f, 0.70f),
    MakeVoice(14, 210, 415.0f, 485.0f, 605.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kAh, 26U, 1.22f, 0.14f, 0.12f, 0.05f,
              10.0f, 0.16f, 0.0f, 0.0f, 14U, 45U, 0.82f, 90U, 0.92f, 0.85f),
};

// --- Boot Greeting ("Hiii-yaaa!" + EMO happy_chirp Triangle glow) ---
constexpr SyllableDef kPhraseBootGreeting[] = {
    MakeVoice(0, 220, 385.0f, 505.0f, 560.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 26U, 1.22f, 0.14f, 0.10f, 0.04f,
              10.0f, 0.16f, 0.0f, 0.0f, 18U, 45U, 0.82f, 70U, 0.88f, 0.85f),
    MakeChirp(14, 210, ChirpWave::kTriangle,
              750.0f, 1220.0f, 1620.0f, PitchCurve::kExp,
              18.0f, 0.75f, 12U, 45U, 0.65f, 105U, 0.78f,
              1.0f, 0.0f, 3200.0f, 0.0f, 0.80f),
};

// =============================================================================
// 2. 21 EMOTIONS VOICE BANK (Pure EMO Vocal + JSON Non-Verbal Chirps)
// =============================================================================
constexpr SyllableDef kPhraseNeutralSoft[] = {
    MakeVoice(0, 180, 370.0f, 395.0f, 375.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kUh, 0U, 1.20f, 0.08f, 0.10f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 24U, 40U, 0.75f, 75U, 0.45f, 0.60f),
};

// --- kEmoHappy (Vocal "Yaaay!" + JSON happy_chirp Triangle) ---
constexpr SyllableDef kPhraseHappy0[] = {
    MakeVoice(0, 210, 395.0f, 520.0f, 595.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kEh, 10U, 1.24f, 0.15f, 0.08f, 0.05f,
              12.0f, 0.20f, 0.0f, 0.0f, 14U, 40U, 0.82f, 70U, 0.88f, 0.85f),
    MakeChirp(12, 200, ChirpWave::kTriangle,
              750.0f, 1180.0f, 1650.0f, PitchCurve::kExp,
              18.0f, 0.80f, 10U, 40U, 0.60f, 105U, 0.76f,
              1.0f, 0.0f, 3200.0f, 0.0f, 0.80f),
};
constexpr SyllableDef kPhraseHappy1[] = {
    MakeVoice(0, 165, 385.0f, 470.0f, 525.0f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kEe, 12U, 1.22f, 0.14f, 0.08f, 0.0f,
              10.0f, 0.18f, 0.0f, 0.0f, 14U, 30U, 0.85f, 45U, 0.85f, 0.80f),
    MakeVoice(12, 235, 470.0f, 595.0f, 560.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 8U, 1.25f, 0.16f, 0.08f, 0.06f,
              16.0f, 0.24f, 0.0f, 0.0f, 14U, 55U, 0.80f, 95U, 0.90f, 0.90f),
};
constexpr SyllableDef kPhraseHappy2[] = {
    MakeChirp(0, 170, ChirpWave::kTriangle,
              720.0f, 1120.0f, 1580.0f, PitchCurve::kExp,
              18.0f, 0.70f, 10U, 40U, 0.62f, 55U, 0.76f,
              1.0f, 0.0f, 3200.0f, 0.0f, 0.80f),
    MakeVoice(10, 230, 440.0f, 575.0f, 610.0f, PitchCurve::kSCurve,
              VowelId::kEh, VowelId::kAh, 10U, 1.24f, 0.16f, 0.08f, 0.08f,
              16.0f, 0.22f, 0.0f, 0.0f, 14U, 50U, 0.82f, 90U, 0.90f, 0.90f),
};

// --- kEmoLaughing (connected flowing "He-he-heee!" giggle) ---
constexpr SyllableDef kPhraseLaugh0[] = {
    MakeVoice(0, 115, 425.0f, 515.0f, 445.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 18U, 1.22f, 0.14f, 0.14f, 0.0f,
              16.0f, 0.20f, 0.0f, 0.0f, 10U, 25U, 0.82f, 35U, 0.85f, 0.75f),
    MakeVoice(10, 115, 455.0f, 555.0f, 475.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 16U, 1.24f, 0.15f, 0.14f, 0.0f,
              18.0f, 0.22f, 0.0f, 0.0f, 10U, 25U, 0.84f, 35U, 0.88f, 0.80f),
    MakeVoice(10, 120, 485.0f, 595.0f, 510.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 16U, 1.24f, 0.16f, 0.12f, 0.0f,
              20.0f, 0.25f, 0.0f, 0.0f, 10U, 28U, 0.84f, 38U, 0.90f, 0.85f),
    MakeVoice(10, 195, 515.0f, 640.0f, 575.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 14U, 1.25f, 0.18f, 0.10f, 0.06f,
              20.0f, 0.26f, 0.0f, 0.0f, 12U, 45U, 0.78f, 88U, 0.88f, 0.95f),
};
constexpr SyllableDef kPhraseLaugh1[] = {
    MakeVoice(0, 115, 445.0f, 540.0f, 460.0f, PitchCurve::kArch,
              VowelId::kUh, VowelId::kAh, 16U, 1.22f, 0.15f, 0.12f, 0.0f,
              18.0f, 0.22f, 0.0f, 0.0f, 10U, 25U, 0.84f, 35U, 0.86f, 0.75f),
    MakeVoice(10, 115, 480.0f, 580.0f, 495.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 16U, 1.24f, 0.16f, 0.12f, 0.0f,
              20.0f, 0.24f, 0.0f, 0.0f, 10U, 25U, 0.85f, 35U, 0.88f, 0.80f),
    MakeVoice(10, 205, 510.0f, 645.0f, 605.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 14U, 1.25f, 0.18f, 0.10f, 0.05f,
              20.0f, 0.28f, 0.0f, 0.0f, 12U, 50U, 0.80f, 92U, 0.90f, 0.95f),
};

// --- kEmoFunny / kEmoSilly ---
constexpr SyllableDef kPhraseFunny0[] = {
    MakeChirp(0, 165, ChirpWave::kTriangle,
              640.0f, 1240.0f, 780.0f, PitchCurve::kArch,
              20.0f, 0.65f, 10U, 45U, 0.70f, 55U, 0.78f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.80f),
    MakeVoice(12, 225, 445.0f, 575.0f, 490.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 14U, 1.24f, 0.16f, 0.10f, 0.0f,
              20.0f, 0.26f, 0.0f, 0.0f, 12U, 45U, 0.80f, 105U, 0.90f, 0.90f),
};
constexpr SyllableDef kPhraseSilly0[] = {
    MakeVoice(0, 155, 420.0f, 575.0f, 395.0f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kEe, 12U, 1.25f, 0.18f, 0.10f, 0.0f,
              22.0f, 0.30f, 0.0f, 0.0f, 12U, 35U, 0.82f, 55U, 0.86f, 0.85f),
    MakeChirp(10, 210, ChirpWave::kSine,
              620.0f, 880.0f, 1340.0f, PitchCurve::kSCurve,
              14.0f, 0.40f, 12U, 40U, 0.65f, 105U, 0.76f,
              1.0f, 0.0f, 3100.0f, 0.0f, 0.85f),
};

// --- kEmoSad (long flowing JSON sad_whimper Sine + warm vocal "Awwww...") ---
constexpr SyllableDef kPhraseSad0[] = {
    MakeVoice(0, 260, 430.0f, 375.0f, 305.0f, PitchCurve::kExp,
              VowelId::kAh, VowelId::kOh, 14U, 1.18f, 0.08f, 0.20f, 0.0f,
              5.5f, 0.24f, 0.0f, 0.0f, 24U, 65U, 0.72f, 95U, 0.86f, 0.80f),
    MakeChirp(18, 340, ChirpWave::kSine,
              880.0f, 620.0f, 420.0f, PitchCurve::kExp,
              6.0f, 0.50f, 25U, 80U, 0.50f, 130U, 0.72f,
              1.0f, 0.0f, 2200.0f, 0.02f, 0.75f),
};
constexpr SyllableDef kPhraseSad1[] = {
    MakeVoice(0, 360, 420.0f, 355.0f, 285.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kOo, 18U, 1.18f, 0.07f, 0.22f, 0.0f,
              5.0f, 0.24f, 0.0f, 0.0f, 28U, 95U, 0.68f, 135U, 0.86f, 0.80f),
};

// --- kEmoCrying (soft sustained vocal whimpers) ---
constexpr SyllableDef kPhraseCrying0[] = {
    MakeVoice(0, 165, 450.0f, 485.0f, 385.0f, PitchCurve::kArch,
              VowelId::kUh, VowelId::kOh, 14U, 1.20f, 0.09f, 0.22f, 0.0f,
              12.0f, 0.42f, 0.0f, 0.0f, 16U, 40U, 0.78f, 55U, 0.84f, 0.80f),
    MakeVoice(16, 175, 415.0f, 445.0f, 345.0f, PitchCurve::kArch,
              VowelId::kUh, VowelId::kOo, 14U, 1.20f, 0.08f, 0.24f, 0.0f,
              12.0f, 0.45f, 0.0f, 0.0f, 16U, 45U, 0.76f, 60U, 0.82f, 0.80f),
    MakeVoice(18, 255, 365.0f, 330.0f, 275.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kOo, 18U, 1.18f, 0.06f, 0.28f, 0.0f,
              10.0f, 0.38f, 0.0f, 0.0f, 20U, 70U, 0.65f, 110U, 0.78f, 0.85f),
};

// --- kEmoAngry (JSON annoyed_buzz SoftSaw + vocal "Hmph!") ---
constexpr SyllableDef kPhraseAngry0[] = {
    MakeVoice(0, 165, 340.0f, 295.0f, 250.0f, PitchCurve::kLinear,
              VowelId::kUh, VowelId::kMm, 22U, 1.16f, 0.24f, 0.16f, 0.22f,
              22.0f, 0.35f, 0.0f, 0.0f, 10U, 40U, 0.78f, 55U, 0.88f, 0.80f),
    MakeChirp(16, 235, ChirpWave::kSoftSaw,
              480.0f, 390.0f, 310.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 8U, 50U, 0.70f, 105U, 0.76f,
              0.12f, 2.2f, 2200.0f, 0.04f, 0.75f),
};
constexpr SyllableDef kPhraseAngry1[] = {
    MakeVoice(0, 145, 350.0f, 310.0f, 265.0f, PitchCurve::kExp,
              VowelId::kEh, VowelId::kUh, 20U, 1.18f, 0.26f, 0.16f, 0.20f,
              24.0f, 0.38f, 0.0f, 0.0f, 10U, 35U, 0.80f, 45U, 0.86f, 0.80f),
    MakeVoice(14, 235, 325.0f, 280.0f, 240.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kOh, 16U, 1.16f, 0.28f, 0.18f, 0.18f,
              26.0f, 0.40f, 0.0f, 0.0f, 12U, 55U, 0.75f, 105U, 0.88f, 0.85f),
};

// --- kEmoLoving (Lush warm "Mmmm~ Awww~" with 24 Hz purr tremolo) ---
constexpr SyllableDef kPhraseLoving0[] = {
    MakeVoice(0, 195, 365.0f, 435.0f, 405.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 10U, 1.21f, 0.09f, 0.12f, 0.0f,
              6.0f, 0.16f, 24.0f, 0.38f, 22U, 45U, 0.84f, 60U, 0.86f, 0.75f),
    MakeVoice(16, 275, 405.0f, 485.0f, 440.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kOh, 10U, 1.20f, 0.08f, 0.14f, 0.0f,
              6.5f, 0.18f, 25.0f, 0.48f, 24U, 65U, 0.78f, 105U, 0.88f, 0.85f),
};
constexpr SyllableDef kPhraseLoving1[] = {
    MakeVoice(0, 320, 385.0f, 465.0f, 420.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kOo, 12U, 1.20f, 0.09f, 0.15f, 0.0f,
              6.0f, 0.18f, 24.0f, 0.45f, 24U, 80U, 0.76f, 115U, 0.88f, 0.85f),
};

// --- kEmoEmbarrassed ("Uh-oooh...") ---
constexpr SyllableDef kPhraseEmbarrassed0[] = {
    MakeVoice(0, 125, 420.0f, 435.0f, 395.0f, PitchCurve::kArch,
              VowelId::kUh, VowelId::kUh, 12U, 1.21f, 0.12f, 0.16f, 0.0f,
              14.0f, 0.26f, 0.0f, 0.0f, 14U, 30U, 0.80f, 40U, 0.78f, 0.75f),
    MakeVoice(14, 225, 365.0f, 345.0f, 315.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kOo, 10U, 1.20f, 0.10f, 0.20f, 0.0f,
              12.0f, 0.24f, 0.0f, 0.0f, 18U, 60U, 0.72f, 95U, 0.76f, 0.85f),
};

// --- kEmoSurprised ("Whoaaa!" + happy_chirp lift) ---
constexpr SyllableDef kPhraseSurprised0[] = {
    MakeVoice(0, 235, 395.0f, 575.0f, 615.0f, PitchCurve::kExp,
              VowelId::kOo, VowelId::kOh, 18U, 1.24f, 0.15f, 0.10f, 0.10f,
              14.0f, 0.20f, 0.0f, 0.0f, 12U, 50U, 0.84f, 90U, 0.92f, 0.90f),
};
constexpr SyllableDef kPhraseSurprised1[] = {
    MakeVoice(0, 245, 420.0f, 595.0f, 635.0f, PitchCurve::kSCurve,
              VowelId::kOh, VowelId::kAh, 16U, 1.25f, 0.16f, 0.10f, 0.10f,
              16.0f, 0.22f, 0.0f, 0.0f, 12U, 50U, 0.84f, 92U, 0.92f, 0.90f),
};

// --- kEmoShocked ("Whoa-aa!" + dramatic falling sine sweep) ---
constexpr SyllableDef kPhraseShocked0[] = {
    MakeVoice(0, 185, 470.0f, 650.0f, 540.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kAh, 18U, 1.25f, 0.22f, 0.14f, 0.0f,
              22.0f, 0.38f, 0.0f, 0.0f, 10U, 40U, 0.85f, 55U, 0.92f, 0.90f),
    MakeChirp(10, 230, ChirpWave::kTriangle,
              1480.0f, 920.0f, 440.0f, PitchCurve::kExp,
              22.0f, 0.55f, 8U, 60U, 0.55f, 95U, 0.78f,
              1.0f, 0.0f, 2800.0f, 0.04f, 0.95f),
};

// --- kEmoThinking ("Mmmm-hmm..." + JSON curious_bleep Sine S-Curve) ---
constexpr SyllableDef kPhraseThinking0[] = {
    MakeVoice(0, 210, 365.0f, 380.0f, 425.0f, PitchCurve::kDip,
              VowelId::kMm, VowelId::kMm, 20U, 1.20f, 0.12f, 0.14f, 0.0f,
              6.0f, 0.12f, 0.0f, 0.0f, 20U, 50U, 0.78f, 65U, 0.82f, 0.75f),
    MakeChirp(18, 210, ChirpWave::kSine,
              620.0f, 900.0f, 1180.0f, PitchCurve::kSCurve,
              0.0f, 0.0f, 14U, 35U, 0.70f, 85U, 0.70f,
              1.0f, 0.0f, 2800.0f, 0.0f, 0.85f),
};
constexpr SyllableDef kPhraseThinking1[] = {
    MakeVoice(0, 275, 380.0f, 360.0f, 435.0f, PitchCurve::kDip,
              VowelId::kMm, VowelId::kUh, 22U, 1.20f, 0.12f, 0.16f, 0.0f,
              7.0f, 0.14f, 0.0f, 0.0f, 20U, 65U, 0.76f, 95U, 0.84f, 0.80f),
};

// --- kEmoWinking ("Heey!" bright affectionate wink) ---
constexpr SyllableDef kPhraseWinking0[] = {
    MakeVoice(0, 225, 425.0f, 540.0f, 570.0f, PitchCurve::kSCurve,
              VowelId::kEh, VowelId::kEe, 18U, 1.24f, 0.15f, 0.10f, 0.06f,
              12.0f, 0.18f, 0.0f, 0.0f, 14U, 45U, 0.82f, 85U, 0.88f, 0.85f),
};

// --- kEmoCool / kEmoConfident ("Yeaah!") ---
constexpr SyllableDef kPhraseCool0[] = {
    MakeVoice(0, 245, 365.0f, 445.0f, 405.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 10U, 1.20f, 0.16f, 0.10f, 0.05f,
              9.0f, 0.14f, 0.0f, 0.0f, 16U, 55U, 0.80f, 95U, 0.88f, 0.85f),
};
constexpr SyllableDef kPhraseConfident0[] = {
    MakeVoice(0, 210, 390.0f, 485.0f, 520.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 12U, 1.22f, 0.15f, 0.08f, 0.08f,
              11.0f, 0.16f, 0.0f, 0.0f, 14U, 45U, 0.84f, 65U, 0.88f, 0.85f),
    MakeChirp(12, 200, ChirpWave::kTriangle,
              760.0f, 1140.0f, 1480.0f, PitchCurve::kExp,
              14.0f, 0.45f, 10U, 40U, 0.65f, 105U, 0.74f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.85f),
};

// --- kEmoRelaxed ("Ahhhh~") ---
constexpr SyllableDef kPhraseRelaxed0[] = {
    MakeVoice(0, 340, 375.0f, 405.0f, 345.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kOh, 22U, 1.20f, 0.08f, 0.22f, 0.0f,
              4.5f, 0.14f, 0.0f, 0.0f, 32U, 90U, 0.72f, 130U, 0.80f, 0.75f),
};

// --- kEmoDelicious ("Mmm-yummm!") ---
constexpr SyllableDef kPhraseDelicious0[] = {
    MakeVoice(0, 145, 360.0f, 405.0f, 385.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kMm, 0U, 1.20f, 0.10f, 0.08f, 0.0f,
              8.0f, 0.14f, 20.0f, 0.28f, 16U, 30U, 0.82f, 42U, 0.84f, 0.75f),
    MakeVoice(12, 225, 420.0f, 535.0f, 560.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 10U, 1.24f, 0.14f, 0.10f, 0.06f,
              12.0f, 0.18f, 0.0f, 0.0f, 14U, 50U, 0.80f, 88U, 0.88f, 0.85f),
};

// --- kEmoKissy ("Mmm-mwaaah!") ---
constexpr SyllableDef kPhraseKissy0[] = {
    MakeVoice(0, 145, 385.0f, 450.0f, 470.0f, PitchCurve::kSCurve,
              VowelId::kMm, VowelId::kOo, 0U, 1.20f, 0.10f, 0.10f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 16U, 30U, 0.82f, 40U, 0.82f, 0.70f),
    MakeChirp(12, 170, ChirpWave::kSine,
              1120.0f, 1480.0f, 920.0f, PitchCurve::kArch,
              0.0f, 0.0f, 8U, 35U, 0.55f, 95U, 0.80f,
              1.0f, 0.0f, 2400.0f, 0.26f, 0.65f, FilterMode::kBandPass, 1.3f),
};

// --- kEmoSleepy / kSleepSigh (long breathy falling EMO sigh) ---
constexpr SyllableDef kPhraseSleepy0[] = {
    MakeVoice(0, 380, 385.0f, 330.0f, 255.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kOo, 38U, 1.18f, 0.05f, 0.34f, 0.0f,
              3.5f, 0.16f, 0.0f, 0.0f, 40U, 105U, 0.64f, 150U, 0.74f, 0.70f),
};

// --- kEmoConfused (curious rising EMO "Hmmmm?" / "Uh-huh?") ---
constexpr SyllableDef kPhraseConfused0[] = {
    MakeVoice(0, 260, 380.0f, 345.0f, 570.0f, PitchCurve::kDip,
              VowelId::kMm, VowelId::kUh, 18U, 1.22f, 0.14f, 0.12f, 0.06f,
              10.0f, 0.18f, 0.0f, 0.0f, 16U, 55U, 0.82f, 95U, 0.88f, 0.85f),
};
constexpr SyllableDef kPhraseConfused1[] = {
    MakeVoice(0, 125, 395.0f, 360.0f, 415.0f, PitchCurve::kDip,
              VowelId::kUh, VowelId::kUh, 18U, 1.22f, 0.14f, 0.14f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 25U, 0.80f, 38U, 0.80f, 0.75f),
    MakeVoice(14, 215, 425.0f, 505.0f, 610.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kAh, 14U, 1.24f, 0.16f, 0.10f, 0.08f,
              12.0f, 0.20f, 0.0f, 0.0f, 14U, 45U, 0.82f, 90U, 0.88f, 0.85f),
};

// =============================================================================
// 3. PHYSICAL INTERACTION & SYSTEM CUES
// =============================================================================
constexpr SyllableDef kPhrasePetStart[] = {
    MakeVoice(0, 235, 375.0f, 445.0f, 415.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 10U, 1.20f, 0.08f, 0.12f, 0.0f,
              6.0f, 0.14f, 24.0f, 0.34f, 22U, 55U, 0.80f, 88U, 0.86f, 0.75f),
};

constexpr SyllableDef kPhrasePetPurr0[] = {
    MakeVoice(0, 360, 345.0f, 395.0f, 355.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kOh, 8U, 1.19f, 0.08f, 0.16f, 0.0f,
              5.0f, 0.12f, 25.0f, 0.56f, 36U, 85U, 0.78f, 130U, 0.86f, 0.75f),
};
constexpr SyllableDef kPhrasePetPurr1[] = {
    MakeVoice(0, 270, 355.0f, 415.0f, 370.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kMm, 8U, 1.19f, 0.07f, 0.14f, 0.0f,
              5.0f, 0.12f, 26.0f, 0.58f, 32U, 65U, 0.80f, 80U, 0.84f, 0.75f),
    MakeVoice(14, 210, 410.0f, 465.0f, 430.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kOh, 8U, 1.21f, 0.09f, 0.12f, 0.0f,
              8.0f, 0.15f, 24.0f, 0.36f, 18U, 45U, 0.78f, 105U, 0.82f, 0.80f),
};

constexpr SyllableDef kPhrasePokeReact0[] = {
    MakeVoice(0, 220, 445.0f, 575.0f, 515.0f, PitchCurve::kArch,
              VowelId::kEh, VowelId::kEe, 16U, 1.24f, 0.15f, 0.10f, 0.10f,
              16.0f, 0.22f, 0.0f, 0.0f, 10U, 45U, 0.80f, 100U, 0.88f, 0.85f),
};
constexpr SyllableDef kPhrasePokeReact1[] = {
    MakeVoice(0, 115, 455.0f, 545.0f, 470.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 14U, 1.24f, 0.15f, 0.12f, 0.0f,
              16.0f, 0.22f, 0.0f, 0.0f, 10U, 25U, 0.84f, 36U, 0.84f, 0.80f),
    MakeVoice(12, 190, 500.0f, 605.0f, 555.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 14U, 1.25f, 0.16f, 0.10f, 0.06f,
              18.0f, 0.24f, 0.0f, 0.0f, 10U, 38U, 0.80f, 98U, 0.88f, 0.85f),
};

constexpr SyllableDef kPhraseAckYes[] = {
    MakeVoice(0, 110, 390.0f, 430.0f, 445.0f, PitchCurve::kLinear,
              VowelId::kUh, VowelId::kUh, 6U, 1.21f, 0.12f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 12U, 25U, 0.82f, 35U, 0.82f, 0.75f),
    MakeVoice(12, 205, 445.0f, 525.0f, 545.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kAh, 14U, 1.22f, 0.14f, 0.10f, 0.06f,
              10.0f, 0.14f, 0.0f, 0.0f, 12U, 42U, 0.80f, 100U, 0.88f, 0.85f),
};

constexpr SyllableDef kPhraseAckNo[] = {
    MakeVoice(0, 115, 440.0f, 415.0f, 385.0f, PitchCurve::kLinear,
              VowelId::kUh, VowelId::kUh, 8U, 1.20f, 0.15f, 0.10f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 12U, 25U, 0.82f, 35U, 0.84f, 0.75f),
    MakeVoice(16, 210, 385.0f, 335.0f, 295.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kOh, 10U, 1.19f, 0.16f, 0.12f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 12U, 45U, 0.78f, 105U, 0.86f, 0.80f),
};

constexpr SyllableDef kPhraseCurious0[] = {
    MakeChirp(0, 220, ChirpWave::kSine,
              620.0f, 920.0f, 1180.0f, PitchCurve::kSCurve,
              8.0f, 0.25f, 14U, 40U, 0.72f, 85U, 0.72f,
              1.0f, 0.0f, 2900.0f, 0.0f, 0.80f),
    MakeVoice(12, 210, 385.0f, 445.0f, 575.0f, PitchCurve::kExp,
              VowelId::kOo, VowelId::kOh, 14U, 1.22f, 0.14f, 0.10f, 0.05f,
              10.0f, 0.16f, 0.0f, 0.0f, 14U, 40U, 0.80f, 105U, 0.86f, 0.85f),
};

constexpr SyllableDef kPhraseError[] = {
    MakeVoice(0, 130, 380.0f, 350.0f, 325.0f, PitchCurve::kLinear,
              VowelId::kUh, VowelId::kUh, 10U, 1.18f, 0.22f, 0.14f, 0.0f,
              14.0f, 0.22f, 0.0f, 0.0f, 12U, 30U, 0.80f, 40U, 0.84f, 0.75f),
    MakeVoice(18, 220, 335.0f, 295.0f, 250.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kOo, 12U, 1.16f, 0.24f, 0.18f, 0.0f,
              16.0f, 0.26f, 0.0f, 0.0f, 14U, 55U, 0.74f, 95U, 0.86f, 0.80f),
};

constexpr SyllableDef kPhrasePowerUp[] = {
    MakeVoice(0, 145, 360.0f, 430.0f, 470.0f, PitchCurve::kExp,
              VowelId::kMm, VowelId::kAh, 10U, 1.20f, 0.12f, 0.10f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 16U, 30U, 0.82f, 40U, 0.82f, 0.75f),
    MakeChirp(12, 230, ChirpWave::kTriangle,
              640.0f, 1060.0f, 1520.0f, PitchCurve::kExp,
              16.0f, 0.45f, 12U, 45U, 0.70f, 95U, 0.78f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.85f),
};

// =============================================================================
// 4. SCENARIO VOICE & MELODIC EMO CUES (All 28 Scenarios: Long Expressive Phrases 950..1850 ms)
// =============================================================================
constexpr SyllableDef kPhraseHolidayJingle[] = {
    // Festive EMO singing 6-syllable "La-la-laaa, la-la-laaa~" (~1.55 s + 280 ms tail)
    MakeVoice(0, 175, 440.0f, 440.0f, 440.0f, PitchCurve::kLinear,
              VowelId::kAh, VowelId::kAh, 10U, 1.22f, 0.12f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.82f, 55U, 0.84f, 0.80f),
    MakeVoice(22, 175, 440.0f, 440.0f, 440.0f, PitchCurve::kLinear,
              VowelId::kAh, VowelId::kAh, 10U, 1.22f, 0.12f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.82f, 55U, 0.84f, 0.80f),
    MakeVoice(22, 285, 440.0f, 523.2f, 587.3f, PitchCurve::kSCurve,
              VowelId::kAh, VowelId::kEe, 10U, 1.24f, 0.14f, 0.08f, 0.0f,
              10.0f, 0.16f, 0.0f, 0.0f, 16U, 60U, 0.80f, 95U, 0.86f, 0.85f),
    MakeVoice(40, 170, 523.2f, 493.9f, 440.0f, PitchCurve::kLinear,
              VowelId::kEh, VowelId::kAh, 10U, 1.23f, 0.13f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.82f, 55U, 0.84f, 0.80f),
    MakeVoice(22, 180, 493.9f, 523.2f, 587.3f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 10U, 1.24f, 0.14f, 0.08f, 0.0f,
              10.0f, 0.16f, 0.0f, 0.0f, 14U, 40U, 0.82f, 60U, 0.86f, 0.85f),
    MakeChirp(20, 390, ChirpWave::kTriangle,
              880.0f, 1046.5f, 1174.7f, PitchCurve::kSCurve,
              12.0f, 0.22f, 16U, 95U, 0.65f, 175U, 0.78f,
              1.0f, 0.0f, 3100.0f, 0.0f, 0.90f),
};

constexpr SyllableDef kPhraseFireworkPop[] = {
    // Rising sparkle whistle -> delighted "Whoooa-ah! Yay-yaay!" + shimmer chime (~1.30 s)
    MakeChirp(0, 260, ChirpWave::kSine,
              480.0f, 920.0f, 1580.0f, PitchCurve::kExp,
              0.0f, 0.0f, 14U, 55U, 0.75f, 75U, 0.72f,
              1.0f, 0.0f, 2800.0f, 0.24f, 0.75f),
    MakeVoice(20, 320, 420.0f, 605.0f, 520.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kAh, 16U, 1.24f, 0.16f, 0.14f, 0.0f,
              14.0f, 0.20f, 0.0f, 0.0f, 16U, 65U, 0.82f, 110U, 0.90f, 0.90f),
    MakeVoice(35, 250, 460.0f, 590.0f, 620.0f, PitchCurve::kSCurve,
              VowelId::kEe, VowelId::kEh, 12U, 1.24f, 0.16f, 0.08f, 0.0f,
              14.0f, 0.22f, 0.0f, 0.0f, 14U, 55U, 0.80f, 95U, 0.88f, 0.90f),
    MakeChirp(20, 320, ChirpWave::kSine,
              1174.7f, 1318.5f, 1568.0f, PitchCurve::kSCurve,
              10.0f, 0.18f, 14U, 80U, 0.60f, 160U, 0.72f,
              1.0f, 0.0f, 3200.0f, 0.05f, 0.95f),
};

constexpr SyllableDef kPhraseBirthdayTune[] = {
    // Warm EMO singing 6-note "Hap-py birth-day to yooouuu~" (~1.65 s)
    MakeVoice(0, 175, 392.0f, 392.0f, 392.0f, PitchCurve::kLinear,
              VowelId::kUh, VowelId::kAh, 10U, 1.22f, 0.12f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.82f, 50U, 0.82f, 0.75f),
    MakeVoice(20, 185, 440.0f, 440.0f, 440.0f, PitchCurve::kArch,
              VowelId::kEh, VowelId::kEe, 10U, 1.22f, 0.12f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.82f, 55U, 0.84f, 0.75f),
    MakeVoice(22, 235, 392.0f, 493.9f, 523.2f, PitchCurve::kExp,
              VowelId::kAh, VowelId::kEe, 10U, 1.24f, 0.14f, 0.08f, 0.0f,
              10.0f, 0.14f, 0.0f, 0.0f, 14U, 45U, 0.84f, 65U, 0.86f, 0.80f),
    MakeVoice(24, 240, 493.9f, 523.2f, 493.9f, PitchCurve::kArch,
              VowelId::kEh, VowelId::kAh, 10U, 1.24f, 0.14f, 0.08f, 0.0f,
              10.0f, 0.16f, 0.0f, 0.0f, 14U, 50U, 0.82f, 70U, 0.86f, 0.85f),
    MakeVoice(24, 210, 523.2f, 587.3f, 587.3f, PitchCurve::kExp,
              VowelId::kOo, VowelId::kUh, 10U, 1.23f, 0.14f, 0.08f, 0.0f,
              10.0f, 0.16f, 0.0f, 0.0f, 14U, 40U, 0.82f, 65U, 0.86f, 0.85f),
    MakeVoice(22, 420, 587.3f, 659.3f, 523.2f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kAh, 10U, 1.24f, 0.16f, 0.10f, 0.0f,
              12.0f, 0.22f, 0.0f, 0.0f, 18U, 90U, 0.78f, 180U, 0.90f, 0.95f),
};

constexpr SyllableDef kPhraseGrooveBeat[] = {
    // Bouncy 5-syllable EMO groove "Mmm-ba-da, bap-wheeee~" (~1.35 s)
    MakeVoice(0, 175, 340.0f, 365.0f, 330.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kOo, 0U, 1.20f, 0.12f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.80f, 55U, 0.84f, 0.75f),
    MakeChirp(20, 145, ChirpWave::kTriangle,
              480.0f, 360.0f, 290.0f, PitchCurve::kExp,
              0.0f, 0.0f, 10U, 35U, 0.65f, 55U, 0.74f,
              1.0f, 0.0f, 1900.0f, 0.10f, 0.70f),
    MakeVoice(20, 175, 390.0f, 440.0f, 410.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kUh, 8U, 1.22f, 0.13f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.82f, 55U, 0.86f, 0.80f),
    MakeChirp(20, 155, ChirpWave::kTriangle,
              580.0f, 460.0f, 340.0f, PitchCurve::kExp,
              0.0f, 0.0f, 10U, 40U, 0.65f, 60U, 0.76f,
              1.0f, 0.0f, 2100.0f, 0.08f, 0.75f),
    MakeVoice(22, 390, 440.0f, 580.0f, 610.0f, PitchCurve::kSCurve,
              VowelId::kEe, VowelId::kAh, 12U, 1.24f, 0.16f, 0.08f, 0.0f,
              14.0f, 0.22f, 0.0f, 0.0f, 16U, 85U, 0.80f, 165U, 0.88f, 0.90f),
};

constexpr SyllableDef kPhraseSteamSip[] = {
    // Cozy warm steam breath -> slow blissful "Aaaahhh... mmm~" (~1.25 s)
    MakeChirp(0, 340, ChirpWave::kSine,
              780.0f, 920.0f, 700.0f, PitchCurve::kArch,
              0.0f, 0.0f, 55U, 85U, 0.65f, 130U, 0.54f,
              1.0f, 0.0f, 1750.0f, 0.82f, 0.55f, FilterMode::kBandPass, 1.2f),
    MakeVoice(40, 420, 390.0f, 445.0f, 360.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kOh, 24U, 1.20f, 0.08f, 0.20f, 0.0f,
              5.5f, 0.14f, 0.0f, 0.0f, 34U, 95U, 0.78f, 145U, 0.84f, 0.80f),
    MakeVoice(35, 340, 365.0f, 395.0f, 340.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 10U, 1.19f, 0.07f, 0.16f, 0.0f,
              5.0f, 0.14f, 20.0f, 0.24f, 30U, 80U, 0.72f, 150U, 0.78f, 0.80f),
};

constexpr SyllableDef kPhraseYummyMunch[] = {
    // Playful 4-syllable "Nom-nom-nom, mmm-yummyyy~" (~1.30 s)
    MakeVoice(0, 175, 380.0f, 435.0f, 390.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 0U, 1.21f, 0.10f, 0.08f, 0.0f,
              8.0f, 0.14f, 20.0f, 0.24f, 16U, 35U, 0.82f, 55U, 0.84f, 0.70f),
    MakeVoice(24, 175, 405.0f, 465.0f, 415.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 0U, 1.22f, 0.10f, 0.08f, 0.0f,
              8.0f, 0.14f, 20.0f, 0.24f, 16U, 35U, 0.84f, 55U, 0.86f, 0.75f),
    MakeVoice(24, 195, 425.0f, 495.0f, 445.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kOh, 6U, 1.22f, 0.11f, 0.09f, 0.0f,
              8.0f, 0.15f, 22.0f, 0.26f, 16U, 40U, 0.82f, 60U, 0.86f, 0.80f),
    MakeVoice(30, 410, 430.0f, 540.0f, 560.0f, PitchCurve::kSCurve,
              VowelId::kMm, VowelId::kAh, 10U, 1.23f, 0.13f, 0.10f, 0.0f,
              10.0f, 0.18f, 20.0f, 0.28f, 22U, 90U, 0.78f, 165U, 0.88f, 0.85f),
};

constexpr SyllableDef kPhraseOceanWave[] = {
    // Lush ocean wave swell -> serene vocal "Aaaahhh~" -> gentle receding wave (~1.65 s)
    MakeChirp(0, 620, ChirpWave::kSine,
              420.0f, 680.0f, 380.0f, PitchCurve::kArch,
              0.0f, 0.0f, 140U, 150U, 0.65f, 220U, 0.60f,
              1.0f, 0.0f, 1200.0f, 0.88f, 0.60f, FilterMode::kBandPass, 1.1f),
    MakeVoice(30, 380, 380.0f, 415.0f, 350.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kOh, 18U, 1.20f, 0.08f, 0.22f, 0.0f,
              4.5f, 0.12f, 0.0f, 0.0f, 34U, 90U, 0.74f, 140U, 0.78f, 0.80f),
    MakeChirp(35, 480, ChirpWave::kSine,
              520.0f, 410.0f, 340.0f, PitchCurve::kExp,
              0.0f, 0.0f, 95U, 120U, 0.55f, 210U, 0.54f,
              1.0f, 0.0f, 1050.0f, 0.90f, 0.55f, FilterMode::kBandPass, 1.0f),
};

constexpr SyllableDef kPhrasePopcornPop[] = {
    // 3 playful kernel pops + delighted EMO "Ooh-haa-haaa~" (~1.25 s)
    MakeChirp(0, 125, ChirpWave::kTriangle,
              640.0f, 1180.0f, 760.0f, PitchCurve::kArch,
              0.0f, 0.0f, 10U, 30U, 0.55f, 55U, 0.72f,
              1.0f, 0.0f, 2200.0f, 0.30f, 0.70f, FilterMode::kBandPass, 1.3f),
    MakeChirp(45, 130, ChirpWave::kTriangle,
              720.0f, 1320.0f, 840.0f, PitchCurve::kArch,
              0.0f, 0.0f, 10U, 30U, 0.55f, 55U, 0.74f,
              1.0f, 0.0f, 2400.0f, 0.28f, 0.72f, FilterMode::kBandPass, 1.3f),
    MakeChirp(45, 135, ChirpWave::kTriangle,
              680.0f, 1260.0f, 800.0f, PitchCurve::kArch,
              0.0f, 0.0f, 10U, 30U, 0.55f, 55U, 0.74f,
              1.0f, 0.0f, 2300.0f, 0.28f, 0.72f, FilterMode::kBandPass, 1.3f),
    MakeVoice(35, 220, 420.0f, 540.0f, 505.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kAh, 12U, 1.24f, 0.14f, 0.10f, 0.0f,
              12.0f, 0.18f, 0.0f, 0.0f, 14U, 50U, 0.82f, 80U, 0.86f, 0.85f),
    MakeVoice(22, 300, 455.0f, 585.0f, 540.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 12U, 1.25f, 0.16f, 0.10f, 0.0f,
              14.0f, 0.22f, 0.0f, 0.0f, 16U, 65U, 0.80f, 135U, 0.88f, 0.90f),
};

constexpr SyllableDef kPhraseDataScan[] = {
    // Dual EMO melodic scan sweeps + curious thoughtful "Hmm-mm... oh-ooh?" (~1.30 s)
    MakeChirp(0, 220, ChirpWave::kSine,
              640.0f, 880.0f, 1140.0f, PitchCurve::kSCurve,
              0.0f, 0.0f, 16U, 45U, 0.72f, 75U, 0.68f,
              1.0f, 0.0f, 2600.0f, 0.0f, 0.75f),
    MakeVoice(25, 260, 380.0f, 405.0f, 445.0f, PitchCurve::kDip,
              VowelId::kMm, VowelId::kMm, 16U, 1.20f, 0.12f, 0.12f, 0.0f,
              6.0f, 0.12f, 0.0f, 0.0f, 20U, 55U, 0.78f, 85U, 0.82f, 0.80f),
    MakeChirp(30, 230, ChirpWave::kSine,
              1120.0f, 860.0f, 1280.0f, PitchCurve::kDip,
              0.0f, 0.0f, 16U, 45U, 0.70f, 85U, 0.70f,
              1.0f, 0.0f, 2700.0f, 0.0f, 0.80f),
    MakeVoice(28, 320, 395.0f, 440.0f, 555.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kUh, 14U, 1.22f, 0.13f, 0.12f, 0.0f,
              8.0f, 0.14f, 0.0f, 0.0f, 20U, 70U, 0.78f, 135U, 0.84f, 0.85f),
};

constexpr SyllableDef kPhraseRainPlink[] = {
    // 4 gentle pentatonic water-drop plinks + cozy soft vocal "mmm~" (~1.35 s)
    MakeChirp(0, 185, ChirpWave::kSine,
              1174.7f, 1420.0f, 1660.0f, PitchCurve::kExp,
              0.0f, 0.0f, 10U, 45U, 0.55f, 85U, 0.64f,
              1.0f, 0.0f, 2400.0f, 0.04f, 0.85f, FilterMode::kBandPass, 1.3f),
    MakeChirp(60, 195, ChirpWave::kSine,
              987.8f, 1220.0f, 1440.0f, PitchCurve::kExp,
              0.0f, 0.0f, 10U, 50U, 0.55f, 90U, 0.62f,
              1.0f, 0.0f, 2200.0f, 0.04f, 0.85f, FilterMode::kBandPass, 1.3f),
    MakeChirp(65, 195, ChirpWave::kSine,
              1318.5f, 1560.0f, 1820.0f, PitchCurve::kExp,
              0.0f, 0.0f, 10U, 50U, 0.55f, 95U, 0.62f,
              1.0f, 0.0f, 2500.0f, 0.04f, 0.85f, FilterMode::kBandPass, 1.3f),
    MakeChirp(60, 210, ChirpWave::kSine,
              880.0f, 1080.0f, 1280.0f, PitchCurve::kExp,
              0.0f, 0.0f, 10U, 55U, 0.55f, 105U, 0.60f,
              1.0f, 0.0f, 2100.0f, 0.04f, 0.85f, FilterMode::kBandPass, 1.3f),
    MakeVoice(45, 290, 365.0f, 385.0f, 340.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kOh, 14U, 1.19f, 0.07f, 0.18f, 0.0f,
              4.5f, 0.12f, 0.0f, 0.0f, 28U, 65U, 0.72f, 130U, 0.74f, 0.75f),
};

constexpr SyllableDef kPhraseThunderRumble[] = {
    // Deep rolling thunder swell -> startled EMO "Whoa-aaah! Uh-oooh~" (~1.45 s)
    MakeChirp(0, 480, ChirpWave::kSoftSaw,
              340.0f, 285.0f, 245.0f, PitchCurve::kLinear,
              18.0f, 0.35f, 45U, 120U, 0.62f, 180U, 0.74f,
              0.5f, 1.8f, 920.0f, 0.65f, 0.65f),
    MakeVoice(25, 310, 445.0f, 605.0f, 465.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kUh, 16U, 1.24f, 0.18f, 0.14f, 0.0f,
              16.0f, 0.26f, 0.0f, 0.0f, 14U, 65U, 0.80f, 105U, 0.88f, 0.90f),
    MakeVoice(30, 380, 405.0f, 375.0f, 315.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kOo, 16U, 1.21f, 0.14f, 0.18f, 0.0f,
              14.0f, 0.24f, 0.0f, 0.0f, 20U, 85U, 0.74f, 165U, 0.84f, 0.85f),
};

constexpr SyllableDef kPhraseShiverBrrr[] = {
    // Extended quivering two-stage "Brrrrr-brrr... ooooh~" (~1.30 s)
    MakeVoice(0, 460, 365.0f, 340.0f, 305.0f, PitchCurve::kLinear,
              VowelId::kOo, VowelId::kUh, 18U, 1.19f, 0.14f, 0.22f, 0.0f,
              28.0f, 0.60f, 26.0f, 0.42f, 24U, 95U, 0.78f, 130U, 0.86f, 0.80f),
    MakeVoice(40, 480, 345.0f, 320.0f, 275.0f, PitchCurve::kExp,
              VowelId::kOo, VowelId::kOh, 18U, 1.18f, 0.12f, 0.26f, 0.0f,
              26.0f, 0.56f, 24.0f, 0.38f, 28U, 110U, 0.72f, 180U, 0.82f, 0.85f),
};

constexpr SyllableDef kPhraseHotPant[] = {
    // Expressive 3-breath warm sighing "Haaah... haaah... wheeeew~" (~1.30 s)
    MakeVoice(0, 240, 390.0f, 360.0f, 315.0f, PitchCurve::kExp,
              VowelId::kAh, VowelId::kUh, 38U, 1.20f, 0.08f, 0.42f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 22U, 55U, 0.72f, 95U, 0.78f, 0.65f),
    MakeVoice(45, 250, 375.0f, 345.0f, 300.0f, PitchCurve::kExp,
              VowelId::kAh, VowelId::kOh, 40U, 1.19f, 0.07f, 0.44f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 22U, 60U, 0.70f, 100U, 0.76f, 0.65f),
    MakeVoice(45, 420, 365.0f, 395.0f, 290.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kOo, 42U, 1.19f, 0.06f, 0.40f, 0.0f,
              5.0f, 0.14f, 0.0f, 0.0f, 32U, 95U, 0.68f, 175U, 0.74f, 0.70f),
};

constexpr SyllableDef kPhraseBounceBoing[] = {
    // Elastic 3-bounce "Boing! Boing! Wheee-heee~" (~1.30 s)
    MakeChirp(0, 230, ChirpWave::kTriangle,
              440.0f, 860.0f, 660.0f, PitchCurve::kArch,
              18.0f, 0.35f, 12U, 55U, 0.68f, 85U, 0.74f,
              1.0f, 0.0f, 2400.0f, 0.0f, 0.85f),
    MakeChirp(35, 240, ChirpWave::kTriangle,
              520.0f, 980.0f, 740.0f, PitchCurve::kArch,
              18.0f, 0.35f, 12U, 55U, 0.68f, 90U, 0.76f,
              1.0f, 0.0f, 2600.0f, 0.0f, 0.85f),
    MakeVoice(30, 210, 430.0f, 555.0f, 595.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kEh, 10U, 1.24f, 0.15f, 0.08f, 0.0f,
              12.0f, 0.18f, 0.0f, 0.0f, 14U, 45U, 0.80f, 75U, 0.86f, 0.85f),
    MakeVoice(22, 310, 475.0f, 610.0f, 540.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 12U, 1.25f, 0.16f, 0.09f, 0.0f,
              14.0f, 0.22f, 0.0f, 0.0f, 16U, 70U, 0.78f, 145U, 0.86f, 0.90f),
};

constexpr SyllableDef kPhrasePeekabooHide[] = {
    // Tiptoe hiding whisper "Shhhh... mmm-ooooh~" (~1.05 s)
    MakeChirp(0, 320, ChirpWave::kSine,
              1400.0f, 1180.0f, 960.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 45U, 75U, 0.60f, 130U, 0.56f,
              1.0f, 0.0f, 2400.0f, 0.88f, 0.55f, FilterMode::kBandPass, 1.4f),
    MakeVoice(35, 420, 415.0f, 375.0f, 315.0f, PitchCurve::kExp,
              VowelId::kMm, VowelId::kOo, 18U, 1.20f, 0.10f, 0.20f, 0.0f,
              6.0f, 0.14f, 0.0f, 0.0f, 28U, 95U, 0.74f, 165U, 0.78f, 0.75f),
};

constexpr SyllableDef kPhrasePeekabooBoo[] = {
    // Cheerful "Peeek-a-booooo! He-heee~" (~1.30 s)
    MakeVoice(0, 175, 430.0f, 475.0f, 505.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 10U, 1.23f, 0.14f, 0.08f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 35U, 0.84f, 50U, 0.84f, 0.75f),
    MakeVoice(20, 360, 450.0f, 625.0f, 540.0f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kOo, 12U, 1.24f, 0.16f, 0.12f, 0.0f,
              16.0f, 0.24f, 0.0f, 0.0f, 16U, 75U, 0.82f, 120U, 0.92f, 0.90f),
    MakeVoice(32, 180, 480.0f, 570.0f, 505.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 14U, 1.24f, 0.15f, 0.10f, 0.0f,
              16.0f, 0.20f, 0.0f, 0.0f, 14U, 40U, 0.82f, 60U, 0.86f, 0.85f),
    MakeVoice(18, 280, 510.0f, 635.0f, 580.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 14U, 1.25f, 0.16f, 0.10f, 0.0f,
              18.0f, 0.24f, 0.0f, 0.0f, 16U, 65U, 0.78f, 130U, 0.88f, 0.90f),
};

constexpr SyllableDef kPhraseYawnStretch[] = {
    // Long cozy yawn + happy stretch sigh "Oooooh-aaaaaahhh... mmm-ahhh~" (~1.55 s)
    MakeVoice(0, 740, 340.0f, 510.0f, 260.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kAh, 42U, 1.20f, 0.08f, 0.30f, 0.0f,
              5.0f, 0.20f, 0.0f, 0.0f, 65U, 160U, 0.72f, 210U, 0.86f, 0.75f),
    MakeVoice(45, 480, 385.0f, 430.0f, 340.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 16U, 1.20f, 0.08f, 0.18f, 0.0f,
              16.0f, 0.24f, 0.0f, 0.0f, 35U, 110U, 0.74f, 195U, 0.78f, 0.80f),
};

constexpr SyllableDef kPhraseCatMeow[] = {
    // Sweet double kitten "Mee-oooww... prrr-meeoow~" (~1.25 s)
    MakeVoice(0, 440, 415.0f, 630.0f, 435.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 10U, 1.24f, 0.12f, 0.08f, 0.0f,
              7.5f, 0.18f, 0.0f, 0.0f, 28U, 95U, 0.80f, 150U, 0.90f, 0.85f),
    MakeVoice(55, 480, 405.0f, 600.0f, 465.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 10U, 1.23f, 0.11f, 0.10f, 0.0f,
              7.0f, 0.18f, 24.0f, 0.28f, 32U, 105U, 0.78f, 185U, 0.88f, 0.85f),
};

constexpr SyllableDef kPhraseDogBark[] = {
    // Playful puppy 3-bark "Woof! Woof! Arr-woooof~" (~1.15 s)
    MakeVoice(0, 175, 380.0f, 515.0f, 345.0f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kAh, 14U, 1.20f, 0.18f, 0.16f, 0.04f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 40U, 0.82f, 60U, 0.88f, 0.75f),
    MakeVoice(38, 185, 410.0f, 545.0f, 355.0f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kOh, 14U, 1.20f, 0.18f, 0.16f, 0.04f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 45U, 0.80f, 65U, 0.88f, 0.80f),
    MakeVoice(45, 380, 395.0f, 565.0f, 395.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kOo, 16U, 1.21f, 0.16f, 0.14f, 0.0f,
              10.0f, 0.16f, 0.0f, 0.0f, 18U, 85U, 0.76f, 165U, 0.90f, 0.85f),
};

constexpr SyllableDef kPhraseBubbleBlip[] = {
    // 4 bubbly rising water blips + cheerful vocal "ooh-laa~" (~1.25 s)
    MakeChirp(0, 165, ChirpWave::kSine,
              480.0f, 820.0f, 1220.0f, PitchCurve::kExp,
              0.0f, 0.0f, 12U, 40U, 0.65f, 70U, 0.70f,
              1.0f, 0.0f, 2300.0f, 0.02f, 0.80f, FilterMode::kBandPass, 1.2f),
    MakeChirp(40, 175, ChirpWave::kSine,
              580.0f, 960.0f, 1400.0f, PitchCurve::kExp,
              0.0f, 0.0f, 12U, 40U, 0.65f, 75U, 0.72f,
              1.0f, 0.0f, 2500.0f, 0.02f, 0.80f, FilterMode::kBandPass, 1.2f),
    MakeChirp(42, 185, ChirpWave::kSine,
              680.0f, 1120.0f, 1620.0f, PitchCurve::kExp,
              0.0f, 0.0f, 12U, 45U, 0.65f, 80U, 0.74f,
              1.0f, 0.0f, 2700.0f, 0.02f, 0.85f, FilterMode::kBandPass, 1.2f),
    MakeVoice(35, 360, 415.0f, 525.0f, 555.0f, PitchCurve::kSCurve,
              VowelId::kOo, VowelId::kAh, 10U, 1.24f, 0.14f, 0.08f, 0.0f,
              12.0f, 0.18f, 0.0f, 0.0f, 18U, 80U, 0.78f, 155U, 0.84f, 0.85f),
};

constexpr SyllableDef kPhraseArcadeBeep[] = {
    // Cheerful 4-note retro fanfare + delighted EMO "Ye-aaah!" (~1.25 s)
    MakeChirp(0, 145, ChirpWave::kTriangle,
              784.0f, 784.0f, 784.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 10U, 35U, 0.70f, 55U, 0.72f,
              1.0f, 0.0f, 2800.0f, 0.0f, 0.75f),
    MakeChirp(20, 145, ChirpWave::kTriangle,
              987.8f, 987.8f, 987.8f, PitchCurve::kLinear,
              0.0f, 0.0f, 10U, 35U, 0.70f, 55U, 0.74f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.75f),
    MakeChirp(20, 165, ChirpWave::kTriangle,
              1174.7f, 1174.7f, 1174.7f, PitchCurve::kLinear,
              0.0f, 0.0f, 10U, 40U, 0.70f, 65U, 0.76f,
              1.0f, 0.0f, 3200.0f, 0.0f, 0.80f),
    MakeVoice(24, 380, 470.0f, 610.0f, 645.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 10U, 1.24f, 0.16f, 0.08f, 0.0f,
              16.0f, 0.22f, 0.0f, 0.0f, 16U, 85U, 0.80f, 165U, 0.88f, 0.88f),
};

constexpr SyllableDef kPhraseZenChime[] = {
    // Serene 2-harmonic singing bowl chime with long velvet bloom & decay (~1.60 s)
    MakeChirp(0, 620, ChirpWave::kSine,
              784.0f, 784.0f, 784.0f, PitchCurve::kLinear,
              4.0f, 0.08f, 30U, 170U, 0.58f, 280U, 0.72f,
              1.0f, 0.0f, 2400.0f, 0.0f, 0.85f),
    MakeChirp(55, 760, ChirpWave::kSine,
              1174.7f, 1174.7f, 1174.7f, PitchCurve::kLinear,
              3.5f, 0.07f, 35U, 210U, 0.52f, 380U, 0.68f,
              1.0f, 0.0f, 2600.0f, 0.0f, 0.90f),
};

constexpr SyllableDef kPhraseDizzySpin[] = {
    // Spiraling 3-syllable wobbly "Whoa-oooa-oooh-woooah~" (~1.35 s)
    MakeVoice(0, 320, 420.0f, 590.0f, 370.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kOo, 12U, 1.22f, 0.16f, 0.14f, 0.0f,
              14.0f, 0.72f, 0.0f, 0.0f, 18U, 75U, 0.80f, 115U, 0.88f, 0.90f),
    MakeVoice(22, 340, 395.0f, 560.0f, 345.0f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kOh, 12U, 1.21f, 0.16f, 0.14f, 0.0f,
              13.0f, 0.76f, 0.0f, 0.0f, 18U, 80U, 0.78f, 120U, 0.86f, 0.90f),
    MakeVoice(24, 410, 370.0f, 515.0f, 305.0f, PitchCurve::kArch,
              VowelId::kOo, VowelId::kUh, 14U, 1.20f, 0.14f, 0.18f, 0.0f,
              11.0f, 0.78f, 0.0f, 0.0f, 22U, 95U, 0.74f, 185U, 0.84f, 0.90f),
};

// =============================================================================
// 4. MICRO-INTERACTIONS, BLINK & UTILITY CUES (Phase 1)
// =============================================================================
// Ultra-soft EMO blink flutter (5 subtle pitch/duration variants, 38..52 ms)
constexpr SyllableDef kPhraseEyeBlink0[] = {
    MakeChirp(0, 42, ChirpWave::kSine,
              640.0f, 520.0f, 360.0f, PitchCurve::kSCurve,
              0.0f, 0.0f, 4U, 14U, 0.35f, 20U, 0.28f,
              1.0f, 0.0f, 1400.0f, 0.06f, 0.10f),
};
constexpr SyllableDef kPhraseEyeBlink1[] = {
    MakeChirp(0, 46, ChirpWave::kSine,
              720.0f, 560.0f, 390.0f, PitchCurve::kExp,
              0.0f, 0.0f, 4U, 16U, 0.32f, 22U, 0.26f,
              1.0f, 0.0f, 1500.0f, 0.05f, 0.10f),
};
constexpr SyllableDef kPhraseEyeBlink2[] = {
    MakeChirp(0, 38, ChirpWave::kSine,
              580.0f, 480.0f, 340.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 4U, 12U, 0.30f, 18U, 0.24f,
              1.0f, 0.0f, 1300.0f, 0.07f, 0.08f),
};
constexpr SyllableDef kPhraseEyeBlink3[] = {
    MakeChirp(0, 50, ChirpWave::kTriangle,
              690.0f, 590.0f, 410.0f, PitchCurve::kArch,
              0.0f, 0.0f, 5U, 18U, 0.35f, 22U, 0.25f,
              1.0f, 0.0f, 1450.0f, 0.05f, 0.10f),
};
constexpr SyllableDef kPhraseEyeBlink4[] = {
    MakeChirp(0, 44, ChirpWave::kSine,
              610.0f, 510.0f, 375.0f, PitchCurve::kDip,
              0.0f, 0.0f, 4U, 15U, 0.32f, 20U, 0.27f,
              1.0f, 0.0f, 1380.0f, 0.06f, 0.10f),
};

// Playful wink twinkle (3 variants)
constexpr SyllableDef kPhraseEyeWink0[] = {
    MakeChirp(0, 95, ChirpWave::kTriangle,
              760.0f, 1080.0f, 1420.0f, PitchCurve::kExp,
              12.0f, 0.35f, 6U, 28U, 0.55f, 45U, 0.48f,
              1.0f, 0.0f, 2600.0f, 0.0f, 0.45f),
};
constexpr SyllableDef kPhraseEyeWink1[] = {
    MakeChirp(0, 110, ChirpWave::kSine,
              840.0f, 1220.0f, 1560.0f, PitchCurve::kSCurve,
              14.0f, 0.40f, 6U, 30U, 0.58f, 50U, 0.46f,
              1.0f, 0.0f, 2800.0f, 0.0f, 0.50f),
};
constexpr SyllableDef kPhraseEyeWink2[] = {
    MakeVoice(0, 125, 440.0f, 560.0f, 630.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kEh, 8U, 1.24f, 0.14f, 0.08f, 0.06f,
              10.0f, 0.18f, 0.0f, 0.0f, 8U, 28U, 0.72f, 48U, 0.50f, 0.55f),
};

// Soft eye-look glance swoop (3 variants)
constexpr SyllableDef kPhraseEyeLook0[] = {
    MakeChirp(0, 52, ChirpWave::kSine,
              420.0f, 510.0f, 560.0f, PitchCurve::kSCurve,
              0.0f, 0.0f, 6U, 18U, 0.40f, 24U, 0.25f,
              1.0f, 0.0f, 1600.0f, 0.04f, 0.15f),
};
constexpr SyllableDef kPhraseEyeLook1[] = {
    MakeChirp(0, 48, ChirpWave::kSine,
              520.0f, 460.0f, 410.0f, PitchCurve::kSCurve,
              0.0f, 0.0f, 6U, 16U, 0.38f, 22U, 0.24f,
              1.0f, 0.0f, 1500.0f, 0.04f, 0.15f),
};
constexpr SyllableDef kPhraseEyeLook2[] = {
    MakeChirp(0, 56, ChirpWave::kTriangle,
              460.0f, 540.0f, 495.0f, PitchCurve::kArch,
              0.0f, 0.0f, 6U, 18U, 0.40f, 24U, 0.24f,
              1.0f, 0.0f, 1550.0f, 0.05f, 0.15f),
};

constexpr SyllableDef kPhraseSneeze0[] = {
    MakeVoice(0, 145, 420.0f, 510.0f, 610.0f, PitchCurve::kExp,
              VowelId::kAh, VowelId::kEe, 24U, 1.24f, 0.12f, 0.22f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 30U, 0.80f, 40U, 0.72f, 0.65f),
    MakeChirp(18, 165, ChirpWave::kSoftSaw,
              980.0f, 520.0f, 280.0f, PitchCurve::kExp,
              0.0f, 0.0f, 4U, 45U, 0.45f, 90U, 0.85f,
              1.0f, 0.0f, 3400.0f, 0.28f, 0.75f),
};
constexpr SyllableDef kPhraseSneeze1[] = {
    MakeVoice(0, 160, 445.0f, 540.0f, 645.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kEe, 20U, 1.25f, 0.14f, 0.20f, 0.0f,
              0.0f, 0.0f, 0.0f, 0.0f, 14U, 32U, 0.82f, 42U, 0.74f, 0.65f),
    MakeChirp(16, 150, ChirpWave::kSoftSaw,
              1080.0f, 580.0f, 310.0f, PitchCurve::kExp,
              0.0f, 0.0f, 4U, 40U, 0.45f, 80U, 0.82f,
              1.0f, 0.0f, 3500.0f, 0.26f, 0.75f),
};

constexpr SyllableDef kPhraseGiggle0[] = {
    MakeVoice(0, 115, 470.0f, 590.0f, 510.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 10U, 1.25f, 0.16f, 0.08f, 0.0f,
              16.0f, 0.22f, 0.0f, 0.0f, 8U, 25U, 0.78f, 40U, 0.80f, 0.70f),
    MakeVoice(14, 115, 510.0f, 640.0f, 550.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 8U, 1.25f, 0.16f, 0.08f, 0.0f,
              18.0f, 0.24f, 0.0f, 0.0f, 8U, 25U, 0.78f, 42U, 0.84f, 0.75f),
    MakeVoice(14, 155, 540.0f, 680.0f, 570.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 8U, 1.26f, 0.18f, 0.08f, 0.05f,
              18.0f, 0.26f, 0.0f, 0.0f, 10U, 35U, 0.78f, 65U, 0.86f, 0.80f),
};
constexpr SyllableDef kPhraseGiggle1[] = {
    MakeChirp(0, 85, ChirpWave::kTriangle,
              880.0f, 1120.0f, 940.0f, PitchCurve::kArch,
              14.0f, 0.35f, 6U, 20U, 0.65f, 35U, 0.62f,
              1.0f, 0.0f, 2800.0f, 0.0f, 0.60f),
    MakeChirp(16, 90, ChirpWave::kTriangle,
              960.0f, 1240.0f, 1020.0f, PitchCurve::kArch,
              14.0f, 0.35f, 6U, 22U, 0.65f, 38U, 0.65f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.65f),
    MakeVoice(16, 175, 500.0f, 635.0f, 540.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 8U, 1.24f, 0.16f, 0.08f, 0.04f,
              16.0f, 0.22f, 0.0f, 0.0f, 10U, 40U, 0.78f, 70U, 0.82f, 0.80f),
};

constexpr SyllableDef kPhraseSighRelief[] = {
    MakeVoice(0, 420, 440.0f, 385.0f, 295.0f, PitchCurve::kSCurve,
              VowelId::kAh, VowelId::kUh, 48U, 1.20f, 0.08f, 0.34f, 0.0f,
              6.0f, 0.14f, 0.0f, 0.0f, 26U, 110U, 0.68f, 175U, 0.72f, 0.80f),
};

constexpr SyllableDef kPhraseGaspWow[] = {
    MakeVoice(0, 150, 420.0f, 540.0f, 640.0f, PitchCurve::kExp,
              VowelId::kAh, VowelId::kOh, 36U, 1.24f, 0.14f, 0.24f, 0.0f,
              10.0f, 0.15f, 0.0f, 0.0f, 12U, 30U, 0.84f, 40U, 0.82f, 0.70f),
    MakeVoice(18, 280, 460.0f, 610.0f, 520.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kAh, 14U, 1.23f, 0.18f, 0.10f, 0.04f,
              14.0f, 0.24f, 0.0f, 0.0f, 14U, 65U, 0.80f, 110U, 0.88f, 0.85f),
};

constexpr SyllableDef kPhraseIdeaDing[] = {
    MakeChirp(0, 115, ChirpWave::kSine,
              1046.5f, 1046.5f, 1046.5f, PitchCurve::kLinear,
              0.0f, 0.0f, 4U, 30U, 0.65f, 55U, 0.72f,
              2.0f, 0.35f, 3600.0f, 0.0f, 0.65f),
    MakeChirp(16, 360, ChirpWave::kSine,
              1568.0f, 1568.0f, 1568.0f, PitchCurve::kLinear,
              5.5f, 0.08f, 4U, 95U, 0.55f, 180U, 0.82f,
              2.0f, 0.25f, 3800.0f, 0.0f, 0.85f),
};

constexpr SyllableDef kPhraseDrumroll[] = {
    MakeChirp(0, 85, ChirpWave::kTriangle, 240.0f, 220.0f, 200.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 3U, 25U, 0.45f, 35U, 0.62f, 1.0f, 0.0f, 1600.0f, 0.35f, 0.30f),
    MakeChirp(18, 85, ChirpWave::kTriangle, 255.0f, 235.0f, 210.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 3U, 25U, 0.45f, 35U, 0.68f, 1.0f, 0.0f, 1750.0f, 0.35f, 0.30f),
    MakeChirp(18, 95, ChirpWave::kTriangle, 275.0f, 255.0f, 230.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 3U, 28U, 0.50f, 40U, 0.74f, 1.0f, 0.0f, 1900.0f, 0.38f, 0.35f),
    MakeChirp(18, 120, ChirpWave::kTriangle, 310.0f, 360.0f, 420.0f, PitchCurve::kExp,
              0.0f, 0.0f, 4U, 32U, 0.55f, 55U, 0.80f, 1.0f, 0.0f, 2200.0f, 0.32f, 0.45f),
};

constexpr SyllableDef kPhraseTaDa[] = {
    MakeChirp(0, 120, ChirpWave::kTriangle,
              784.0f, 784.0f, 784.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 6U, 30U, 0.70f, 40U, 0.76f,
              1.5f, 0.25f, 3000.0f, 0.0f, 0.65f),
    MakeChirp(14, 380, ChirpWave::kTriangle,
              1046.5f, 1174.7f, 1568.0f, PitchCurve::kExp,
              14.0f, 0.22f, 8U, 95U, 0.72f, 165U, 0.88f,
              1.5f, 0.30f, 3600.0f, 0.0f, 0.85f),
};

constexpr SyllableDef kPhraseFailTrombone[] = {
    MakeChirp(0, 190, ChirpWave::kSoftSaw,
              440.0f, 430.0f, 415.0f, PitchCurve::kLinear,
              6.0f, 0.15f, 12U, 40U, 0.72f, 60U, 0.72f,
              1.0f, 0.0f, 1700.0f, 0.0f, 0.55f),
    MakeChirp(20, 190, ChirpWave::kSoftSaw,
              415.3f, 404.0f, 392.0f, PitchCurve::kLinear,
              6.0f, 0.15f, 12U, 40U, 0.72f, 60U, 0.72f,
              1.0f, 0.0f, 1600.0f, 0.0f, 0.55f),
    MakeChirp(20, 380, ChirpWave::kSoftSaw,
              370.0f, 330.0f, 260.0f, PitchCurve::kSCurve,
              9.0f, 0.45f, 14U, 95U, 0.68f, 145U, 0.76f,
              1.0f, 0.0f, 1400.0f, 0.04f, 0.65f),
};

constexpr SyllableDef kPhraseNotifyChime[] = {
    MakeChirp(0, 145, ChirpWave::kSine,
              880.0f, 880.0f, 880.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 6U, 35U, 0.65f, 65U, 0.70f,
              2.0f, 0.20f, 3200.0f, 0.0f, 0.70f),
    MakeChirp(18, 280, ChirpWave::kSine,
              1318.5f, 1318.5f, 1318.5f, PitchCurve::kLinear,
              4.0f, 0.06f, 6U, 80U, 0.58f, 145U, 0.76f,
              2.0f, 0.18f, 3400.0f, 0.0f, 0.85f),
};

constexpr SyllableDef kPhraseAlarmGentle[] = {
    MakeChirp(0, 180, ChirpWave::kSine,
              659.3f, 659.3f, 659.3f, PitchCurve::kLinear,
              4.5f, 0.08f, 14U, 45U, 0.68f, 70U, 0.70f,
              2.0f, 0.15f, 2800.0f, 0.0f, 0.75f),
    MakeChirp(25, 180, ChirpWave::kSine,
              784.0f, 784.0f, 784.0f, PitchCurve::kLinear,
              4.5f, 0.08f, 14U, 45U, 0.68f, 70U, 0.74f,
              2.0f, 0.15f, 3000.0f, 0.0f, 0.80f),
    MakeChirp(25, 320, ChirpWave::kSine,
              987.8f, 987.8f, 987.8f, PitchCurve::kLinear,
              5.0f, 0.10f, 16U, 85U, 0.62f, 150U, 0.78f,
              2.0f, 0.15f, 3200.0f, 0.0f, 0.85f),
};

constexpr SyllableDef kPhraseWaterRemind[] = {
    MakeChirp(0, 135, ChirpWave::kSine,
              540.0f, 920.0f, 1320.0f, PitchCurve::kExp,
              0.0f, 0.0f, 8U, 35U, 0.60f, 60U, 0.70f,
              1.0f, 0.0f, 2500.0f, 0.02f, 0.75f, FilterMode::kBandPass, 1.25f),
    MakeChirp(28, 145, ChirpWave::kSine,
              680.0f, 1140.0f, 1580.0f, PitchCurve::kExp,
              0.0f, 0.0f, 8U, 40U, 0.62f, 68U, 0.74f,
              1.0f, 0.0f, 2800.0f, 0.02f, 0.80f, FilterMode::kBandPass, 1.25f),
    MakeChirp(26, 260, ChirpWave::kSine,
              1174.7f, 1174.7f, 1174.7f, PitchCurve::kLinear,
              4.0f, 0.07f, 8U, 65U, 0.58f, 125U, 0.76f,
              2.0f, 0.18f, 3200.0f, 0.0f, 0.85f),
};

#define PHRASE_DEF(arr) PhraseDef{arr, static_cast<uint8_t>(sizeof(arr) / sizeof((arr)[0]))}

constexpr PhraseDef kWakeVariants[]      = {PHRASE_DEF(kPhraseWakeHuh), PHRASE_DEF(kPhraseWakeWhat), PHRASE_DEF(kPhraseWakeYeah), PHRASE_DEF(kPhraseWakeMmHmm)};

// Extra Flash fallback variants (Phase 3: bring all 20 expressive emotions to >= 3 variants)
constexpr SyllableDef kPhraseLaugh2[] = {
    MakeVoice(0, 120, 460.0f, 575.0f, 495.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kEh, 12U, 1.24f, 0.16f, 0.10f, 0.0f,
              18.0f, 0.24f, 0.0f, 0.0f, 12U, 28U, 0.80f, 45U, 0.84f, 0.78f),
    MakeVoice(12, 130, 505.0f, 625.0f, 540.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kAh, 10U, 1.25f, 0.17f, 0.10f, 0.0f,
              20.0f, 0.26f, 0.0f, 0.0f, 12U, 32U, 0.80f, 50U, 0.86f, 0.82f),
    MakeChirp(12, 220, ChirpWave::kTriangle,
              860.0f, 1260.0f, 1520.0f, PitchCurve::kExp,
              16.0f, 0.55f, 10U, 48U, 0.62f, 110U, 0.72f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.80f),
};
constexpr SyllableDef kPhraseFunny1[] = {
    MakeVoice(0, 145, 410.0f, 550.0f, 445.0f, PitchCurve::kDip,
              VowelId::kOo, VowelId::kEe, 12U, 1.24f, 0.16f, 0.10f, 0.0f,
              18.0f, 0.24f, 0.0f, 0.0f, 12U, 35U, 0.80f, 55U, 0.84f, 0.80f),
    MakeVoice(14, 210, 470.0f, 610.0f, 520.0f, PitchCurve::kArch,
              VowelId::kEh, VowelId::kAh, 10U, 1.25f, 0.17f, 0.10f, 0.04f,
              20.0f, 0.28f, 0.0f, 0.0f, 12U, 45U, 0.78f, 95U, 0.86f, 0.85f),
};
constexpr SyllableDef kPhraseFunny2[] = {
    MakeChirp(0, 140, ChirpWave::kSine,
              520.0f, 1020.0f, 1380.0f, PitchCurve::kExp,
              16.0f, 0.45f, 8U, 35U, 0.65f, 55U, 0.74f,
              1.0f, 0.0f, 2900.0f, 0.0f, 0.78f),
    MakeVoice(12, 200, 460.0f, 585.0f, 495.0f, PitchCurve::kSCurve,
              VowelId::kEe, VowelId::kAh, 10U, 1.24f, 0.15f, 0.10f, 0.04f,
              18.0f, 0.25f, 0.0f, 0.0f, 12U, 45U, 0.78f, 95U, 0.84f, 0.82f),
};
constexpr SyllableDef kPhraseSad2[] = {
    MakeVoice(0, 180, 405.0f, 380.0f, 330.0f, PitchCurve::kSCurve,
              VowelId::kMm, VowelId::kOh, 16U, 1.19f, 0.08f, 0.18f, 0.0f,
              5.0f, 0.20f, 0.0f, 0.0f, 22U, 45U, 0.74f, 60U, 0.80f, 0.75f),
    MakeVoice(16, 260, 345.0f, 310.0f, 265.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kOo, 18U, 1.18f, 0.06f, 0.24f, 0.0f,
              4.5f, 0.22f, 0.0f, 0.0f, 24U, 70U, 0.68f, 120U, 0.78f, 0.80f),
};
constexpr SyllableDef kPhraseAngry2[] = {
    MakeChirp(0, 165, ChirpWave::kSoftSaw,
              460.0f, 370.0f, 290.0f, PitchCurve::kLinear,
              0.0f, 0.0f, 8U, 40U, 0.68f, 60U, 0.74f,
              1.0f, 0.0f, 2100.0f, 0.04f, 0.70f),
    MakeVoice(14, 215, 330.0f, 285.0f, 245.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kMm, 18U, 1.17f, 0.24f, 0.16f, 0.16f,
              22.0f, 0.34f, 0.0f, 0.0f, 12U, 50U, 0.74f, 95U, 0.84f, 0.78f),
};
constexpr SyllableDef kPhraseCrying1[] = {
    MakeVoice(0, 210, 440.0f, 470.0f, 360.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kOo, 16U, 1.20f, 0.08f, 0.24f, 0.0f,
              11.0f, 0.40f, 0.0f, 0.0f, 18U, 55U, 0.74f, 80U, 0.80f, 0.80f),
    MakeVoice(18, 250, 380.0f, 340.0f, 280.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kOo, 18U, 1.18f, 0.07f, 0.26f, 0.0f,
              10.0f, 0.36f, 0.0f, 0.0f, 20U, 70U, 0.66f, 115U, 0.78f, 0.82f),
};
constexpr SyllableDef kPhraseCrying2[] = {
    MakeVoice(0, 155, 460.0f, 495.0f, 405.0f, PitchCurve::kArch,
              VowelId::kUh, VowelId::kOh, 14U, 1.20f, 0.08f, 0.22f, 0.0f,
              12.0f, 0.42f, 0.0f, 0.0f, 16U, 40U, 0.76f, 58U, 0.80f, 0.78f),
    MakeChirp(18, 280, ChirpWave::kSine,
              760.0f, 540.0f, 360.0f, PitchCurve::kExp,
              7.0f, 0.45f, 20U, 70U, 0.52f, 125U, 0.68f,
              1.0f, 0.0f, 2100.0f, 0.03f, 0.75f),
};
constexpr SyllableDef kPhraseLoving2[] = {
    MakeVoice(0, 220, 395.0f, 475.0f, 435.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 10U, 1.21f, 0.09f, 0.12f, 0.0f,
              6.5f, 0.16f, 24.0f, 0.40f, 22U, 50U, 0.82f, 75U, 0.84f, 0.80f),
    MakeChirp(12, 230, ChirpWave::kSine,
              784.0f, 987.8f, 1174.7f, PitchCurve::kSCurve,
              8.0f, 0.18f, 14U, 55U, 0.60f, 115U, 0.68f,
              1.0f, 0.0f, 2700.0f, 0.0f, 0.82f),
};
constexpr SyllableDef kPhraseEmbarrassed1[] = {
    MakeVoice(0, 140, 405.0f, 430.0f, 385.0f, PitchCurve::kSCurve,
              VowelId::kEh, VowelId::kUh, 14U, 1.21f, 0.11f, 0.16f, 0.0f,
              12.0f, 0.24f, 0.0f, 0.0f, 14U, 32U, 0.78f, 45U, 0.78f, 0.75f),
    MakeVoice(16, 210, 355.0f, 335.0f, 305.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kMm, 12U, 1.20f, 0.10f, 0.18f, 0.0f,
              10.0f, 0.20f, 0.0f, 0.0f, 18U, 55U, 0.72f, 95U, 0.76f, 0.80f),
};
constexpr SyllableDef kPhraseEmbarrassed2[] = {
    MakeVoice(0, 260, 415.0f, 390.0f, 330.0f, PitchCurve::kDip,
              VowelId::kOh, VowelId::kUh, 16U, 1.20f, 0.11f, 0.20f, 0.0f,
              14.0f, 0.26f, 0.0f, 0.0f, 18U, 65U, 0.74f, 105U, 0.78f, 0.80f),
};
constexpr SyllableDef kPhraseSurprised2[] = {
    MakeChirp(0, 145, ChirpWave::kTriangle,
              640.0f, 1080.0f, 1480.0f, PitchCurve::kExp,
              14.0f, 0.35f, 8U, 35U, 0.65f, 55U, 0.74f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.78f),
    MakeVoice(12, 225, 430.0f, 590.0f, 620.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kAh, 14U, 1.24f, 0.15f, 0.10f, 0.08f,
              14.0f, 0.22f, 0.0f, 0.0f, 12U, 48U, 0.82f, 95U, 0.88f, 0.85f),
};
constexpr SyllableDef kPhraseShocked1[] = {
    MakeVoice(0, 220, 490.0f, 670.0f, 560.0f, PitchCurve::kArch,
              VowelId::kAh, VowelId::kOh, 18U, 1.25f, 0.20f, 0.14f, 0.0f,
              22.0f, 0.36f, 0.0f, 0.0f, 10U, 50U, 0.82f, 95U, 0.88f, 0.85f),
};
constexpr SyllableDef kPhraseShocked2[] = {
    MakeChirp(0, 130, ChirpWave::kTriangle,
              720.0f, 1360.0f, 1680.0f, PitchCurve::kExp,
              18.0f, 0.45f, 8U, 30U, 0.68f, 45U, 0.78f,
              1.0f, 0.0f, 3100.0f, 0.0f, 0.80f),
    MakeVoice(10, 220, 455.0f, 610.0f, 510.0f, PitchCurve::kArch,
              VowelId::kOh, VowelId::kUh, 16U, 1.24f, 0.18f, 0.14f, 0.0f,
              20.0f, 0.34f, 0.0f, 0.0f, 12U, 50U, 0.80f, 95U, 0.86f, 0.85f),
};
constexpr SyllableDef kPhraseThinking2[] = {
    MakeVoice(0, 150, 360.0f, 385.0f, 405.0f, PitchCurve::kSCurve,
              VowelId::kMm, VowelId::kMm, 12U, 1.20f, 0.11f, 0.12f, 0.0f,
              6.0f, 0.12f, 0.0f, 0.0f, 18U, 35U, 0.78f, 45U, 0.80f, 0.75f),
    MakeVoice(18, 220, 395.0f, 425.0f, 495.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kEh, 14U, 1.21f, 0.13f, 0.14f, 0.0f,
              8.0f, 0.16f, 0.0f, 0.0f, 16U, 50U, 0.78f, 95U, 0.82f, 0.80f),
};
constexpr SyllableDef kPhraseWinking1[] = {
    MakeChirp(0, 120, ChirpWave::kSine,
              780.0f, 1140.0f, 1460.0f, PitchCurve::kExp,
              12.0f, 0.35f, 8U, 32U, 0.62f, 50U, 0.72f,
              1.0f, 0.0f, 2900.0f, 0.0f, 0.76f),
    MakeVoice(12, 195, 435.0f, 555.0f, 585.0f, PitchCurve::kSCurve,
              VowelId::kEe, VowelId::kEh, 12U, 1.24f, 0.15f, 0.10f, 0.05f,
              12.0f, 0.18f, 0.0f, 0.0f, 12U, 42U, 0.80f, 90U, 0.86f, 0.82f),
};
constexpr SyllableDef kPhraseWinking2[] = {
    MakeVoice(0, 235, 415.0f, 525.0f, 555.0f, PitchCurve::kArch,
              VowelId::kEh, VowelId::kAh, 14U, 1.23f, 0.15f, 0.10f, 0.05f,
              14.0f, 0.20f, 0.0f, 0.0f, 14U, 48U, 0.80f, 95U, 0.86f, 0.82f),
};
constexpr SyllableDef kPhraseCool1[] = {
    MakeVoice(0, 235, 355.0f, 430.0f, 390.0f, PitchCurve::kSCurve,
              VowelId::kEh, VowelId::kOh, 10U, 1.19f, 0.16f, 0.10f, 0.05f,
              8.0f, 0.14f, 0.0f, 0.0f, 16U, 52U, 0.80f, 95U, 0.86f, 0.82f),
    MakeChirp(12, 180, ChirpWave::kTriangle,
              680.0f, 920.0f, 1180.0f, PitchCurve::kExp,
              10.0f, 0.25f, 10U, 40U, 0.62f, 90U, 0.70f,
              1.0f, 0.0f, 2800.0f, 0.0f, 0.80f),
};
constexpr SyllableDef kPhraseCool2[] = {
    MakeVoice(0, 270, 345.0f, 420.0f, 375.0f, PitchCurve::kArch,
              VowelId::kUh, VowelId::kEh, 12U, 1.18f, 0.17f, 0.10f, 0.06f,
              9.0f, 0.15f, 0.0f, 0.0f, 16U, 60U, 0.78f, 105U, 0.86f, 0.84f),
};
constexpr SyllableDef kPhraseRelaxed1[] = {
    MakeVoice(0, 320, 365.0f, 395.0f, 330.0f, PitchCurve::kSCurve,
              VowelId::kOh, VowelId::kAh, 24U, 1.19f, 0.08f, 0.24f, 0.0f,
              4.5f, 0.14f, 0.0f, 0.0f, 30U, 85U, 0.72f, 125U, 0.78f, 0.75f),
};
constexpr SyllableDef kPhraseRelaxed2[] = {
    MakeVoice(0, 180, 360.0f, 390.0f, 370.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 14U, 1.20f, 0.08f, 0.18f, 0.0f,
              4.5f, 0.12f, 0.0f, 0.0f, 24U, 45U, 0.76f, 55U, 0.78f, 0.72f),
    MakeChirp(16, 280, ChirpWave::kSine,
              784.0f, 784.0f, 784.0f, PitchCurve::kLinear,
              4.0f, 0.06f, 14U, 70U, 0.56f, 130U, 0.66f,
              1.0f, 0.0f, 2400.0f, 0.0f, 0.82f),
};
constexpr SyllableDef kPhraseDelicious1[] = {
    MakeVoice(0, 260, 385.0f, 485.0f, 515.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kAh, 8U, 1.22f, 0.12f, 0.10f, 0.04f,
              10.0f, 0.16f, 20.0f, 0.25f, 18U, 60U, 0.80f, 95U, 0.86f, 0.82f),
};
constexpr SyllableDef kPhraseDelicious2[] = {
    MakeVoice(0, 140, 375.0f, 430.0f, 410.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kMm, 0U, 1.20f, 0.10f, 0.08f, 0.0f,
              8.0f, 0.14f, 0.0f, 0.0f, 16U, 30U, 0.80f, 40U, 0.82f, 0.74f),
    MakeChirp(12, 200, ChirpWave::kTriangle,
              740.0f, 1080.0f, 1440.0f, PitchCurve::kExp,
              14.0f, 0.35f, 10U, 45U, 0.64f, 95U, 0.74f,
              1.0f, 0.0f, 2900.0f, 0.0f, 0.80f),
};
constexpr SyllableDef kPhraseKissy1[] = {
    MakeVoice(0, 165, 400.0f, 470.0f, 495.0f, PitchCurve::kExp,
              VowelId::kOo, VowelId::kMm, 8U, 1.21f, 0.11f, 0.10f, 0.0f,
              8.0f, 0.14f, 0.0f, 0.0f, 16U, 35U, 0.80f, 55U, 0.82f, 0.72f),
    MakeChirp(14, 160, ChirpWave::kSine,
              1220.0f, 1580.0f, 980.0f, PitchCurve::kArch,
              0.0f, 0.0f, 8U, 35U, 0.55f, 88U, 0.78f,
              1.0f, 0.0f, 2500.0f, 0.24f, 0.65f, FilterMode::kBandPass, 1.3f),
};
constexpr SyllableDef kPhraseKissy2[] = {
    MakeVoice(0, 230, 410.0f, 505.0f, 465.0f, PitchCurve::kArch,
              VowelId::kMm, VowelId::kOo, 10U, 1.21f, 0.12f, 0.12f, 0.0f,
              9.0f, 0.16f, 22.0f, 0.30f, 18U, 50U, 0.78f, 95U, 0.84f, 0.80f),
};
constexpr SyllableDef kPhraseConfident1[] = {
    MakeVoice(0, 240, 380.0f, 475.0f, 510.0f, PitchCurve::kSCurve,
              VowelId::kEh, VowelId::kAh, 12U, 1.22f, 0.16f, 0.08f, 0.08f,
              11.0f, 0.16f, 0.0f, 0.0f, 14U, 50U, 0.82f, 90U, 0.86f, 0.84f),
};
constexpr SyllableDef kPhraseConfident2[] = {
    MakeChirp(0, 125, ChirpWave::kTriangle,
              659.3f, 880.0f, 1174.7f, PitchCurve::kExp,
              0.0f, 0.0f, 8U, 30U, 0.68f, 45U, 0.74f,
              1.0f, 0.0f, 2900.0f, 0.0f, 0.78f),
    MakeVoice(12, 220, 400.0f, 495.0f, 530.0f, PitchCurve::kExp,
              VowelId::kEe, VowelId::kAh, 10U, 1.22f, 0.15f, 0.08f, 0.06f,
              12.0f, 0.18f, 0.0f, 0.0f, 14U, 48U, 0.82f, 95U, 0.86f, 0.84f),
};
constexpr SyllableDef kPhraseSleepy1[] = {
    MakeVoice(0, 350, 370.0f, 320.0f, 245.0f, PitchCurve::kSCurve,
              VowelId::kAh, VowelId::kOo, 36U, 1.18f, 0.05f, 0.34f, 0.0f,
              3.5f, 0.15f, 0.0f, 0.0f, 38U, 95U, 0.64f, 145U, 0.72f, 0.70f),
};
constexpr SyllableDef kPhraseSleepy2[] = {
    MakeVoice(0, 190, 365.0f, 345.0f, 315.0f, PitchCurve::kSCurve,
              VowelId::kMm, VowelId::kOh, 24U, 1.18f, 0.05f, 0.28f, 0.0f,
              3.5f, 0.12f, 0.0f, 0.0f, 28U, 50U, 0.70f, 65U, 0.72f, 0.68f),
    MakeVoice(18, 250, 325.0f, 295.0f, 245.0f, PitchCurve::kExp,
              VowelId::kOh, VowelId::kOo, 28U, 1.17f, 0.04f, 0.34f, 0.0f,
              3.5f, 0.14f, 0.0f, 0.0f, 30U, 70U, 0.64f, 125U, 0.70f, 0.70f),
};
constexpr SyllableDef kPhraseSilly1[] = {
    MakeVoice(0, 175, 435.0f, 595.0f, 415.0f, PitchCurve::kArch,
              VowelId::kEe, VowelId::kOo, 12U, 1.25f, 0.18f, 0.10f, 0.0f,
              22.0f, 0.30f, 0.0f, 0.0f, 12U, 40U, 0.80f, 75U, 0.84f, 0.82f),
    MakeChirp(12, 185, ChirpWave::kTriangle,
              740.0f, 1280.0f, 920.0f, PitchCurve::kArch,
              18.0f, 0.50f, 10U, 40U, 0.65f, 95U, 0.74f,
              1.0f, 0.0f, 3000.0f, 0.0f, 0.80f),
};
constexpr SyllableDef kPhraseSilly2[] = {
    MakeChirp(0, 145, ChirpWave::kSine,
              540.0f, 1180.0f, 660.0f, PitchCurve::kArch,
              20.0f, 0.55f, 10U, 35U, 0.65f, 55U, 0.74f,
              1.0f, 0.0f, 2900.0f, 0.0f, 0.78f),
    MakeVoice(12, 210, 445.0f, 580.0f, 470.0f, PitchCurve::kDip,
              VowelId::kOo, VowelId::kEe, 12U, 1.25f, 0.17f, 0.10f, 0.04f,
              20.0f, 0.28f, 0.0f, 0.0f, 12U, 45U, 0.80f, 95U, 0.84f, 0.82f),
};
constexpr SyllableDef kPhraseConfused2[] = {
    MakeChirp(0, 155, ChirpWave::kSine,
              580.0f, 760.0f, 1120.0f, PitchCurve::kExp,
              8.0f, 0.20f, 10U, 35U, 0.66f, 55U, 0.70f,
              1.0f, 0.0f, 2800.0f, 0.0f, 0.76f),
    MakeVoice(12, 215, 390.0f, 440.0f, 575.0f, PitchCurve::kExp,
              VowelId::kUh, VowelId::kOh, 16U, 1.22f, 0.14f, 0.12f, 0.06f,
              10.0f, 0.18f, 0.0f, 0.0f, 14U, 48U, 0.80f, 95U, 0.86f, 0.82f),
};

constexpr PhraseDef kHappyVariants[]       = {PHRASE_DEF(kPhraseHappy0), PHRASE_DEF(kPhraseHappy1), PHRASE_DEF(kPhraseHappy2)};
constexpr PhraseDef kLaughVariants[]       = {PHRASE_DEF(kPhraseLaugh0), PHRASE_DEF(kPhraseLaugh1), PHRASE_DEF(kPhraseLaugh2)};
constexpr PhraseDef kFunnyVariants[]       = {PHRASE_DEF(kPhraseFunny0), PHRASE_DEF(kPhraseFunny1), PHRASE_DEF(kPhraseFunny2)};
constexpr PhraseDef kSadVariants[]         = {PHRASE_DEF(kPhraseSad0), PHRASE_DEF(kPhraseSad1), PHRASE_DEF(kPhraseSad2)};
constexpr PhraseDef kAngryVariants[]       = {PHRASE_DEF(kPhraseAngry0), PHRASE_DEF(kPhraseAngry1), PHRASE_DEF(kPhraseAngry2)};
constexpr PhraseDef kCryingVariants[]      = {PHRASE_DEF(kPhraseCrying0), PHRASE_DEF(kPhraseCrying1), PHRASE_DEF(kPhraseCrying2)};
constexpr PhraseDef kLovingVariants[]      = {PHRASE_DEF(kPhraseLoving0), PHRASE_DEF(kPhraseLoving1), PHRASE_DEF(kPhraseLoving2)};
constexpr PhraseDef kEmbarrassedVariants[] = {PHRASE_DEF(kPhraseEmbarrassed0), PHRASE_DEF(kPhraseEmbarrassed1), PHRASE_DEF(kPhraseEmbarrassed2)};
constexpr PhraseDef kSurprisedVariants[]   = {PHRASE_DEF(kPhraseSurprised0), PHRASE_DEF(kPhraseSurprised1), PHRASE_DEF(kPhraseSurprised2)};
constexpr PhraseDef kShockedVariants[]     = {PHRASE_DEF(kPhraseShocked0), PHRASE_DEF(kPhraseShocked1), PHRASE_DEF(kPhraseShocked2)};
constexpr PhraseDef kThinkingVariants[]    = {PHRASE_DEF(kPhraseThinking0), PHRASE_DEF(kPhraseThinking1), PHRASE_DEF(kPhraseThinking2)};
constexpr PhraseDef kWinkingVariants[]     = {PHRASE_DEF(kPhraseWinking0), PHRASE_DEF(kPhraseWinking1), PHRASE_DEF(kPhraseWinking2)};
constexpr PhraseDef kCoolVariants[]        = {PHRASE_DEF(kPhraseCool0), PHRASE_DEF(kPhraseCool1), PHRASE_DEF(kPhraseCool2)};
constexpr PhraseDef kRelaxedVariants[]     = {PHRASE_DEF(kPhraseRelaxed0), PHRASE_DEF(kPhraseRelaxed1), PHRASE_DEF(kPhraseRelaxed2)};
constexpr PhraseDef kDeliciousVariants[]   = {PHRASE_DEF(kPhraseDelicious0), PHRASE_DEF(kPhraseDelicious1), PHRASE_DEF(kPhraseDelicious2)};
constexpr PhraseDef kKissyVariants[]       = {PHRASE_DEF(kPhraseKissy0), PHRASE_DEF(kPhraseKissy1), PHRASE_DEF(kPhraseKissy2)};
constexpr PhraseDef kConfidentVariants[]   = {PHRASE_DEF(kPhraseConfident0), PHRASE_DEF(kPhraseConfident1), PHRASE_DEF(kPhraseConfident2)};
constexpr PhraseDef kSleepyVariants[]      = {PHRASE_DEF(kPhraseSleepy0), PHRASE_DEF(kPhraseSleepy1), PHRASE_DEF(kPhraseSleepy2)};
constexpr PhraseDef kSillyVariants[]       = {PHRASE_DEF(kPhraseSilly0), PHRASE_DEF(kPhraseSilly1), PHRASE_DEF(kPhraseSilly2)};
constexpr PhraseDef kConfusedVariants[]    = {PHRASE_DEF(kPhraseConfused0), PHRASE_DEF(kPhraseConfused1), PHRASE_DEF(kPhraseConfused2)};
constexpr PhraseDef kPurrVariants[]      = {PHRASE_DEF(kPhrasePetPurr0), PHRASE_DEF(kPhrasePetPurr1)};
constexpr PhraseDef kPokeVariants[]      = {PHRASE_DEF(kPhrasePokeReact0), PHRASE_DEF(kPhrasePokeReact1)};
constexpr PhraseDef kEyeBlinkVariants[]  = {PHRASE_DEF(kPhraseEyeBlink0), PHRASE_DEF(kPhraseEyeBlink1), PHRASE_DEF(kPhraseEyeBlink2), PHRASE_DEF(kPhraseEyeBlink3), PHRASE_DEF(kPhraseEyeBlink4)};
constexpr PhraseDef kEyeWinkVariants[]   = {PHRASE_DEF(kPhraseEyeWink0), PHRASE_DEF(kPhraseEyeWink1), PHRASE_DEF(kPhraseEyeWink2)};
constexpr PhraseDef kEyeLookVariants[]   = {PHRASE_DEF(kPhraseEyeLook0), PHRASE_DEF(kPhraseEyeLook1), PHRASE_DEF(kPhraseEyeLook2)};
constexpr PhraseDef kSneezeVariants[]    = {PHRASE_DEF(kPhraseSneeze0), PHRASE_DEF(kPhraseSneeze1)};
constexpr PhraseDef kGiggleVariants[]    = {PHRASE_DEF(kPhraseGiggle0), PHRASE_DEF(kPhraseGiggle1)};

struct CueBankEntry {
    const PhraseDef* variants;
    uint8_t          count;
    PhraseDef        single;
};

#define BANK_SINGLE(arr) CueBankEntry{nullptr, 1U, PHRASE_DEF(arr)}
#define BANK_MULTI(vars) CueBankEntry{vars, static_cast<uint8_t>(sizeof(vars) / sizeof((vars)[0])), PhraseDef{nullptr, 0U}}

CueBankEntry LookupCueBank(SoundCueId cue) {
    switch (cue) {
        case SoundCueId::kEmoNeutral:     return BANK_SINGLE(kPhraseNeutralSoft);
        case SoundCueId::kEmoHappy:       return BANK_MULTI(kHappyVariants);
        case SoundCueId::kEmoLaughing:    return BANK_MULTI(kLaughVariants);
        case SoundCueId::kEmoFunny:       return BANK_MULTI(kFunnyVariants);
        case SoundCueId::kEmoSad:         return BANK_MULTI(kSadVariants);
        case SoundCueId::kEmoAngry:       return BANK_MULTI(kAngryVariants);
        case SoundCueId::kEmoCrying:      return BANK_MULTI(kCryingVariants);
        case SoundCueId::kEmoLoving:      return BANK_MULTI(kLovingVariants);
        case SoundCueId::kEmoEmbarrassed: return BANK_MULTI(kEmbarrassedVariants);
        case SoundCueId::kEmoSurprised:   return BANK_MULTI(kSurprisedVariants);
        case SoundCueId::kEmoShocked:     return BANK_MULTI(kShockedVariants);
        case SoundCueId::kEmoThinking:    return BANK_MULTI(kThinkingVariants);
        case SoundCueId::kEmoWinking:     return BANK_MULTI(kWinkingVariants);
        case SoundCueId::kEmoCool:        return BANK_MULTI(kCoolVariants);
        case SoundCueId::kEmoRelaxed:     return BANK_MULTI(kRelaxedVariants);
        case SoundCueId::kEmoDelicious:   return BANK_MULTI(kDeliciousVariants);
        case SoundCueId::kEmoKissy:       return BANK_MULTI(kKissyVariants);
        case SoundCueId::kEmoConfident:   return BANK_MULTI(kConfidentVariants);
        case SoundCueId::kEmoSleepy:      return BANK_MULTI(kSleepyVariants);
        case SoundCueId::kEmoSilly:       return BANK_MULTI(kSillyVariants);
        case SoundCueId::kEmoConfused:    return BANK_MULTI(kConfusedVariants);

        case SoundCueId::kBootGreeting:   return BANK_SINGLE(kPhraseBootGreeting);
        case SoundCueId::kWakeAck:        return BANK_MULTI(kWakeVariants);
        case SoundCueId::kPetStart:       return BANK_SINGLE(kPhrasePetStart);
        case SoundCueId::kPetPurr:        return BANK_MULTI(kPurrVariants);
        case SoundCueId::kPokeReact:      return BANK_MULTI(kPokeVariants);
        case SoundCueId::kAckYes:         return BANK_SINGLE(kPhraseAckYes);
        case SoundCueId::kAckNo:          return BANK_SINGLE(kPhraseAckNo);
        case SoundCueId::kCurious:        return BANK_SINGLE(kPhraseCurious0);
        case SoundCueId::kError:          return BANK_SINGLE(kPhraseError);
        case SoundCueId::kPowerUp:        return BANK_SINGLE(kPhrasePowerUp);
        case SoundCueId::kSleepSigh:      return BANK_SINGLE(kPhraseSleepy0);

        case SoundCueId::kHolidayJingle:  return BANK_SINGLE(kPhraseHolidayJingle);
        case SoundCueId::kFireworkPop:    return BANK_SINGLE(kPhraseFireworkPop);
        case SoundCueId::kBirthdayTune:   return BANK_SINGLE(kPhraseBirthdayTune);
        case SoundCueId::kGrooveBeat:     return BANK_SINGLE(kPhraseGrooveBeat);
        case SoundCueId::kSteamSip:       return BANK_SINGLE(kPhraseSteamSip);
        case SoundCueId::kYummyMunch:     return BANK_SINGLE(kPhraseYummyMunch);
        case SoundCueId::kOceanWave:      return BANK_SINGLE(kPhraseOceanWave);
        case SoundCueId::kPopcornPop:     return BANK_SINGLE(kPhrasePopcornPop);
        case SoundCueId::kDataScan:       return BANK_SINGLE(kPhraseDataScan);
        case SoundCueId::kRainPlink:      return BANK_SINGLE(kPhraseRainPlink);
        case SoundCueId::kThunderRumble:  return BANK_SINGLE(kPhraseThunderRumble);
        case SoundCueId::kShiverBrrr:     return BANK_SINGLE(kPhraseShiverBrrr);
        case SoundCueId::kHotPant:        return BANK_SINGLE(kPhraseHotPant);
        case SoundCueId::kBounceBoing:    return BANK_SINGLE(kPhraseBounceBoing);
        case SoundCueId::kPeekabooHide:   return BANK_SINGLE(kPhrasePeekabooHide);
        case SoundCueId::kPeekabooBoo:    return BANK_SINGLE(kPhrasePeekabooBoo);
        case SoundCueId::kYawnStretch:    return BANK_SINGLE(kPhraseYawnStretch);
        case SoundCueId::kCatMeow:        return BANK_SINGLE(kPhraseCatMeow);
        case SoundCueId::kDogBark:        return BANK_SINGLE(kPhraseDogBark);
        case SoundCueId::kBubbleBlip:     return BANK_SINGLE(kPhraseBubbleBlip);
        case SoundCueId::kArcadeBeep:     return BANK_SINGLE(kPhraseArcadeBeep);
        case SoundCueId::kZenChime:       return BANK_SINGLE(kPhraseZenChime);
        case SoundCueId::kDizzySpin:      return BANK_SINGLE(kPhraseDizzySpin);

        case SoundCueId::kEyeBlink:       return BANK_MULTI(kEyeBlinkVariants);
        case SoundCueId::kEyeWink:        return BANK_MULTI(kEyeWinkVariants);
        case SoundCueId::kEyeLook:        return BANK_MULTI(kEyeLookVariants);
        case SoundCueId::kSneeze:         return BANK_MULTI(kSneezeVariants);
        case SoundCueId::kGiggle:         return BANK_MULTI(kGiggleVariants);
        case SoundCueId::kSighRelief:     return BANK_SINGLE(kPhraseSighRelief);
        case SoundCueId::kGaspWow:        return BANK_SINGLE(kPhraseGaspWow);
        case SoundCueId::kIdeaDing:       return BANK_SINGLE(kPhraseIdeaDing);
        case SoundCueId::kDrumroll:       return BANK_SINGLE(kPhraseDrumroll);
        case SoundCueId::kTaDa:           return BANK_SINGLE(kPhraseTaDa);
        case SoundCueId::kFailTrombone:   return BANK_SINGLE(kPhraseFailTrombone);
        case SoundCueId::kNotifyChime:    return BANK_SINGLE(kPhraseNotifyChime);
        case SoundCueId::kAlarmGentle:    return BANK_SINGLE(kPhraseAlarmGentle);
        case SoundCueId::kWaterRemind:    return BANK_SINGLE(kPhraseWaterRemind);

        case SoundCueId::kNone:
        case SoundCueId::kCount:
        default:                          return CueBankEntry{nullptr, 0U, PhraseDef{nullptr, 0U}};
    }
}

} // namespace

uint8_t GetPhraseVariantCount(SoundCueId cue) {
    return LookupCueBank(cue).count;
}

PhraseDef SelectPhraseVariant(SoundCueId cue, uint32_t variant_seed) {
    const CueBankEntry e = LookupCueBank(cue);
    if (e.count == 0U) {
        return PhraseDef{nullptr, 0U};
    }
    if (e.variants != nullptr) {
        return e.variants[variant_seed % e.count];
    }
    return e.single;
}

} // namespace deskbot
