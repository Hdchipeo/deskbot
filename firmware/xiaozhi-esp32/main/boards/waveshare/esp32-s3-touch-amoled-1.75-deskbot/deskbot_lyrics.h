#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <new>
#include <string>
#include <string_view>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

namespace deskbot_fw {
// Store the entire revision in one allocation. Offsets refer to NUL-terminated
// UTF-8 lines, with optional enhanced LRC word anchors retained in the text.
struct Lyrics {
    static constexpr size_t MaxBytes = 32768;
    struct Cue { uint32_t ms; uint16_t offset; };
    Cue cues[300]{};
#ifdef ESP_PLATFORM
    char* text = nullptr;
    size_t capacity = 0;
#else
    char text[MaxBytes+1]{};
#endif
    int count = 0;

    static bool Stamp(std::string_view& s, char opener, uint32_t& out) {
        if (s.empty() || s.front() != opener) return false;
        const auto end = s.find(opener == '[' ? ']' : '>');
        if (end == s.npos || end < 5 || end > 10) return false;
        auto t = s.substr(1, end-1);
        const auto colon = t.find(':');
        if (colon < 1 || colon > 3 || t.size() < colon+3) return false;
        unsigned minute = 0, second = 0, fraction = 0, scale = 100;
        for (size_t i=0; i<t.size(); ++i) {
            if (i == colon) continue;
            if (i == colon+3) {
                if (t[i] != '.' || i+1 == t.size()) return false;
                continue;
            }
            if (t[i] < '0' || t[i] > '9') return false;
            const unsigned digit = t[i]-'0';
            if (i < colon) minute = minute*10+digit;
            else if (i < colon+3) second = second*10+digit;
            else {
                if (!scale) return false;
                fraction += digit*scale;
                scale /= 10;
            }
        }
        if (second >= 60) return false;
        out = (60*minute + second)*1000 + fraction;
        s.remove_prefix(end+1);
        return true;
    }

    bool Parse(std::string_view input, uint32_t duration) {
#ifdef ESP_PLATFORM
        if (!text || input.size() > capacity) return false;
#endif
        if (input.size() > MaxBytes || input.find('\0') != input.npos) return false;
        if (input.substr(0,3) == "\xef\xbb\xbf") input.remove_prefix(3);
        count = 0;
        size_t used = 0;
        uint32_t last_word = 0;
        while (!input.empty()) {
            const auto nl = input.find('\n');
            auto line = input.substr(0,nl);
            input.remove_prefix(nl == input.npos ? input.size() : nl+1);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (line.empty()) continue;
            if (line.substr(0,4)=="[ti:" || line.substr(0,4)=="[ar:" ||
                line.substr(0,4)=="[al:" || line.substr(0,4)=="[by:") continue;
            uint32_t ms = 0;
            if (!Stamp(line,'[',ms) || count == 300 || (duration && ms>duration) ||
                (count && (ms <= cues[count-1].ms || ms < last_word)) ||
                line.size()>1024 || line.substr(0,1)=="[") return false;
            last_word = ms;
            for (auto rest=line; !rest.empty();) {
                const auto pos = rest.find('<');
                if (pos == rest.npos) break;
                rest.remove_prefix(pos);
                uint32_t w = 0;
                if (!Stamp(rest,'<',w) || w < last_word || (duration && w>duration)) return false;
                last_word = w;
            }
            cues[count++] = {ms,static_cast<uint16_t>(used)};
            std::memcpy(text+used,line.data(),line.size());
            used += line.size();
            text[used++] = 0;
        }
        return count != 0;
    }

    int Find(uint32_t ms) const {
        return int(std::upper_bound(cues,cues+count,ms,
                   [](uint32_t time, const Cue& c){return time < c.ms;}) - cues) - 1;
    }

    // Return plain text, byte boundary of the unplayed suffix and next redraw time.
    std::string Line(int i, uint32_t ms, size_t& split, uint32_t& until) const {
        if (i < 0 || i >= count) return {};
        std::string_view src(text+cues[i].offset);
        std::string value;
        value.reserve(src.size());
        while (!src.empty()) {
            uint32_t anchor;
            if (Stamp(src,'<',anchor)) {
                if (anchor > ms && anchor < until) {
                    split = value.size();
                    until = anchor;
                }
            } else {
                value += src.front();
                src.remove_prefix(1);
            }
        }
        return value;
    }
};

inline uint32_t Playhead(uint32_t anchor, uint32_t elapsed, float rate, uint32_t duration) {
    const double position = double(anchor)+double(elapsed)*rate;
    return static_cast<uint32_t>(std::clamp(position,0.0,double(duration ? duration : UINT32_MAX)));
}

template<class T> T* NewMediaAsset() {
#ifdef ESP_PLATFORM
    void* memory = heap_caps_malloc(sizeof(T),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void* memory = std::malloc(sizeof(T));
#endif
    return memory ? new(memory) T{} : nullptr;
}
// The text with timestamps stripped is always smaller than the source.
#ifdef ESP_PLATFORM
inline Lyrics* AllocateLyrics(size_t bytes) {
    if (!bytes || bytes > Lyrics::MaxBytes) return nullptr;
    void* storage = heap_caps_malloc(sizeof(Lyrics)+bytes+1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!storage) return nullptr;
    auto* result = new(storage) Lyrics{};
    result->text = reinterpret_cast<char*>(storage)+sizeof(Lyrics);
    result->capacity = bytes;
    return result;
}
#endif
} // namespace deskbot_fw
