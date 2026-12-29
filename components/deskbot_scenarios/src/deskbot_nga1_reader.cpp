#include "deskbot_nga1_reader.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#ifdef ESP_PLATFORM
#include <esp_rom_crc.h>
#include <esp_timer.h>
#endif

namespace deskbot {

namespace {

void SetErr(char* err, size_t err_sz, const char* msg) {
    if (err && err_sz > 0) {
        std::snprintf(err, err_sz, "%s", msg ? msg : "error");
    }
}

bool ExtractJsonInt(const std::string& src, const char* key, int64_t& out) {
    const std::string pat = std::string("\"") + key + "\"";
    const size_t pos = src.find(pat);
    if (pos == std::string::npos) return false;
    const size_t colon = src.find(':', pos + pat.size());
    if (colon == std::string::npos) return false;
    const char* p = src.c_str() + colon + 1;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    char* end = nullptr;
    const long long val = std::strtoll(p, &end, 10);
    if (end == p) return false;
    out = static_cast<int64_t>(val);
    return true;
}

bool ExtractJsonFloat(const std::string& src, const char* key, float& out) {
    const std::string pat = std::string("\"") + key + "\"";
    const size_t pos = src.find(pat);
    if (pos == std::string::npos) return false;
    const size_t colon = src.find(':', pos + pat.size());
    if (colon == std::string::npos) return false;
    const char* p = src.c_str() + colon + 1;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    char* end = nullptr;
    const float val = std::strtof(p, &end);
    if (end == p) return false;
    out = val;
    return true;
}

bool ExtractJsonStr(const std::string& src, const char* key, char* out, size_t out_sz) {
    const std::string pat = std::string("\"") + key + "\"";
    const size_t pos = src.find(pat);
    if (pos == std::string::npos) return false;
    const size_t colon = src.find(':', pos + pat.size());
    if (colon == std::string::npos) return false;
    const size_t q1 = src.find('"', colon + 1);
    if (q1 == std::string::npos) return false;
    const size_t q2 = src.find('"', q1 + 1);
    if (q2 == std::string::npos) return false;
    const size_t len = std::min(out_sz - 1, q2 - q1 - 1);
    std::memcpy(out, src.data() + q1 + 1, len);
    out[len] = '\0';
    return true;
}

bool ExtractJsonIntPair(const std::string& src, const char* key, int64_t& a, int64_t& b) {
    const std::string pat = std::string("\"") + key + "\"";
    const size_t pos = src.find(pat);
    if (pos == std::string::npos) return false;
    const size_t lb = src.find('[', pos + pat.size());
    if (lb == std::string::npos) return false;
    const size_t comma = src.find(',', lb + 1);
    const size_t rb = src.find(']', lb + 1);
    if (comma == std::string::npos || rb == std::string::npos || comma > rb) return false;
    char* end1 = nullptr;
    char* end2 = nullptr;
    a = std::strtoll(src.c_str() + lb + 1, &end1, 10);
    b = std::strtoll(src.c_str() + comma + 1, &end2, 10);
    return end1 != (src.c_str() + lb + 1) && end2 != (src.c_str() + comma + 1);
}

std::string ExtractBraceBlock(const std::string& src, size_t start_brace) {
    if (start_brace >= src.size() || src[start_brace] != '{') return {};
    int depth = 0;
    for (size_t i = start_brace; i < src.size(); ++i) {
        if (src[i] == '{') ++depth;
        else if (src[i] == '}') {
            --depth;
            if (depth == 0) return src.substr(start_brace, i - start_brace + 1);
        }
    }
    return {};
}

bool ParseLayerBlock(const std::string& block, V2LayerTiming& out) {
    out = V2LayerTiming{};
    if (block.empty()) return false;
    if (!ExtractJsonStr(block, "asset_nga", out.asset_nga, sizeof(out.asset_nga))) return false;
    if (!ValidateSafeAssetName(out.asset_nga)) return false;
    if (!ExtractJsonStr(block, "fallback_bin", out.fallback_bin, sizeof(out.fallback_bin))) return false;
    if (!ValidateSafeAssetName(out.fallback_bin)) return false;
    int64_t v = 0, a = 0, b = 0;
    if (ExtractJsonInt(block, "encoded_w", v)) out.expected_w = static_cast<uint16_t>(std::clamp<int64_t>(v, 0, kNga1MaxCanvasDim));
    if (ExtractJsonInt(block, "encoded_h", v)) out.expected_h = static_cast<uint16_t>(std::clamp<int64_t>(v, 0, kNga1MaxCanvasDim));
    if (ExtractJsonIntPair(block, "anchor_xy", a, b)) {
        out.anchor_x = static_cast<int16_t>(std::clamp<int64_t>(a, 0, 466));
        out.anchor_y = static_cast<int16_t>(std::clamp<int64_t>(b, 0, 466));
    }
    if (ExtractJsonInt(block, "enter_ms", v)) out.enter_ms = static_cast<uint32_t>(std::max<int64_t>(0, v));
    if (ExtractJsonInt(block, "enter_end_ms", v)) out.enter_end_ms = static_cast<uint32_t>(std::max<int64_t>(0, v));
    if (ExtractJsonInt(block, "exit_ms", v)) out.exit_ms = static_cast<uint32_t>(std::max<int64_t>(0, v));
    if (ExtractJsonInt(block, "exit_end_ms", v)) out.exit_end_ms = static_cast<uint32_t>(std::max<int64_t>(0, v));
    if (ExtractJsonInt(block, "clip_start_ms", v)) out.clip_start_ms = static_cast<uint32_t>(std::max<int64_t>(0, v));
    if (ExtractJsonIntPair(block, "slide_xy", a, b)) {
        out.slide_dx = static_cast<int16_t>(std::clamp<int64_t>(a, -120, 120));
        out.slide_dy = static_cast<int16_t>(std::clamp<int64_t>(b, -120, 120));
    }
    out.present = true;
    return true;
}

uint64_t ReaderNowUs() {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

} // namespace

uint32_t Nga1Crc32Soft(const uint8_t* data, size_t len, uint32_t seed) {
    uint32_t crc = ~seed;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1U)));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

uint32_t Nga1Crc32(const uint8_t* data, size_t len, uint32_t seed) {
#ifdef ESP_PLATFORM
    if (data == nullptr || len == 0U) {
        return seed;
    }
    // Zero-wait internal ROM CRC32 avoids .rodata cache thrashing alongside Octal PSRAM reads.
    return esp_rom_crc32_le(seed, data, static_cast<uint32_t>(len));
#else
    return Nga1Crc32Soft(data, len, seed);
#endif
}

