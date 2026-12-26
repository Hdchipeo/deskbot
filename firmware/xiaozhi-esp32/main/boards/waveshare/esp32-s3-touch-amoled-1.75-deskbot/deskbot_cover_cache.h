#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace deskbot_fw {
// Direct mapped. Never use phone-supplied strings as FAT path components.
struct CoverKey {
    uint64_t hash = 14695981039346656037ULL;
    char path[32]{};

    template<class Track> explicit CoverKey(const Track& t) {
        auto add = [this](const char* s) {
            do {
                hash = (hash ^ static_cast<uint8_t>(*s)) * 1099511628211ULL;
            } while (*s++);
        };
        add("rgb565-v1");
        add(t.title);
        add(t.artist);
        add(t.album);
        hash ^= (t.duration_ms + 500U) / 1000U;
        std::snprintf(path,sizeof(path),"covercache/%02x.bin",unsigned(hash & 127U));
    }
};

struct CoverRecord {
    uint64_t hash;
    uint16_t pixels[52*52];
    uint32_t checksum;
    uint32_t magic;

    uint32_t Crc() const {
        uint32_t crc = ~0U;
        for (auto pixel : pixels) {
            crc ^= pixel;
            for (int i=0;i<16;++i) crc=(crc>>1)^((0U-(crc&1U))&0xedb88320U);
        }
        return ~crc;
    }
    void Set(const CoverKey& key,const uint16_t* src) {
        hash=key.hash;
        std::memcpy(pixels,src,sizeof(pixels));
        checksum=Crc();
        magic=0x31434244;
    }
    bool Valid(const CoverKey& key,size_t bytes) const {
        return bytes==sizeof(*this) && magic==0x31434244 && hash==key.hash && checksum==Crc();
    }
};
}
