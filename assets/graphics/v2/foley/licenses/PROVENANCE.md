# Nemo Foley & Audio Library — Provenance & Licensing

## Policy (P5-A)
- All Foley effects, character synth accents, and ambience beds cataloged in [catalog.json](../catalog.json) are **original Nemo creations** (`original_nemo_foley`, `original_nemo_synth`) or explicitly audited **CC0** recordings (`cc0_verified`).
- **Zero ripped audio:** No samples, voice lines, chimes, or effects from LivingAI EMO, commercial robots, games, films, or copyrighted music tracks may be imported.
- **No paid API calls or unapproved music downloads** are used in P5-A.
- **Master vs Runtime separation:** Authoring masters target lossless WAV PCM `48 kHz / 24-bit` (`5–30 ms` edge fades, preview mix peak `≤ -1.0 dBFS`). Runtime exports target `24 kHz mono` `.ogg` Opus / `.wav` PCM compatible with `DeskbotSdAudioStreamer` (`sfx_ch_` + `bgm_ch_`).
- **Current P5-A status:** All `78` clips are `status: "planned"` metadata specifications. Actual WAV authoring, auditioning, and SHA256 locking occur in **P5-B–E** after the P5-A Art & Mapping Gate is approved.

## Verification Record Template (for P5-B onward)
| Clip ID | Origin | License | Author/Source | Master SHA256 | Reviewed By |
| --- | --- | --- | --- | --- | --- |
| *(populated as clips transition from `planned` → `authored` → `approved`)* | — | — | — | — | — |