namespace {

uint32_t Gf2MatrixTimes(const uint32_t mat[32], uint32_t vec) {
    uint32_t sum = 0U;
    while (vec != 0U) {
        if ((vec & 1U) != 0U) {
            sum ^= *mat;
        }
        vec >>= 1U;
        ++mat;
    }
    return sum;
}

void Gf2MatrixSquare(uint32_t square[32], const uint32_t mat[32]) {
    for (int n = 0; n < 32; ++n) {
        square[n] = Gf2MatrixTimes(mat, mat[n]);
    }
}

void Gf2MatrixMul(uint32_t out[32], const uint32_t a[32], const uint32_t b[32]) {
    for (int n = 0; n < 32; ++n) {
        out[n] = Gf2MatrixTimes(a, b[n]);
    }
}

// Builds the GF(2) linear operator representing appending `byte_len` zero bytes to a reflected IEEE CRC-32.
void BuildCrc32ZeroMatrix(size_t byte_len, uint32_t out_mat[32]) {
    uint32_t odd[32]{};
    uint32_t even[32]{};
    // Operator for 1 zero bit (IEEE 802.3 reflected polynomial 0xEDB88320).
    odd[0] = 0xEDB88320U;
    uint32_t row = 1U;
    for (int n = 1; n < 32; ++n) {
        odd[n] = row;
        row <<= 1U;
    }
    // Raise to 2^3 = 8 zero bits (1 zero byte).
    Gf2MatrixSquare(even, odd); // 2 bits
    Gf2MatrixSquare(odd, even); // 4 bits
    Gf2MatrixSquare(even, odd); // 8 bits (1 byte)

    // Initialize out_mat to identity.
    for (int n = 0; n < 32; ++n) {
        out_mat[n] = (1U << n);
    }
    uint32_t cur[32]{};
    std::memcpy(cur, even, sizeof(cur));
    uint32_t tmp[32]{};
    size_t rem = byte_len;
    while (rem != 0U) {
        if ((rem & 1U) != 0U) {
            Gf2MatrixMul(tmp, out_mat, cur);
            std::memcpy(out_mat, tmp, sizeof(tmp));
        }
        rem >>= 1U;
        if (rem != 0U) {
            Gf2MatrixSquare(tmp, cur);
            std::memcpy(cur, tmp, sizeof(tmp));
        }
    }
}

inline void BuildNibbleTable(const uint32_t mat[32], uint32_t tbl[8][16]) {
    for (int n = 0; n < 8; ++n) {
        const uint32_t m0 = mat[n * 4 + 0];
        const uint32_t m1 = mat[n * 4 + 1];
        const uint32_t m2 = mat[n * 4 + 2];
        const uint32_t m3 = mat[n * 4 + 3];
        for (uint32_t v = 0; v < 16U; ++v) {
            uint32_t s = 0U;
            if ((v & 1U) != 0U) s ^= m0;
            if ((v & 2U) != 0U) s ^= m1;
            if ((v & 4U) != 0U) s ^= m2;
            if ((v & 8U) != 0U) s ^= m3;
            tbl[n][v] = s;
        }
    }
}

inline uint32_t Crc32CombineNibble(uint32_t crc1, uint32_t crc2, const uint32_t tbl[8][16]) {
    return tbl[0][crc1 & 0xFU] ^
           tbl[1][(crc1 >> 4U) & 0xFU] ^
           tbl[2][(crc1 >> 8U) & 0xFU] ^
           tbl[3][(crc1 >> 12U) & 0xFU] ^
           tbl[4][(crc1 >> 16U) & 0xFU] ^
           tbl[5][(crc1 >> 20U) & 0xFU] ^
           tbl[6][(crc1 >> 24U) & 0xFU] ^
           tbl[7][(crc1 >> 28U) & 0xFU] ^
           crc2;
}

struct CachedCrcWidth {
    uint16_t w = 0U;
    bool has_zero_alp = false;
    uint32_t zero_alp_crc = 0U;
    uint32_t mat_rgb[32]{};
    uint32_t mat_alp[32]{};
};

// Single-entry cache (264 B .bss) for the active clip width on the single ngp1_stream worker.
CachedCrcWidth g_crc_width_cache{};
const uint8_t kZeroRow512[512]{};

} // namespace

bool VerifyRgb565A8CrcAndMeta(const uint8_t* data,
                              uint16_t w,
                              uint16_t h,
                              uint32_t expected_crc,
                              uint32_t* out_row_sigs,
                              uint16_t& out_nz_x1,
                              uint16_t& out_nz_y1,
                              uint16_t& out_nz_x2,
                              uint16_t& out_nz_y2,
                              bool& out_nz_valid,
                              uint32_t* out_crc_us) {
    out_nz_x1 = 0U;
    out_nz_y1 = 0U;
    out_nz_x2 = 0U;
    out_nz_y2 = 0U;
    out_nz_valid = false;
    if (out_crc_us) *out_crc_us = 0U;
    if (data == nullptr || w == 0U || h == 0U) {
        return false;
    }

    const uint64_t t0 = ReaderNowUs();
    const size_t row_rgb_bytes = static_cast<size_t>(w) * 2U;
    const size_t row_alp_bytes = static_cast<size_t>(w);
    const size_t rgb_plane_bytes = row_rgb_bytes * static_cast<size_t>(h);

    if (g_crc_width_cache.w != w) {
        BuildCrc32ZeroMatrix(row_rgb_bytes, g_crc_width_cache.mat_rgb);
        BuildCrc32ZeroMatrix(row_alp_bytes, g_crc_width_cache.mat_alp);
        if (w <= sizeof(kZeroRow512)) {
            g_crc_width_cache.zero_alp_crc = Nga1Crc32(kZeroRow512, row_alp_bytes);
            g_crc_width_cache.has_zero_alp = true;
        } else {
            g_crc_width_cache.zero_alp_crc = 0U;
            g_crc_width_cache.has_zero_alp = false;
        }
        g_crc_width_cache.w = w;
    }

    // Single 512 B stack nibble table reused sequentially for RGB pass then Alpha pass.
    uint32_t tbl[8][16]{};
    BuildNibbleTable(g_crc_width_cache.mat_rgb, tbl);

    uint32_t total_crc = 0U;
    const uint8_t* rgb_row = data;
    for (uint16_t y = 0U; y < h; ++y) {
        const uint32_t r_rgb = Nga1Crc32(rgb_row, row_rgb_bytes);
        total_crc = (y == 0U) ? r_rgb : Crc32CombineNibble(total_crc, r_rgb, tbl);
        if (out_row_sigs != nullptr) {
            out_row_sigs[y] = r_rgb;
        }
        rgb_row += row_rgb_bytes;
    }

    BuildNibbleTable(g_crc_width_cache.mat_alp, tbl);
    const bool has_zero_alp = g_crc_width_cache.has_zero_alp;
    const uint32_t zero_alp_crc = g_crc_width_cache.zero_alp_crc;

    bool found = false;
    uint16_t min_x = w;
    uint16_t max_x = 0U;
    uint16_t min_y = 0U;
    uint16_t max_y = 0U;
    const uint8_t* alp_row = data + rgb_plane_bytes;
    for (uint16_t y = 0U; y < h; ++y) {
        const uint32_t r_alp = Nga1Crc32(alp_row, row_alp_bytes);
        total_crc = Crc32CombineNibble(total_crc, r_alp, tbl);
        if (out_row_sigs != nullptr) {
            out_row_sigs[y] ^= (r_alp * 2654435761U) ^ (r_alp >> 16U);
        }

        // Fast skip fully transparent rows when CRC matches the precomputed all-zero row CRC.
        if (has_zero_alp && r_alp == zero_alp_crc) {
            alp_row += row_alp_bytes;
            continue;
        }

        // L1-hot alpha bbox scan immediately after row CRC avoids a second PSRAM pass.
        int32_t row_min = -1;
        uint16_t x = 0U;
        while (x + 4U <= w) {
            uint32_t word = 0U;
            std::memcpy(&word, alp_row + x, 4U);
            if (word != 0U) {
                for (uint16_t k = 0U; k < 4U; ++k) {
                    if (alp_row[x + k] != 0U) {
                        row_min = static_cast<int32_t>(x + k);
                        break;
                    }
                }
                break;
            }
            x = static_cast<uint16_t>(x + 4U);
        }
        if (row_min < 0) {
            while (x < w) {
                if (alp_row[x] != 0U) {
                    row_min = static_cast<int32_t>(x);
                    break;
                }
                ++x;
            }
        }
        if (row_min >= 0) {
            int32_t row_max = row_min;
            uint16_t rx = w;
            const uint16_t stop_x = static_cast<uint16_t>(row_min);
            while (rx >= stop_x + 4U) {
                const uint16_t base = static_cast<uint16_t>(rx - 4U);
                uint32_t word = 0U;
                std::memcpy(&word, alp_row + base, 4U);
                if (word != 0U) {
                    for (int k = 3; k >= 0; --k) {
                        if (alp_row[base + static_cast<uint16_t>(k)] != 0U) {
                            row_max = static_cast<int32_t>(base + static_cast<uint16_t>(k));
                            rx = stop_x;
                            break;
                        }
                    }
                    break;
                }
                rx = base;
            }
            if (rx > stop_x) {
                while (rx > stop_x) {
                    --rx;
                    if (alp_row[rx] != 0U) {
                        row_max = static_cast<int32_t>(rx);
                        break;
                    }
                }
            }
            if (!found) {
                min_y = y;
                min_x = static_cast<uint16_t>(row_min);
                max_x = static_cast<uint16_t>(row_max);
                found = true;
            } else {
                if (static_cast<uint16_t>(row_min) < min_x) min_x = static_cast<uint16_t>(row_min);
                if (static_cast<uint16_t>(row_max) > max_x) max_x = static_cast<uint16_t>(row_max);
            }
            max_y = y;
        }
        alp_row += row_alp_bytes;
    }

    if (out_crc_us) *out_crc_us = static_cast<uint32_t>(ReaderNowUs() - t0);
    if (total_crc != expected_crc) {
        return false;
    }
    if (found) {
        out_nz_x1 = min_x;
        out_nz_y1 = min_y;
        out_nz_x2 = max_x;
        out_nz_y2 = max_y;
        out_nz_valid = true;
    }
    return true;
}

