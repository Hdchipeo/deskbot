#pragma once

#include "deskbot_audio_types.h"

namespace deskbot {

// Selects a deterministic or rotated phrase variant for a given SoundCueId.
// Returns a valid PhraseDef (never null syllables for cues > kNone).
PhraseDef SelectPhraseVariant(SoundCueId cue, uint32_t variant_seed);

// Returns the number of curated phrase variants available for a cue.
uint8_t GetPhraseVariantCount(SoundCueId cue);

} // namespace deskbot
