#include "deskbot_scenario_codec.h"

#include <algorithm>
#include <cstring>

namespace deskbot {

namespace {

inline void WriteU8(uint8_t* buf, size_t& pos, uint8_t v) {
    buf[pos++] = v;
}

inline void WriteI8(uint8_t* buf, size_t& pos, int8_t v) {
    buf[pos++] = static_cast<uint8_t>(v);
}

inline void WriteU16(uint8_t* buf, size_t& pos, uint16_t v) {
    buf[pos++] = static_cast<uint8_t>(v & 0xFFU);
    buf[pos++] = static_cast<uint8_t>((v >> 8) & 0xFFU);
}

inline void WriteU32(uint8_t* buf, size_t& pos, uint32_t v) {
    buf[pos++] = static_cast<uint8_t>(v & 0xFFU);
    buf[pos++] = static_cast<uint8_t>((v >> 8) & 0xFFU);
    buf[pos++] = static_cast<uint8_t>((v >> 16) & 0xFFU);
    buf[pos++] = static_cast<uint8_t>((v >> 24) & 0xFFU);
}

inline void WriteF32(uint8_t* buf, size_t& pos, float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    WriteU32(buf, pos, bits);
}

inline void WriteFixedStr(uint8_t* buf, size_t& pos, const char* s, size_t fixed_len) {
    std::memset(buf + pos, 0, fixed_len);
    if (s != nullptr) {
        const size_t n = std::min(fixed_len - 1, std::strlen(s));
        std::memcpy(buf + pos, s, n);
    }
    pos += fixed_len;
}

inline bool ReadU8(const uint8_t* buf, size_t len, size_t& pos, uint8_t& out) {
    if (pos + 1 > len) return false;
    out = buf[pos++];
    return true;
}

inline bool ReadI8(const uint8_t* buf, size_t len, size_t& pos, int8_t& out) {
    if (pos + 1 > len) return false;
    out = static_cast<int8_t>(buf[pos++]);
    return true;
}

inline bool ReadU16(const uint8_t* buf, size_t len, size_t& pos, uint16_t& out) {
    if (pos + 2 > len) return false;
    out = static_cast<uint16_t>(buf[pos]) |
          (static_cast<uint16_t>(buf[pos + 1]) << 8);
    pos += 2;
    return true;
}

inline bool ReadU32(const uint8_t* buf, size_t len, size_t& pos, uint32_t& out) {
    if (pos + 4 > len) return false;
    out = static_cast<uint32_t>(buf[pos]) |
          (static_cast<uint32_t>(buf[pos + 1]) << 8) |
          (static_cast<uint32_t>(buf[pos + 2]) << 16) |
          (static_cast<uint32_t>(buf[pos + 3]) << 24);
    pos += 4;
    return true;
}

inline bool ReadF32(const uint8_t* buf, size_t len, size_t& pos, float& out) {
    uint32_t bits = 0;
    if (!ReadU32(buf, len, pos, bits)) return false;
    std::memcpy(&out, &bits, sizeof(out));
    return true;
}

inline bool ReadFixedStr(const uint8_t* buf, size_t len, size_t& pos, char* dst, size_t fixed_len) {
    if (pos + fixed_len > len) return false;
    std::memcpy(dst, buf + pos, fixed_len);
    dst[fixed_len - 1] = '\0';
    pos += fixed_len;
    return true;
}

} // namespace

size_t EncodeBinaryScenarioWithVersion(const ScenarioDef& def,
                                       uint8_t* out_buf,
                                       size_t max_len,
                                       uint16_t version) {
    if (out_buf == nullptr ||
        (version != kDbsVersionV1 && version != kDbsVersionV2 && version != kDbsVersion)) {
        return 0U;
    }
    const uint8_t ek_cnt = std::min<uint8_t>(def.eye_key_count, kMaxEyeKeyframes);
    const uint8_t mk_cnt = std::min<uint8_t>(def.motion_key_count, kMaxMotionKeyframes);
    const uint8_t pr_cnt = std::min<uint8_t>(def.prop_count, kMaxPropTracks);
    const uint8_t em_cnt = std::min<uint8_t>(def.emitter_count, kMaxEmitters);
    const uint8_t ak_cnt = (version >= kDbsVersionV2)
                               ? std::min<uint8_t>(def.audio_key_count, kMaxAudioKeyframes)
                               : 0U;
    const bool has_media = (version >= kDbsVersionV2) && (def.media_asset[0] != '\0');
    const bool has_v3_ext = (version >= kDbsVersion) &&
                            (def.family[0] != '\0' ||
                             def.bg_media_asset[0] != '\0' ||
                             def.context_mode != ScenarioContextMode::kFull ||
                             def.bg_media_opacity != 255U);
    const uint16_t eff_version = (version == kDbsVersion && !has_v3_ext) ? kDbsVersionV2 : version;
    const uint8_t flags_v2 = static_cast<uint8_t>((has_media ? kDbsV2FlagHasMedia : 0U) |
                                                  (has_v3_ext ? kDbsV3FlagHasExt : 0U));

    size_t payload_bytes =
        78U +
        static_cast<size_t>(ek_cnt) * 20U +
        static_cast<size_t>(mk_cnt) * 16U +
        static_cast<size_t>(pr_cnt) * 48U +
        static_cast<size_t>(em_cnt) * 28U;
    if (eff_version >= kDbsVersionV2) {
        payload_bytes += 36U + static_cast<size_t>(ak_cnt) * 40U +
                         (has_media ? 36U : 0U) +
                         (has_v3_ext ? 68U : 0U);
    }

    if (kDbsHeaderBytes + payload_bytes > max_len) {
        return 0U;
    }

    size_t pos = kDbsHeaderBytes;
    WriteU8(out_buf, pos, static_cast<uint8_t>(def.id));
    WriteFixedStr(out_buf, pos, def.name, 32U);
    WriteU8(out_buf, pos, static_cast<uint8_t>(def.category));
    WriteU32(out_buf, pos, def.duration_ms);
    WriteU8(out_buf, pos, def.loop ? 1U : 0U);
    WriteU8(out_buf, pos, def.priority);
    WriteU8(out_buf, pos, def.idle_weight);
    WriteU8(out_buf, pos, def.show_weather_badge ? 1U : 0U);
    WriteFixedStr(out_buf, pos, def.badge_text, 32U);
    WriteU8(out_buf, pos, ek_cnt);
    WriteU8(out_buf, pos, mk_cnt);
    WriteU8(out_buf, pos, pr_cnt);
    WriteU8(out_buf, pos, em_cnt);

    for (uint8_t i = 0; i < ek_cnt; ++i) {
        const auto& ek = def.eye_keys[i];
        WriteU32(out_buf, pos, ek.t_ms);
        WriteU8(out_buf, pos, static_cast<uint8_t>(ek.emotion));
        WriteU8(out_buf, pos, ek.override_gaze ? 1U : 0U);
        WriteI8(out_buf, pos, ek.follow_prop_idx);
        WriteU8(out_buf, pos, ek.use_mouth_override ? 1U : 0U);
        WriteU8(out_buf, pos, static_cast<uint8_t>(ek.mouth_override));
        WriteU8(out_buf, pos, 0U);
        WriteU8(out_buf, pos, 0U);
        WriteU8(out_buf, pos, 0U);
        WriteF32(out_buf, pos, ek.gaze_x);
        WriteF32(out_buf, pos, ek.gaze_y);
    }

    for (uint8_t i = 0; i < mk_cnt; ++i) {
        const auto& mk = def.motion_keys[i];
        WriteU32(out_buf, pos, mk.t_ms);
        WriteF32(out_buf, pos, mk.pan_deg);
        WriteF32(out_buf, pos, mk.tilt_deg);
        WriteU16(out_buf, pos, mk.duration_ms);
        WriteU8(out_buf, pos, static_cast<uint8_t>(mk.ease));
        WriteU8(out_buf, pos, 0U);
    }

    for (uint8_t i = 0; i < pr_cnt; ++i) {
        const auto& pr = def.props[i];
        WriteU8(out_buf, pos, static_cast<uint8_t>(pr.icon));
        WriteU8(out_buf, pos, pr.foreground ? 1U : 0U);
        WriteU8(out_buf, pos, static_cast<uint8_t>(pr.path));
        WriteU8(out_buf, pos, 0U);
        WriteU32(out_buf, pos, pr.color_hex);
        WriteU32(out_buf, pos, pr.accent_hex);
        WriteF32(out_buf, pos, pr.cx);
        WriteF32(out_buf, pos, pr.cy);
        WriteF32(out_buf, pos, pr.amp_x);
        WriteF32(out_buf, pos, pr.amp_y);
        WriteF32(out_buf, pos, pr.freq_hz);
        WriteF32(out_buf, pos, pr.phase);
        WriteF32(out_buf, pos, pr.scale);
        WriteU32(out_buf, pos, pr.start_ms);
        WriteU32(out_buf, pos, pr.end_ms);
    }

    for (uint8_t i = 0; i < em_cnt; ++i) {
        const auto& em = def.emitters[i];
        WriteU8(out_buf, pos, static_cast<uint8_t>(em.type));
        WriteU8(out_buf, pos, em.count);
        WriteI8(out_buf, pos, em.attach_prop_idx);
        WriteU8(out_buf, pos, 0U);
        WriteU32(out_buf, pos, em.color_hex);
        WriteU32(out_buf, pos, em.accent_hex);
        WriteF32(out_buf, pos, em.origin_x);
        WriteF32(out_buf, pos, em.origin_y);
        WriteF32(out_buf, pos, em.spread_x);
        WriteF32(out_buf, pos, em.speed_y);
    }

    if (eff_version >= kDbsVersionV2) {
        WriteFixedStr(out_buf, pos, def.tags, 32U);
        WriteU8(out_buf, pos, ak_cnt);
        WriteU8(out_buf, pos, flags_v2);
        WriteU16(out_buf, pos, 0U);
        for (uint8_t i = 0; i < ak_cnt; ++i) {
            const auto& ak = def.audio_keys[i];
            WriteU32(out_buf, pos, ak.t_ms);
            WriteU8(out_buf, pos, static_cast<uint8_t>(ak.cue));
            WriteU8(out_buf, pos, ak.volume_pct);
            WriteI8(out_buf, pos, ak.pitch_semitones);
            WriteU8(out_buf, pos, 0U);
            WriteFixedStr(out_buf, pos, ak.asset, 32U);
        }
        if (has_media) {
            WriteFixedStr(out_buf, pos, def.media_asset, 32U);
            WriteU8(out_buf, pos, std::min<uint8_t>(def.media_placement, 2U));
            WriteU8(out_buf, pos, 0U);
            WriteU8(out_buf, pos, 0U);
            WriteU8(out_buf, pos, 0U);
        }
        if (has_v3_ext) {
            WriteFixedStr(out_buf, pos, def.family, 24U);
            WriteFixedStr(out_buf, pos, def.bg_media_asset, 40U);
            WriteU8(out_buf, pos, static_cast<uint8_t>(def.context_mode));
            WriteU8(out_buf, pos, def.bg_media_opacity);
            WriteU16(out_buf, pos, 0U);
        }
    }

    const uint32_t crc = ComputeScenarioCrc32(out_buf + kDbsHeaderBytes, payload_bytes);
    size_t hpos = 0U;
    WriteU32(out_buf, hpos, kDbsMagic);
    WriteU16(out_buf, hpos, eff_version);
    WriteU16(out_buf, hpos, 0U);
    WriteU32(out_buf, hpos, static_cast<uint32_t>(payload_bytes));
    WriteU32(out_buf, hpos, crc);

    return pos;
}

size_t EncodeBinaryScenario(const ScenarioDef& def, uint8_t* out_buf, size_t max_len) {
    return EncodeBinaryScenarioWithVersion(def, out_buf, max_len, kDbsVersion);
}

size_t EncodeBinaryScenarioV1(const ScenarioDef& def, uint8_t* out_buf, size_t max_len) {
    return EncodeBinaryScenarioWithVersion(def, out_buf, max_len, kDbsVersionV1);
}

bool DecodeBinaryScenario(const uint8_t* data, size_t len, ScenarioDef& out_def) {
    if (data == nullptr || len < kDbsHeaderBytes + 78U || len > kDbsMaxPacketSize) {
        return false;
    }

    size_t pos = 0U;
    uint32_t magic = 0U;
    uint16_t version = 0U;
    uint16_t flags = 0U;
    uint32_t payload_len = 0U;
    uint32_t crc = 0U;
    if (!ReadU32(data, len, pos, magic) ||
        !ReadU16(data, len, pos, version) ||
        !ReadU16(data, len, pos, flags) ||
        !ReadU32(data, len, pos, payload_len) ||
        !ReadU32(data, len, pos, crc)) {
        return false;
    }
    (void)flags;

    if (magic != kDbsMagic ||
        (version != kDbsVersionV1 && version != kDbsVersionV2 && version != kDbsVersion)) {
        return false;
    }
    if (payload_len < 78U || kDbsHeaderBytes + static_cast<size_t>(payload_len) > len) {
        return false;
    }
    const uint32_t actual_crc = ComputeScenarioCrc32(data + kDbsHeaderBytes, payload_len);
    if (actual_crc != crc) {
        return false;
    }

    const size_t end_pos = kDbsHeaderBytes + static_cast<size_t>(payload_len);
    ScenarioDef tmp{};

    uint8_t id_u8 = 0, cat_u8 = 0, loop_u8 = 0, badge_u8 = 0;
    uint8_t ek_cnt = 0, mk_cnt = 0, pr_cnt = 0, em_cnt = 0;
    if (!ReadU8(data, end_pos, pos, id_u8) ||
        !ReadFixedStr(data, end_pos, pos, tmp.name, 32U) ||
        !ReadU8(data, end_pos, pos, cat_u8) ||
        !ReadU32(data, end_pos, pos, tmp.duration_ms) ||
        !ReadU8(data, end_pos, pos, loop_u8) ||
        !ReadU8(data, end_pos, pos, tmp.priority) ||
        !ReadU8(data, end_pos, pos, tmp.idle_weight) ||
        !ReadU8(data, end_pos, pos, badge_u8) ||
        !ReadFixedStr(data, end_pos, pos, tmp.badge_text, 32U) ||
        !ReadU8(data, end_pos, pos, ek_cnt) ||
        !ReadU8(data, end_pos, pos, mk_cnt) ||
        !ReadU8(data, end_pos, pos, pr_cnt) ||
        !ReadU8(data, end_pos, pos, em_cnt)) {
        return false;
    }

    if (ek_cnt > kMaxEyeKeyframes || mk_cnt > kMaxMotionKeyframes ||
        pr_cnt > kMaxPropTracks || em_cnt > kMaxEmitters) {
        return false;
    }

    const size_t base_end =
        kDbsHeaderBytes + 78U +
        static_cast<size_t>(ek_cnt) * 20U +
        static_cast<size_t>(mk_cnt) * 16U +
        static_cast<size_t>(pr_cnt) * 48U +
        static_cast<size_t>(em_cnt) * 28U;
    if (version == kDbsVersionV1) {
        if (base_end != end_pos) {
            return false;
        }
    } else {
        if (base_end + 36U > end_pos) {
            return false;
        }
    }

    tmp.id = (id_u8 < static_cast<uint8_t>(ScenarioId::kCount) || id_u8 == static_cast<uint8_t>(kCustomScenarioId))
                 ? static_cast<ScenarioId>(id_u8)
                 : kCustomScenarioId;
    tmp.category = (cat_u8 <= static_cast<uint8_t>(ScenarioCategory::kUtility))
                       ? static_cast<ScenarioCategory>(cat_u8)
                       : ScenarioCategory::kIdlePlay;
    tmp.loop = (loop_u8 != 0U);
    tmp.show_weather_badge = (badge_u8 != 0U);
    tmp.eye_key_count = ek_cnt;
    tmp.motion_key_count = mk_cnt;
    tmp.prop_count = pr_cnt;
    tmp.emitter_count = em_cnt;

    for (uint8_t i = 0; i < ek_cnt; ++i) {
        uint8_t emo_u8 = 0, og_u8 = 0, um_u8 = 0, m_u8 = 0, r0 = 0, r1 = 0, r2 = 0;
        auto& ek = tmp.eye_keys[i];
        if (!ReadU32(data, end_pos, pos, ek.t_ms) ||
            !ReadU8(data, end_pos, pos, emo_u8) ||
            !ReadU8(data, end_pos, pos, og_u8) ||
            !ReadI8(data, end_pos, pos, ek.follow_prop_idx) ||
            !ReadU8(data, end_pos, pos, um_u8) ||
            !ReadU8(data, end_pos, pos, m_u8) ||
            !ReadU8(data, end_pos, pos, r0) ||
            !ReadU8(data, end_pos, pos, r1) ||
            !ReadU8(data, end_pos, pos, r2) ||
            !ReadF32(data, end_pos, pos, ek.gaze_x) ||
            !ReadF32(data, end_pos, pos, ek.gaze_y)) {
            return false;
        }
        ek.emotion = (emo_u8 < static_cast<uint8_t>(EmotionId::kCount))
                         ? static_cast<EmotionId>(emo_u8)
                         : EmotionId::kNeutral;
        ek.override_gaze = (og_u8 != 0U);
        ek.use_mouth_override = (um_u8 != 0U);
        ek.mouth_override = (m_u8 <= static_cast<uint8_t>(KawaiiMouthType::kSadFrown))
                                ? static_cast<KawaiiMouthType>(m_u8)
                                : KawaiiMouthType::kNone;
    }

    for (uint8_t i = 0; i < mk_cnt; ++i) {
        uint8_t ease_u8 = 0, res_u8 = 0;
        auto& mk = tmp.motion_keys[i];
        if (!ReadU32(data, end_pos, pos, mk.t_ms) ||
            !ReadF32(data, end_pos, pos, mk.pan_deg) ||
            !ReadF32(data, end_pos, pos, mk.tilt_deg) ||
            !ReadU16(data, end_pos, pos, mk.duration_ms) ||
            !ReadU8(data, end_pos, pos, ease_u8) ||
            !ReadU8(data, end_pos, pos, res_u8)) {
            return false;
        }
        mk.ease = (ease_u8 <= static_cast<uint8_t>(EaseType::kLinearClamped))
                      ? static_cast<EaseType>(ease_u8)
                      : EaseType::kMinJerk;
    }

    for (uint8_t i = 0; i < pr_cnt; ++i) {
        uint8_t icon_u8 = 0, fg_u8 = 0, path_u8 = 0, res_u8 = 0;
        auto& pr = tmp.props[i];
        if (!ReadU8(data, end_pos, pos, icon_u8) ||
            !ReadU8(data, end_pos, pos, fg_u8) ||
            !ReadU8(data, end_pos, pos, path_u8) ||
            !ReadU8(data, end_pos, pos, res_u8) ||
            !ReadU32(data, end_pos, pos, pr.color_hex) ||
            !ReadU32(data, end_pos, pos, pr.accent_hex) ||
            !ReadF32(data, end_pos, pos, pr.cx) ||
            !ReadF32(data, end_pos, pos, pr.cy) ||
            !ReadF32(data, end_pos, pos, pr.amp_x) ||
            !ReadF32(data, end_pos, pos, pr.amp_y) ||
            !ReadF32(data, end_pos, pos, pr.freq_hz) ||
            !ReadF32(data, end_pos, pos, pr.phase) ||
            !ReadF32(data, end_pos, pos, pr.scale) ||
            !ReadU32(data, end_pos, pos, pr.start_ms) ||
            !ReadU32(data, end_pos, pos, pr.end_ms)) {
            return false;
        }
        pr.icon = (icon_u8 < static_cast<uint8_t>(IconType::kCount))
                      ? static_cast<IconType>(icon_u8)
                      : IconType::kNone;
        pr.foreground = (fg_u8 != 0U);
        pr.path = (path_u8 <= static_cast<uint8_t>(PropPathType::kBeatSway))
                      ? static_cast<PropPathType>(path_u8)
                      : PropPathType::kStatic;
    }

    for (uint8_t i = 0; i < em_cnt; ++i) {
        uint8_t type_u8 = 0, res_u8 = 0;
        auto& em = tmp.emitters[i];
        if (!ReadU8(data, end_pos, pos, type_u8) ||
            !ReadU8(data, end_pos, pos, em.count) ||
            !ReadI8(data, end_pos, pos, em.attach_prop_idx) ||
            !ReadU8(data, end_pos, pos, res_u8) ||
            !ReadU32(data, end_pos, pos, em.color_hex) ||
            !ReadU32(data, end_pos, pos, em.accent_hex) ||
            !ReadF32(data, end_pos, pos, em.origin_x) ||
            !ReadF32(data, end_pos, pos, em.origin_y) ||
            !ReadF32(data, end_pos, pos, em.spread_x) ||
            !ReadF32(data, end_pos, pos, em.speed_y)) {
            return false;
        }
        em.type = (type_u8 <= static_cast<uint8_t>(ParticleType::kZzzFloat))
                      ? static_cast<ParticleType>(type_u8)
                      : ParticleType::kNone;
    }

    if (version >= kDbsVersionV2) {
        uint8_t ak_cnt = 0, flags_v2 = 0;
        uint16_t res_v2 = 0;
        if (!ReadFixedStr(data, end_pos, pos, tmp.tags, 32U) ||
            !ReadU8(data, end_pos, pos, ak_cnt) ||
            !ReadU8(data, end_pos, pos, flags_v2) ||
            !ReadU16(data, end_pos, pos, res_v2)) {
            return false;
        }
        (void)res_v2;
        if (ak_cnt > kMaxAudioKeyframes) {
            return false;
        }
        const bool has_media = (flags_v2 & kDbsV2FlagHasMedia) != 0U;
        const bool has_v3_ext = (version >= kDbsVersion) && ((flags_v2 & kDbsV3FlagHasExt) != 0U);
        const size_t expected_v2_end =
            pos + static_cast<size_t>(ak_cnt) * 40U + (has_media ? 36U : 0U) + (has_v3_ext ? 68U : 0U);
        if (expected_v2_end != end_pos) {
            return false;
        }
        tmp.audio_key_count = ak_cnt;
        for (uint8_t i = 0; i < ak_cnt; ++i) {
            uint8_t cue_u8 = 0, vol_u8 = 0, res_ak = 0;
            int8_t pitch_i8 = 0;
            auto& ak = tmp.audio_keys[i];
            if (!ReadU32(data, end_pos, pos, ak.t_ms) ||
                !ReadU8(data, end_pos, pos, cue_u8) ||
                !ReadU8(data, end_pos, pos, vol_u8) ||
                !ReadI8(data, end_pos, pos, pitch_i8) ||
                !ReadU8(data, end_pos, pos, res_ak) ||
                !ReadFixedStr(data, end_pos, pos, ak.asset, 32U)) {
                return false;
            }
            (void)res_ak;
            ak.cue = (cue_u8 < static_cast<uint8_t>(SoundCueId::kCount))
                         ? static_cast<SoundCueId>(cue_u8)
                         : SoundCueId::kNone;
            ak.volume_pct = std::min<uint8_t>(vol_u8, 100U);
            ak.pitch_semitones = std::clamp<int8_t>(pitch_i8, -24, 24);
        }
        if (has_media) {
            uint8_t pl_u8 = 0, mr0 = 0, mr1 = 0, mr2 = 0;
            if (!ReadFixedStr(data, end_pos, pos, tmp.media_asset, 32U) ||
                !ReadU8(data, end_pos, pos, pl_u8) ||
                !ReadU8(data, end_pos, pos, mr0) ||
                !ReadU8(data, end_pos, pos, mr1) ||
                !ReadU8(data, end_pos, pos, mr2)) {
                return false;
            }
            (void)mr0;
            (void)mr1;
            (void)mr2;
            tmp.media_placement = std::min<uint8_t>(pl_u8, 2U);
        }
        if (has_v3_ext) {
            uint8_t ctx_u8 = 0, bg_opa = 255U;
            uint16_t r_ext = 0U;
            if (!ReadFixedStr(data, end_pos, pos, tmp.family, 24U) ||
                !ReadFixedStr(data, end_pos, pos, tmp.bg_media_asset, 40U) ||
                !ReadU8(data, end_pos, pos, ctx_u8) ||
                !ReadU8(data, end_pos, pos, bg_opa) ||
                !ReadU16(data, end_pos, pos, r_ext)) {
                return false;
            }
            (void)r_ext;
            tmp.context_mode = (ctx_u8 <= static_cast<uint8_t>(ScenarioContextMode::kListenQuiet))
                                   ? static_cast<ScenarioContextMode>(ctx_u8)
                                   : ScenarioContextMode::kFull;
            tmp.bg_media_opacity = bg_opa;
        }
    }

    if (tmp.family[0] == '\0') {
        ExtractScenarioFamily(tmp.name, tmp.family, sizeof(tmp.family));
    }
    out_def = tmp;
    return true;
}

} // namespace deskbot