bool Nga1DecompressLz4Block(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len) {
    if (!src || !dst || src_len == 0U || dst_len == 0U) {
        return false;
    }
    const uint8_t* ip = src;
    const uint8_t* const ip_end = src + src_len;
    uint8_t* op = dst;
    uint8_t* const op_end = dst + dst_len;

    while (ip < ip_end) {
        const uint8_t token = *ip++;
        size_t lit_len = static_cast<size_t>(token >> 4U);
        if (lit_len == 15U) {
            uint8_t s = 0U;
            do {
                if (ip >= ip_end) return false;
                s = *ip++;
                if (lit_len > static_cast<size_t>(op_end - op)) return false;
                lit_len += s;
            } while (s == 255U);
        }
        if (lit_len > static_cast<size_t>(ip_end - ip) ||
            lit_len > static_cast<size_t>(op_end - op)) {
            return false;
        }
        if (lit_len > 0U) {
            if (lit_len <= 8U) {
                for (size_t k = 0U; k < lit_len; ++k) {
                    op[k] = ip[k];
                }
            } else {
                std::memcpy(op, ip, lit_len);
            }
            ip += lit_len;
            op += lit_len;
        }
        // Last sequence ends immediately after literals (no offset/match).
        if (ip == ip_end) {
            return op == op_end;
        }
        if (static_cast<size_t>(ip_end - ip) < 2U) {
            return false;
        }
        const size_t offset = static_cast<size_t>(ip[0]) | (static_cast<size_t>(ip[1]) << 8U);
        ip += 2U;
        if (offset == 0U || offset > static_cast<size_t>(op - dst)) {
            return false;
        }
        size_t match_len = static_cast<size_t>(token & 0x0FU) + 4U;
        if ((token & 0x0FU) == 15U) {
            uint8_t s = 0U;
            do {
                if (ip >= ip_end) return false;
                s = *ip++;
                if (match_len > static_cast<size_t>(op_end - op)) return false;
                match_len += s;
            } while (s == 255U);
        }
        if (match_len > static_cast<size_t>(op_end - op)) {
            return false;
        }
        const uint8_t* ref = op - offset;
        if (offset >= match_len) {
            if (match_len <= 8U) {
                for (size_t k = 0U; k < match_len; ++k) {
                    op[k] = ref[k];
                }
            } else {
                std::memcpy(op, ref, match_len);
            }
            op += match_len;
        } else if (offset == 1U) {
            // Dominant case for transparent alpha backgrounds and flat RGB fills.
            std::memset(op, ref[0], match_len);
            op += match_len;
        } else if (offset == 2U) {
            // Dominant case for RGB565 solid-color horizontal runs (UBSan-safe memcpy stores).
            const uint8_t b0 = ref[0];
            const uint8_t b1 = ref[1];
            const uint32_t pat = static_cast<uint32_t>(b0) |
                                 (static_cast<uint32_t>(b1) << 8U) |
                                 (static_cast<uint32_t>(b0) << 16U) |
                                 (static_cast<uint32_t>(b1) << 24U);
            size_t rem = match_len;
            while (rem >= 4U) {
                std::memcpy(op, &pat, 4U);
                op += 4U;
                rem -= 4U;
            }
            if (rem > 0U) { *op++ = b0; }
            if (rem > 1U) { *op++ = b1; }
            if (rem > 2U) { *op++ = b0; }
        } else {
            // Non-overlapping doubling memcpy for offset >= 3 && offset < match_len.
            size_t copied = offset;
            std::memcpy(op, ref, copied);
            while (copied < match_len) {
                const size_t chunk = std::min(copied, match_len - copied);
                std::memcpy(op + copied, op, chunk);
                copied += chunk;
            }
            op += match_len;
        }
    }
    return ip == ip_end && op == op_end;
}

bool VerifyNga1Crc32SelfTest() {
    static constexpr uint8_t kVec[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    static constexpr uint32_t kExpected = 0xCBF43926U;
    if (Nga1Crc32Soft(kVec, sizeof(kVec)) != kExpected) return false;
    if (Nga1Crc32(kVec, sizeof(kVec)) != kExpected) return false;

    const uint32_t inc_soft = Nga1Crc32Soft(kVec + 4U, 5U, Nga1Crc32Soft(kVec, 4U));
    const uint32_t inc_fast = Nga1Crc32(kVec + 4U, 5U, Nga1Crc32(kVec, 4U));
    if (inc_soft != kExpected || inc_fast != kExpected) return false;

    uint8_t ramp[256]{};
    for (size_t i = 0; i < sizeof(ramp); ++i) {
        ramp[i] = static_cast<uint8_t>(i);
    }
    return Nga1Crc32(ramp, sizeof(ramp)) == Nga1Crc32Soft(ramp, sizeof(ramp));
}

bool ValidateSafeAssetName(const char* rel_name) {
    if (!rel_name || rel_name[0] == '\0') return false;
    const size_t len = std::strlen(rel_name);
    if (len >= 64U) return false;
    if (rel_name[0] == '/' || rel_name[0] == '\\') return false;
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(rel_name[i]);
        if (c == '\\' || c < 0x20U || c == ':' || c == '\x7f') return false;
        if (i + 1 < len && rel_name[i] == '.' && rel_name[i + 1] == '.') return false;
    }
    return true;
}

bool JoinSafeRootPath(const char* root_dir, const char* rel_name, char* out, size_t out_sz) {
    if (!root_dir || root_dir[0] == '\0' || !out || out_sz == 0) return false;
    if (!ValidateSafeAssetName(rel_name)) return false;
    const size_t rlen = std::strlen(root_dir);
    const bool has_slash = (root_dir[rlen - 1] == '/');
    const int n = std::snprintf(out, out_sz, has_slash ? "%s%s" : "%s/%s", root_dir, rel_name);
    return n > 0 && static_cast<size_t>(n) < out_sz;
}

bool ValidateLvglRgb565A8Bin(const uint8_t* bytes, size_t size, LvglBinHeaderInfo& out, char* err, size_t err_sz) {
    out = LvglBinHeaderInfo{};
    if (!bytes || size < 12U) {
        SetErr(err, err_sz, "bin_truncated_header");
        return false;
    }
    const uint8_t magic = bytes[0];
    const uint8_t cf = bytes[1];
    uint16_t w = 0, h = 0, stride = 0;
    std::memcpy(&w, bytes + 4, 2);
    std::memcpy(&h, bytes + 6, 2);
    std::memcpy(&stride, bytes + 8, 2);

    if (magic != 0x19U || cf != 0x14U) {
        SetErr(err, err_sz, "bin_bad_magic_or_cf");
        return false;
    }
    if (w < 2U || h < 2U || w > kNga1MaxCanvasDim || h > kNga1MaxCanvasDim || (w & 1U) || (h & 1U)) {
        SetErr(err, err_sz, "bin_invalid_dims");
        return false;
    }
    const uint32_t expected_stride = static_cast<uint32_t>(w) * 2U;
    if (stride != expected_stride) {
        SetErr(err, err_sz, "bin_stride_mismatch");
        return false;
    }
    const uint64_t payload = static_cast<uint64_t>(w) * static_cast<uint64_t>(h) * 3ULL;
    if (payload > kNga1MaxFrameBytes || (12ULL + payload) != static_cast<uint64_t>(size)) {
        SetErr(err, err_sz, "bin_size_mismatch");
        return false;
    }
    out.width = w;
    out.height = h;
    out.stride = stride;
    out.cf = cf;
    out.payload_bytes = static_cast<uint32_t>(payload);
    return true;
}

bool ValidateNga1Metadata(const uint8_t* data,
                          size_t size,
                          size_t file_size,
                          Nga1Header& out_hdr,
                          std::vector<Nga1Entry>& out_entries,
                          char* err,
                          size_t err_sz) {
    out_entries.clear();
    if (!data || size < sizeof(Nga1Header) || file_size < sizeof(Nga1Header) || file_size > kNga1MaxFileBytes) {
        SetErr(err, err_sz, "nga_invalid_size");
        return false;
    }
    std::memcpy(&out_hdr, data, sizeof(Nga1Header));
    if (std::memcmp(out_hdr.magic, "NGA1", 4) != 0) {
        SetErr(err, err_sz, "nga_bad_magic");
        return false;
    }
    if (out_hdr.version != kNga1Version ||
        (out_hdr.flags != kNga1FlagRawSequential &&
         out_hdr.flags != (kNga1FlagRawSequential | kNga1FlagAllowLz4))) {
        SetErr(err, err_sz, "nga_unsupported_version");
        return false;
    }
    const uint32_t calc_hcrc = Nga1Crc32(data, 22U);
    if (calc_hcrc != out_hdr.header_crc32) {
        SetErr(err, err_sz, "nga_header_crc_mismatch");
        return false;
    }
    if (out_hdr.frame_count == 0U || out_hdr.frame_count > kNga1MaxFrames) {
        SetErr(err, err_sz, "nga_invalid_frame_count");
        return false;
    }
    if (out_hdr.canvas_w < 2U || out_hdr.canvas_h < 2U ||
        out_hdr.canvas_w > kNga1MaxCanvasDim || out_hdr.canvas_h > kNga1MaxCanvasDim ||
        (out_hdr.canvas_w & 1U) || (out_hdr.canvas_h & 1U)) {
        SetErr(err, err_sz, "nga_invalid_canvas_dims");
        return false;
    }
    if (out_hdr.pivot_x_q8 > 256U || out_hdr.pivot_y_q8 > 256U) {
        SetErr(err, err_sz, "nga_invalid_pivot");
        return false;
    }
    const uint64_t index_end = static_cast<uint64_t>(sizeof(Nga1Header)) +
                               static_cast<uint64_t>(out_hdr.frame_count) * static_cast<uint64_t>(sizeof(Nga1Entry));
    if (index_end > size || index_end > file_size) {
        SetErr(err, err_sz, "nga_truncated_index");
        return false;
    }

    out_entries.resize(out_hdr.frame_count);
    std::memcpy(out_entries.data(), data + sizeof(Nga1Header), static_cast<size_t>(out_hdr.frame_count) * sizeof(Nga1Entry));

    uint64_t prev_end = index_end;
    uint32_t prev_ts = 0U;
    for (size_t i = 0; i < out_entries.size(); ++i) {
        const auto& e = out_entries[i];
        if (e.duration_ms == 0U || (i > 0U && e.timestamp_ms < prev_ts)) {
            SetErr(err, err_sz, "nga_invalid_timing");
            return false;
        }
        if (e.color_format != kNga1ColorFormatRgb565A8) {
            SetErr(err, err_sz, "nga_unsupported_frame_format");
            return false;
        }
        if ((e.rect_x & 1U) || (e.rect_y & 1U) || (e.rect_w & 1U) || (e.rect_h & 1U) ||
            e.rect_w < 2U || e.rect_h < 2U ||
            static_cast<uint32_t>(e.rect_x) + e.rect_w > out_hdr.canvas_w ||
            static_cast<uint32_t>(e.rect_y) + e.rect_h > out_hdr.canvas_h) {
            SetErr(err, err_sz, "nga_invalid_rect");
            return false;
        }
        const uint32_t expected_stride = static_cast<uint32_t>(e.rect_w) * 2U;
        if (e.stride != expected_stride) {
            SetErr(err, err_sz, "nga_stride_mismatch");
            return false;
        }
        const uint64_t expected_len = static_cast<uint64_t>(e.rect_w) * static_cast<uint64_t>(e.rect_h) * 3ULL;
        if (expected_len > kNga1MaxFrameBytes) {
            SetErr(err, err_sz, "nga_length_mismatch");
            return false;
        }
        if (e.flags == kNga1FrameFlagRaw) {
            if (e.data_length != expected_len) {
                SetErr(err, err_sz, "nga_length_mismatch");
                return false;
            }
        } else if (e.flags == kNga1FrameFlagLz4) {
            if ((out_hdr.flags & kNga1FlagAllowLz4) == 0U ||
                e.data_length < 1U ||
                static_cast<uint64_t>(e.data_length) >= expected_len) {
                SetErr(err, err_sz, "nga_invalid_lz4_frame");
                return false;
            }
        } else {
            SetErr(err, err_sz, "nga_unsupported_frame_format");
            return false;
        }
        const uint64_t f_start = static_cast<uint64_t>(e.data_offset);
        const uint64_t f_end = f_start + static_cast<uint64_t>(e.data_length);
        if (f_start < prev_end || f_end > static_cast<uint64_t>(file_size)) {
            SetErr(err, err_sz, "nga_offset_bounds_or_overlap");
            return false;
        }
        prev_end = f_end;
        prev_ts = e.timestamp_ms;
    }
    return true;
}

Nga1Reader::~Nga1Reader() {
    Close();
}

void Nga1Reader::Close() {
    if (fp_) {
        std::fclose(fp_);
        fp_ = nullptr;
    }
    entries_.clear();
    hdr_ = Nga1Header{};
    file_size_ = 0;
    max_frame_bytes_ = 0;
    max_compressed_bytes_ = 0;
    cur_pos_ = UINT32_MAX;
}

bool Nga1Reader::Open(const char* abs_path, bool unbuffered) {
    Close();
    last_err_[0] = '\0';
    if (!abs_path || abs_path[0] == '\0') {
        SetErr(last_err_, sizeof(last_err_), "empty_path");
        return false;
    }
    FILE* fp = std::fopen(abs_path, "rb");
    if (!fp) {
        SetErr(last_err_, sizeof(last_err_), "fopen_failed");
        return false;
    }
    if (unbuffered) {
        std::setvbuf(fp, nullptr, _IONBF, 0);
    }
    if (std::fseek(fp, 0, SEEK_END) != 0) {
        std::fclose(fp);
        SetErr(last_err_, sizeof(last_err_), "fseek_failed");
        return false;
    }
    const long fsz = std::ftell(fp);
    if (fsz <= static_cast<long>(sizeof(Nga1Header)) || static_cast<uint64_t>(fsz) > kNga1MaxFileBytes) {
        std::fclose(fp);
        SetErr(last_err_, sizeof(last_err_), "file_size_bounds");
        return false;
    }
    std::fseek(fp, 0, SEEK_SET);

    uint8_t hbuf[sizeof(Nga1Header)]{};
    if (std::fread(hbuf, 1, sizeof(hbuf), fp) != sizeof(hbuf)) {
        std::fclose(fp);
        SetErr(last_err_, sizeof(last_err_), "read_header_eof");
        return false;
    }
    Nga1Header probe{};
    std::memcpy(&probe, hbuf, sizeof(probe));
    if (std::memcmp(probe.magic, "NGA1", 4) != 0 || probe.frame_count == 0U || probe.frame_count > kNga1MaxFrames) {
        std::fclose(fp);
        SetErr(last_err_, sizeof(last_err_), "bad_magic_or_count");
        return false;
    }
    const size_t meta_bytes = sizeof(Nga1Header) + static_cast<size_t>(probe.frame_count) * sizeof(Nga1Entry);
    if (meta_bytes > static_cast<size_t>(fsz)) {
        std::fclose(fp);
        SetErr(last_err_, sizeof(last_err_), "truncated_index");
        return false;
    }
    std::vector<uint8_t> meta(meta_bytes);
    std::memcpy(meta.data(), hbuf, sizeof(hbuf));
    const size_t idx_bytes = meta_bytes - sizeof(hbuf);
    if (std::fread(meta.data() + sizeof(hbuf), 1, idx_bytes, fp) != idx_bytes) {
        std::fclose(fp);
        SetErr(last_err_, sizeof(last_err_), "read_index_eof");
        return false;
    }

    if (!ValidateNga1Metadata(meta.data(), meta.size(), static_cast<size_t>(fsz), hdr_, entries_, last_err_, sizeof(last_err_))) {
        std::fclose(fp);
        return false;
    }
    uint32_t max_b = 0;
    uint32_t max_comp = 0;
    for (const auto& e : entries_) {
        const uint32_t raw_b = static_cast<uint32_t>(e.rect_w) * static_cast<uint32_t>(e.rect_h) * 3U;
        max_b = std::max(max_b, raw_b);
        if (e.flags == kNga1FrameFlagLz4) {
            max_comp = std::max(max_comp, e.data_length);
        }
    }
    fp_ = fp;
    file_size_ = static_cast<uint32_t>(fsz);
    max_frame_bytes_ = max_b;
    max_compressed_bytes_ = max_comp;
    cur_pos_ = static_cast<uint32_t>(meta_bytes);
    return true;
}

size_t Nga1Reader::FrameIndexAtTime(uint32_t elapsed_ms) const {
    if (entries_.empty()) return 0;
    size_t lo = 0;
    size_t hi = entries_.size();
    while (lo + 1 < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (entries_[mid].timestamp_ms <= elapsed_ms) lo = mid;
        else hi = mid;
    }
    return lo;
}

bool Nga1Reader::ReadFrameRaw(size_t idx,
                              uint8_t* dst,
                              size_t dst_cap,
                              uint32_t& out_len,
                              uint32_t& out_expected_crc,
                              Nga1ReadTimings* timings) {
    out_len = 0;
    out_expected_crc = 0;
    if (timings) *timings = Nga1ReadTimings{};
    if (!fp_ || idx >= entries_.size() || !dst) {
        SetErr(last_err_, sizeof(last_err_), "read_invalid_arg");
        return false;
    }
    const auto& e = entries_[idx];
    if (e.data_length > dst_cap) {
        SetErr(last_err_, sizeof(last_err_), "read_buf_too_small");
        return false;
    }
    if (cur_pos_ != e.data_offset) {
        const uint64_t ts0 = ReaderNowUs();
        const int seek_rc = std::fseek(fp_, static_cast<long>(e.data_offset), SEEK_SET);
        const uint32_t seek_dt = static_cast<uint32_t>(ReaderNowUs() - ts0);
        if (timings) timings->seek_us = seek_dt;
        if (seek_rc != 0) {
            cur_pos_ = UINT32_MAX;
            SetErr(last_err_, sizeof(last_err_), "read_seek_failed");
            return false;
        }
        cur_pos_ = e.data_offset;
    }
    const uint64_t tr0 = ReaderNowUs();
    const size_t nread = std::fread(dst, 1, e.data_length, fp_);
    const uint32_t read_dt = static_cast<uint32_t>(ReaderNowUs() - tr0);
    if (timings) timings->read_us = read_dt;
    if (nread != e.data_length) {
        cur_pos_ = UINT32_MAX;
        SetErr(last_err_, sizeof(last_err_), "read_payload_eof");
        return false;
    }
    cur_pos_ = e.data_offset + e.data_length;
    out_len = e.data_length;
    out_expected_crc = e.frame_crc32;
    return true;
}

bool Nga1Reader::DecodeFrameLz4(size_t idx,
                                const uint8_t* comp_src,
                                uint32_t comp_len,
                                uint8_t* dst_raw,
                                size_t dst_cap,
                                uint32_t& out_raw_len,
                                uint32_t* out_dec_us) {
    out_raw_len = 0U;
    if (out_dec_us) *out_dec_us = 0U;
    if (!fp_ || idx >= entries_.size() || !comp_src || !dst_raw) {
        SetErr(last_err_, sizeof(last_err_), "decode_invalid_arg");
        return false;
    }
    const uint32_t expected_raw = FrameDecodedBytes(idx);
    if (expected_raw == 0U || expected_raw > dst_cap || entries_[idx].flags != kNga1FrameFlagLz4) {
        SetErr(last_err_, sizeof(last_err_), "decode_buf_or_flag_invalid");
        return false;
    }
    const uint64_t td0 = ReaderNowUs();
    const bool ok = Nga1DecompressLz4Block(comp_src, comp_len, dst_raw, expected_raw);
    const uint32_t dec_dt = static_cast<uint32_t>(ReaderNowUs() - td0);
    if (out_dec_us) *out_dec_us = dec_dt;
    if (!ok) {
        SetErr(last_err_, sizeof(last_err_), "frame_lz4_decode_failed");
        return false;
    }
    out_raw_len = expected_raw;
    return true;
}

bool Nga1Reader::VerifyFrameCrc(const uint8_t* data, uint32_t len, uint32_t expected_crc, uint32_t* out_crc_us) {
    const uint64_t tc0 = ReaderNowUs();
    const uint32_t crc = Nga1Crc32(data, len);
    const uint32_t crc_dt = static_cast<uint32_t>(ReaderNowUs() - tc0);
    if (out_crc_us) *out_crc_us = crc_dt;
    if (crc != expected_crc) {
        SetErr(last_err_, sizeof(last_err_), "frame_crc_mismatch");
        return false;
    }
    return true;
}

bool Nga1Reader::ReadFramePayload(size_t idx, uint8_t* dst, size_t dst_cap, uint32_t& out_len, Nga1ReadTimings* timings) {
    uint32_t expected_crc = 0U;
    if (IsFrameCompressed(idx)) {
        const uint32_t comp_len = entries_[idx].data_length;
        std::vector<uint8_t> tmp(comp_len);
        uint32_t got = 0U;
        if (!ReadFrameRaw(idx, tmp.data(), tmp.size(), got, expected_crc, timings)) {
            return false;
        }
        uint32_t* dec_us_ptr = timings ? &timings->dec_us : nullptr;
        if (!DecodeFrameLz4(idx, tmp.data(), got, dst, dst_cap, out_len, dec_us_ptr)) {
            out_len = 0U;
            return false;
        }
    } else {
        if (!ReadFrameRaw(idx, dst, dst_cap, out_len, expected_crc, timings)) {
            return false;
        }
    }
    uint32_t* crc_us_ptr = timings ? &timings->crc_us : nullptr;
    if (!VerifyFrameCrc(dst, out_len, expected_crc, crc_us_ptr)) {
        out_len = 0U;
        return false;
    }
    return true;
}

bool NgaPackManifest::LoadFromFile(const char* manifest_abs_path, char* err, size_t err_sz) {
    schema_version = 0;
    min_firmware_build = 0;
    pack_revision[0] = '\0';
    scene_count = 0;

    std::ifstream in(manifest_abs_path, std::ios::binary);
    if (!in) {
        SetErr(err, err_sz, "manifest_open_failed");
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    if (text.empty() || text.size() > 64U * 1024U) {
        SetErr(err, err_sz, "manifest_size_invalid");
        return false;
    }
    int64_t sv = 0, mfb = 0;
    if (!ExtractJsonInt(text, "schema_version", sv) || sv != 1) {
        SetErr(err, err_sz, "manifest_schema_mismatch");
        return false;
    }
    schema_version = static_cast<uint32_t>(sv);
    if (ExtractJsonInt(text, "min_firmware_build", mfb)) {
        min_firmware_build = static_cast<uint32_t>(std::max<int64_t>(0, mfb));
    }
    if (!ExtractJsonStr(text, "pack_revision", pack_revision, sizeof(pack_revision))) {
        SetErr(err, err_sz, "manifest_missing_revision");
        return false;
    }

    const size_t sc_pos = text.find("\"scenes\"");
    if (sc_pos == std::string::npos) {
        SetErr(err, err_sz, "manifest_missing_scenes");
        return false;
    }
    const size_t arr_start = text.find('[', sc_pos);
    if (arr_start == std::string::npos) {
        SetErr(err, err_sz, "manifest_bad_scenes_array");
        return false;
    }

    size_t scan = arr_start + 1;
    while (scan < text.size() && scene_count < kMaxScenes) {
        const size_t ob = text.find('{', scan);
        const size_t ab_end = text.find(']', scan);
        if (ob == std::string::npos || (ab_end != std::string::npos && ab_end < ob)) break;
        const std::string sblk = ExtractBraceBlock(text, ob);
        if (sblk.empty()) break;
        scan = ob + sblk.size();

        char id_str[32]{};
        if (!ExtractJsonStr(sblk, "id", id_str, sizeof(id_str))) continue;
        const V2SceneId sid = V2SceneFromName(id_str);
        if (sid == V2SceneId::kNone) continue;

        V2SceneTimeline& tl = scenes[scene_count];
        std::memset(&tl, 0, sizeof(V2SceneTimeline));
        tl.id = sid;
        int64_t dur = 0;
        if (ExtractJsonInt(sblk, "duration_ms", dur) && dur > 0) {
            tl.duration_ms = static_cast<uint32_t>(dur);
        } else {
            SetErr(err, err_sz, "manifest_bad_duration");
            return false;
        }
        char pair_tmp[48]{};
        if (ExtractJsonStr(sblk, "pair_nga", pair_tmp, sizeof(pair_tmp))) {
            if (!ValidateSafeAssetName(pair_tmp)) {
                SetErr(err, err_sz, "manifest_bad_pair_nga");
                return false;
            }
            std::snprintf(tl.pair_nga, sizeof(tl.pair_nga), "%s", pair_tmp);
        }

        const size_t l2_pos = sblk.find("\"l2\"");
        if (l2_pos == std::string::npos) {
            SetErr(err, err_sz, "manifest_missing_l2");
            return false;
        }
        const size_t l2_b = sblk.find('{', l2_pos);
        if (!ParseLayerBlock(ExtractBraceBlock(sblk, l2_b), tl.l2)) {
            SetErr(err, err_sz, "manifest_bad_l2");
            return false;
        }

        const size_t l3_pos = sblk.find("\"l3\"");
        if (l3_pos != std::string::npos) {
            const size_t colon = sblk.find(':', l3_pos);
            if (colon != std::string::npos) {
                size_t p = colon + 1;
                while (p < sblk.size() && (sblk[p] == ' ' || sblk[p] == '\n' || sblk[p] == '\t' || sblk[p] == '\r')) ++p;
                if (p < sblk.size() && sblk[p] == '{') {
                    if (!ParseLayerBlock(ExtractBraceBlock(sblk, p), tl.l3)) {
                        SetErr(err, err_sz, "manifest_bad_l3");
                        return false;
                    }
                }
            }
        }

        const size_t ec_pos = sblk.find("\"eye_cues\"");
        if (ec_pos != std::string::npos) {
            size_t ep = sblk.find('[', ec_pos);
            if (ep != std::string::npos) {
                ++ep;
                while (ep < sblk.size() && tl.eye_cue_count < V2SceneTimeline::kMaxEyeCues) {
                    const size_t cb = sblk.find('{', ep);
                    const size_t ce = sblk.find(']', ep);
                    if (cb == std::string::npos || (ce != std::string::npos && ce < cb)) break;
                    const std::string cblk = ExtractBraceBlock(sblk, cb);
                    if (cblk.empty()) break;
                    ep = cb + cblk.size();

                    V2EyeCue cue{};
                    int64_t t_ms = 0, emo = 0, var = 0, blk = 0;
                    ExtractJsonInt(cblk, "t_ms", t_ms);
                    ExtractJsonInt(cblk, "emotion", emo);
                    ExtractJsonInt(cblk, "variant", var);
                    ExtractJsonInt(cblk, "blink", blk);
                    ExtractJsonFloat(cblk, "gaze_x", cue.gaze_x);
                    ExtractJsonFloat(cblk, "gaze_y", cue.gaze_y);
                    ExtractJsonFloat(cblk, "lower_lid_bias", cue.lower_lid_bias);
                    ExtractJsonFloat(cblk, "upper_lid_bias", cue.upper_lid_bias);
                    cue.t_ms = static_cast<uint32_t>(std::max<int64_t>(0, t_ms));
                    cue.emotion = static_cast<EmotionId>(std::clamp<int64_t>(emo, 0, static_cast<int64_t>(EmotionId::kCount) - 1));
                    cue.variant = static_cast<uint8_t>(std::max<int64_t>(0, var));
                    cue.blink = static_cast<uint8_t>(std::max<int64_t>(0, blk));
                    tl.eye_cues[tl.eye_cue_count++] = cue;
                }
            }
        }
        scene_count++;
    }

    if (scene_count == 0U) {
        SetErr(err, err_sz, "manifest_no_valid_scenes");
        return false;
    }
    return true;
}

// ==============================================================================
// Rev.12-C Ngp1Reader Implementation
// ==============================================================================
bool ValidateNgp1Metadata(const uint8_t* data,
                          size_t size,
                          size_t file_size,
                          Ngp1Header& out_hdr,
                          std::vector<Ngp1Entry>& out_entries,
                          char* err,
                          size_t err_sz) {
    out_entries.clear();
    if (!data || size < sizeof(Ngp1Header) || file_size < sizeof(Ngp1Header) || file_size > kNga1MaxFileBytes) {
        SetErr(err, err_sz, "ngp1_bad_size");
        return false;
    }
    std::memcpy(&out_hdr, data, sizeof(Ngp1Header));
    if (std::memcmp(out_hdr.magic, "NGP1", 4) != 0) {
        SetErr(err, err_sz, "ngp1_bad_magic");
        return false;
    }
    if (out_hdr.version != kNgp1Version) {
        SetErr(err, err_sz, "ngp1_bad_version");
        return false;
    }
    if (out_hdr.pair_count == 0U || out_hdr.pair_count > kNga1MaxFrames) {
        SetErr(err, err_sz, "ngp1_bad_pair_count");
        return false;
    }
    if (out_hdr.l2_w == 0U || out_hdr.l2_h == 0U ||
        out_hdr.l2_w > kNga1MaxCanvasDim || out_hdr.l2_h > kNga1MaxCanvasDim ||
        (out_hdr.l2_w & 1U) != 0U || (out_hdr.l2_h & 1U) != 0U) {
        SetErr(err, err_sz, "ngp1_bad_l2_dims");
        return false;
    }
    const bool has_l3 = (out_hdr.l3_w > 0U || out_hdr.l3_h > 0U);
    if (has_l3) {
        if (out_hdr.l3_w == 0U || out_hdr.l3_h == 0U ||
            out_hdr.l3_w > kNga1MaxCanvasDim || out_hdr.l3_h > kNga1MaxCanvasDim ||
            (out_hdr.l3_w & 1U) != 0U || (out_hdr.l3_h & 1U) != 0U) {
            SetErr(err, err_sz, "ngp1_bad_l3_dims");
            return false;
        }
    }
    const uint32_t expected_hdr_crc = Nga1Crc32(data, sizeof(Ngp1Header) - sizeof(uint32_t));
    if (expected_hdr_crc != out_hdr.header_crc32) {
        SetErr(err, err_sz, "ngp1_header_crc_mismatch");
        return false;
    }
    const uint64_t l2_raw_exp = static_cast<uint64_t>(out_hdr.l2_w) * static_cast<uint64_t>(out_hdr.l2_h) * 3ULL;
    const uint64_t l3_raw_exp = has_l3 ? (static_cast<uint64_t>(out_hdr.l3_w) * static_cast<uint64_t>(out_hdr.l3_h) * 3ULL) : 0ULL;
    if (l2_raw_exp == 0ULL || l2_raw_exp > kNga1MaxFrameBytes || out_hdr.l2_max_raw_bytes != l2_raw_exp ||
        l3_raw_exp > kNga1MaxFrameBytes || out_hdr.l3_max_raw_bytes != l3_raw_exp) {
        SetErr(err, err_sz, "ngp1_bad_raw_cap");
        return false;
    }
    const size_t table_bytes = static_cast<size_t>(out_hdr.pair_count) * sizeof(Ngp1Entry);
    const size_t data_start = sizeof(Ngp1Header) + table_bytes;
    if (data_start > size || data_start > file_size) {
        SetErr(err, err_sz, "ngp1_truncated_table");
        return false;
    }
    out_entries.resize(out_hdr.pair_count);
    uint64_t prev_end = data_start;
    for (size_t i = 0; i < out_hdr.pair_count; ++i) {
        Ngp1Entry e{};
        std::memcpy(&e, data + sizeof(Ngp1Header) + i * sizeof(Ngp1Entry), sizeof(Ngp1Entry));
        if (e.l2_w != out_hdr.l2_w || e.l2_h != out_hdr.l2_h ||
            e.l3_w != out_hdr.l3_w || e.l3_h != out_hdr.l3_h) {
            SetErr(err, err_sz, "ngp1_entry_dims_mismatch");
            out_entries.clear();
            return false;
        }
        if (e.l2_flags != kNgp1FrameRaw && e.l2_flags != kNgp1FrameLz4) {
            SetErr(err, err_sz, "ngp1_bad_l2_flags");
            out_entries.clear();
            return false;
        }
        if (has_l3) {
            if (e.l3_flags != kNgp1FrameRaw && e.l3_flags != kNgp1FrameLz4) {
                SetErr(err, err_sz, "ngp1_bad_l3_flags");
                out_entries.clear();
                return false;
            }
            if (e.l3_len == 0U || e.l3_len > l3_raw_exp) {
                SetErr(err, err_sz, "ngp1_bad_l3_len");
                out_entries.clear();
                return false;
            }
        } else if (e.l3_len != 0U) {
            SetErr(err, err_sz, "ngp1_unexpected_l3");
            out_entries.clear();
            return false;
        }
        if (e.l2_len == 0U || e.l2_len > l2_raw_exp) {
            SetErr(err, err_sz, "ngp1_bad_l2_len");
            out_entries.clear();
            return false;
        }
        const uint64_t sum_len = static_cast<uint64_t>(e.l2_len) + static_cast<uint64_t>(e.l3_len);
        if (sum_len != static_cast<uint64_t>(e.pair_bytes)) {
            SetErr(err, err_sz, "ngp1_pair_bytes_mismatch");
            out_entries.clear();
            return false;
        }
        if (static_cast<uint64_t>(e.pair_offset) < prev_end ||
            static_cast<uint64_t>(e.pair_offset) + sum_len > static_cast<uint64_t>(file_size)) {
            SetErr(err, err_sz, "ngp1_offset_oob_or_overlap");
            out_entries.clear();
            return false;
        }
        if (i > 0 && e.timestamp_ms < out_entries[i - 1U].timestamp_ms) {
            SetErr(err, err_sz, "ngp1_non_monotonic_ts");
            out_entries.clear();
            return false;
        }
        prev_end = static_cast<uint64_t>(e.pair_offset) + sum_len;
        out_entries[i] = e;
    }
    return true;
}

Ngp1Reader::~Ngp1Reader() {
    Close();
}

void Ngp1Reader::Close() {
    if (fp_) {
        std::fclose(fp_);
        fp_ = nullptr;
    }
    entries_.clear();
    hdr_ = Ngp1Header{};
    file_size_ = 0U;
    max_pair_bytes_ = 0U;
    cur_pos_ = UINT32_MAX;
}

bool Ngp1Reader::Open(const char* abs_path, bool unbuffered) {
    Close();
    if (!abs_path || abs_path[0] == '\0') {
        SetErr(last_err_, sizeof(last_err_), "ngp1_empty_path");
        return false;
    }
    fp_ = std::fopen(abs_path, "rb");
    if (!fp_) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_open_failed");
        return false;
    }
    if (unbuffered) {
        std::setvbuf(fp_, nullptr, _IONBF, 0);
    } else {
        std::setvbuf(fp_, nullptr, _IOFBF, 8192);
    }
    if (std::fseek(fp_, 0, SEEK_END) != 0) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_seek_end_failed");
        Close();
        return false;
    }
    const long fsz = std::ftell(fp_);
    if (fsz < static_cast<long>(sizeof(Ngp1Header)) || static_cast<uint64_t>(fsz) > kNga1MaxFileBytes) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_bad_filesize");
        Close();
        return false;
    }
    file_size_ = static_cast<uint32_t>(fsz);
    if (std::fseek(fp_, 0, SEEK_SET) != 0) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_seek_start_failed");
        Close();
        return false;
    }
    uint8_t hdr_raw[sizeof(Ngp1Header)]{};
    if (std::fread(hdr_raw, 1, sizeof(hdr_raw), fp_) != sizeof(hdr_raw)) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_read_hdr_failed");
        Close();
        return false;
    }
    Ngp1Header tmp_hdr{};
    std::memcpy(&tmp_hdr, hdr_raw, sizeof(tmp_hdr));
    if (std::memcmp(tmp_hdr.magic, "NGP1", 4) != 0 ||
        tmp_hdr.pair_count == 0U || tmp_hdr.pair_count > kNga1MaxFrames) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_bad_hdr_fields");
        Close();
        return false;
    }
    const size_t meta_bytes = sizeof(Ngp1Header) + static_cast<size_t>(tmp_hdr.pair_count) * sizeof(Ngp1Entry);
    if (meta_bytes > file_size_) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_truncated_meta");
        Close();
        return false;
    }
    std::vector<uint8_t> meta(meta_bytes);
    std::memcpy(meta.data(), hdr_raw, sizeof(hdr_raw));
    const size_t rem = meta_bytes - sizeof(hdr_raw);
    if (rem > 0U && std::fread(meta.data() + sizeof(hdr_raw), 1, rem, fp_) != rem) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_read_table_failed");
        Close();
        return false;
    }
    cur_pos_ = static_cast<uint32_t>(meta_bytes);
    if (!ValidateNgp1Metadata(meta.data(), meta.size(), file_size_, hdr_, entries_, last_err_, sizeof(last_err_))) {
        Close();
        return false;
    }
    max_pair_bytes_ = 0U;
    for (const auto& e : entries_) {
        if (e.pair_bytes > max_pair_bytes_) max_pair_bytes_ = e.pair_bytes;
    }
    last_err_[0] = '\0';
    return true;
}

size_t Ngp1Reader::PairIndexAtTime(uint32_t elapsed_ms) const {
    if (entries_.empty()) return 0U;
    size_t lo = 0U;
    size_t hi = entries_.size();
    while (lo + 1U < hi) {
        const size_t mid = lo + (hi - lo) / 2U;
        if (entries_[mid].timestamp_ms <= elapsed_ms) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

bool Ngp1Reader::ReadPairRaw(size_t idx,
                             uint8_t* dst_pair_buf,
                             size_t dst_cap,
                             uint32_t& out_l2_len,
                             uint32_t& out_l3_len,
                             uint32_t& out_l2_crc,
                             uint32_t& out_l3_crc,
                             Nga1ReadTimings* timings) {
    out_l2_len = 0U;
    out_l3_len = 0U;
    out_l2_crc = 0U;
    out_l3_crc = 0U;
    if (timings) *timings = Nga1ReadTimings{};
    if (!fp_ || idx >= entries_.size() || !dst_pair_buf) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_bad_read_arg");
        return false;
    }
    const auto& e = entries_[idx];
    if (e.pair_bytes > dst_cap) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_pair_buf_small");
        return false;
    }
    if (cur_pos_ != e.pair_offset) {
        const uint64_t ts0 = ReaderNowUs();
        if (std::fseek(fp_, static_cast<long>(e.pair_offset), SEEK_SET) != 0) {
            cur_pos_ = UINT32_MAX;
            SetErr(last_err_, sizeof(last_err_), "ngp1_seek_failed");
            return false;
        }
        cur_pos_ = e.pair_offset;
        if (timings) timings->seek_us = static_cast<uint32_t>(ReaderNowUs() - ts0);
    }
    const uint64_t tr0 = ReaderNowUs();
    const size_t got = std::fread(dst_pair_buf, 1, e.pair_bytes, fp_);
    if (timings) timings->read_us = static_cast<uint32_t>(ReaderNowUs() - tr0);
    if (got != e.pair_bytes) {
        cur_pos_ = UINT32_MAX;
        SetErr(last_err_, sizeof(last_err_), "ngp1_fread_short");
        return false;
    }
    cur_pos_ += e.pair_bytes;
    out_l2_len = e.l2_len;
    out_l3_len = e.l3_len;
    out_l2_crc = e.l2_crc32;
    out_l3_crc = e.l3_crc32;
    return true;
}

bool Ngp1Reader::DecodeLayer(bool is_l3,
                             size_t idx,
                             const uint8_t* comp_ptr,
                             uint32_t comp_len,
                             uint8_t* dst_raw,
                             size_t dst_cap,
                             uint32_t& out_raw_len,
                             uint32_t* out_dec_us) {
    out_raw_len = 0U;
    if (out_dec_us) *out_dec_us = 0U;
    if (idx >= entries_.size() || !comp_ptr || !dst_raw) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_bad_dec_arg");
        return false;
    }
    const auto& e = entries_[idx];
    const uint32_t expected_raw = is_l3 ? hdr_.l3_max_raw_bytes : hdr_.l2_max_raw_bytes;
    const uint16_t flags = is_l3 ? e.l3_flags : e.l2_flags;
    if (expected_raw == 0U || expected_raw > dst_cap) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_raw_buf_small");
        return false;
    }
    const uint64_t t0 = ReaderNowUs();
    if (flags == kNgp1FrameLz4) {
        if (!Nga1DecompressLz4Block(comp_ptr, comp_len, dst_raw, expected_raw)) {
            SetErr(last_err_, sizeof(last_err_), "ngp1_lz4_decode_failed");
            return false;
        }
    } else {
        if (comp_len != expected_raw) {
            SetErr(last_err_, sizeof(last_err_), "ngp1_raw_len_mismatch");
            return false;
        }
        std::memcpy(dst_raw, comp_ptr, comp_len);
    }
    if (out_dec_us) *out_dec_us = static_cast<uint32_t>(ReaderNowUs() - t0);
    out_raw_len = expected_raw;
    return true;
}

bool Ngp1Reader::VerifyLayerCrc(const uint8_t* data, uint32_t len, uint32_t expected_crc, uint32_t* out_crc_us) {
    const uint64_t t0 = ReaderNowUs();
    const uint32_t actual = Nga1Crc32(data, len);
    if (out_crc_us) *out_crc_us = static_cast<uint32_t>(ReaderNowUs() - t0);
    if (actual != expected_crc) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_crc_mismatch");
        return false;
    }
    return true;
}

bool Ngp1Reader::VerifyLayerCrcAndMeta(const uint8_t* data,
                                       uint16_t w,
                                       uint16_t h,
                                       uint32_t expected_crc,
                                       uint32_t* out_row_sigs,
                                       uint16_t& nz_x1,
                                       uint16_t& nz_y1,
                                       uint16_t& nz_x2,
                                       uint16_t& nz_y2,
                                       bool& nz_valid,
                                       uint32_t* out_crc_us) {
    if (!VerifyRgb565A8CrcAndMeta(data, w, h, expected_crc, out_row_sigs,
                                  nz_x1, nz_y1, nz_x2, nz_y2, nz_valid, out_crc_us)) {
        SetErr(last_err_, sizeof(last_err_), "ngp1_crc_mismatch");
        return false;
    }
    return true;
}

} // namespace deskbot
