#pragma once

#include "deskbot_graphics_v2_types.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace deskbot {

#pragma pack(push, 1)
struct Nga1Header {
    char     magic[4];
    uint16_t version;
    uint16_t flags;
    uint16_t frame_count;
    uint16_t canvas_w;
    uint16_t canvas_h;
    uint16_t pivot_x_q8;
    uint16_t pivot_y_q8;
    uint32_t timebase_ms;
    uint32_t header_crc32;
};

struct Nga1Entry {
    uint32_t timestamp_ms;
    uint32_t duration_ms;
    uint16_t rect_x;
    uint16_t rect_y;
    uint16_t rect_w;
    uint16_t rect_h;
    uint32_t stride;
    uint32_t data_offset;
    uint32_t data_length;
    uint16_t color_format;
    uint16_t flags;
    uint32_t frame_crc32;
};
#pragma pack(pop)

static_assert(sizeof(Nga1Header) == 26U, "Nga1Header must match 26-byte wire format");
static_assert(sizeof(Nga1Entry) == 36U, "Nga1Entry must match 36-byte wire format");

constexpr uint16_t kNga1Version = 1U;
constexpr uint16_t kNga1FlagRawSequential = 0x0001U;
constexpr uint16_t kNga1FlagAllowLz4 = 0x0002U;
constexpr uint16_t kNga1FrameFlagRaw = 0x0000U;
constexpr uint16_t kNga1FrameFlagLz4 = 0x0001U;
constexpr uint16_t kNga1ColorFormatRgb565A8 = 0x0014U;
constexpr uint16_t kNga1MaxFrames = 2048U;
constexpr uint16_t kNga1MaxCanvasDim = 466U;
constexpr uint32_t kNga1MaxFrameBytes = 260U * 260U * 3U; // Tight cropped pilot ceiling (202,800 B)
constexpr uint32_t kNga1MaxFileBytes = 32U * 1024U * 1024U;

struct LvglBinHeaderInfo {
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t stride = 0;
    uint8_t  cf = 0;
    uint32_t payload_bytes = 0;
};

struct Nga1ReadTimings {
    uint32_t seek_us = 0;
    uint32_t read_us = 0;
    uint32_t dec_us = 0;
    uint32_t crc_us = 0;
};

// Zero-alloc, bounds-checked standard LZ4 block decompressor.
// Returns true ONLY when the entire input stream decodes to exactly `dst_len` bytes.
bool Nga1DecompressLz4Block(const uint8_t* src, size_t src_len, uint8_t* dst, size_t dst_len);

// Bit-by-bit software reference CRC32 (IEEE 802.3 / zlib compatible).
uint32_t Nga1Crc32Soft(const uint8_t* data, size_t len, uint32_t seed = 0U);
// Uses ESP32-S3 ROM table-accelerated esp_rom_crc32_le() on ESP_PLATFORM, soft ref on host.
uint32_t Nga1Crc32(const uint8_t* data, size_t len, uint32_t seed = 0U);
// Verifies Nga1Crc32 matches Nga1Crc32Soft & standard vectors (0xCBF43926, incremental, 256B ramp).
bool VerifyNga1Crc32SelfTest();

// Fused row-wise IEEE CRC-32 verify (via GF(2) combine) + optional row signatures + L1-hot A8 bbox.
// Matches Nga1Crc32Soft(data, w*h*3) and ComputeAlphaOpaqueBbox(data + w*h*2, w, h, ...) bit-for-bit.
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
                              uint32_t* out_crc_us = nullptr);

// Strictly rejects absolute paths, '..', '\\', NUL, or empty/overlong relative asset names.
bool ValidateSafeAssetName(const char* rel_name);
bool JoinSafeRootPath(const char* root_dir, const char* rel_name, char* out, size_t out_sz);

// Strict LVGL 9.5 RGB565A8 binary header check (rejects mismatched stride that LVGL ignores).
bool ValidateLvglRgb565A8Bin(const uint8_t* bytes, size_t size, LvglBinHeaderInfo& out, char* err, size_t err_sz);

// Validates in-memory NGA1 header & index table (overflow-safe, CRC32, even CO5300 rects, non-overlap).
bool ValidateNga1Metadata(const uint8_t* data,
                          size_t size,
                          size_t file_size,
                          Nga1Header& out_hdr,
                          std::vector<Nga1Entry>& out_entries,
                          char* err,
                          size_t err_sz);

// Strict read-only NGA1 file reader with bounded index memory and per-frame CRC32 validation.
class Nga1Reader {
public:
    Nga1Reader() = default;
    ~Nga1Reader();

    Nga1Reader(const Nga1Reader&) = delete;
    Nga1Reader& operator=(const Nga1Reader&) = delete;

    bool Open(const char* abs_path, bool unbuffered = false);
    void Close();

    bool IsOpen() const { return fp_ != nullptr; }
    const Nga1Header& Header() const { return hdr_; }
    const Nga1Entry& Entry(size_t idx) const { return entries_[idx]; }
    size_t FrameCount() const { return entries_.size(); }
    uint32_t MaxFrameBytes() const { return max_frame_bytes_; }
    uint32_t MaxCompressedBytes() const { return max_compressed_bytes_; }
    bool IsFrameCompressed(size_t idx) const { return idx < entries_.size() && entries_[idx].flags == kNga1FrameFlagLz4; }
    uint32_t FrameDecodedBytes(size_t idx) const {
        return (idx < entries_.size())
                   ? (static_cast<uint32_t>(entries_[idx].rect_w) * static_cast<uint32_t>(entries_[idx].rect_h) * 3U)
                   : 0U;
    }
    const char* LastError() const { return last_err_; }

    // Finds active frame index for `elapsed_ms` (clamped at last frame for non-loop clips).
    size_t FrameIndexAtTime(uint32_t elapsed_ms) const;

    // Reads frame payload into caller-owned buffer WITHOUT running CRC/decompress (allows unlocking SD mutex early).
    bool ReadFrameRaw(size_t idx,
                      uint8_t* dst,
                      size_t dst_cap,
                      uint32_t& out_len,
                      uint32_t& out_expected_crc,
                      Nga1ReadTimings* timings = nullptr);

    // Decompresses a standard LZ4 block frame into caller-owned raw buffer (safe outside SD I/O mutex).
    bool DecodeFrameLz4(size_t idx,
                        const uint8_t* comp_src,
                        uint32_t comp_len,
                        uint8_t* dst_raw,
                        size_t dst_cap,
                        uint32_t& out_raw_len,
                        uint32_t* out_dec_us = nullptr);

    // Computes and verifies CRC32 on a caller-owned decoded buffer (safe outside SD I/O mutex).
    bool VerifyFrameCrc(const uint8_t* data, uint32_t len, uint32_t expected_crc, uint32_t* out_crc_us = nullptr);

    // Reads, optionally decompresses, & CRC32-verifies frame payload into caller-owned pre-allocated buffer.
    bool ReadFramePayload(size_t idx,
                          uint8_t* dst,
                          size_t dst_cap,
                          uint32_t& out_len,
                          Nga1ReadTimings* timings = nullptr);

private:
    FILE*                  fp_ = nullptr;
    Nga1Header             hdr_{};
    std::vector<Nga1Entry> entries_{};
    uint32_t               file_size_ = 0;
    uint32_t               max_frame_bytes_ = 0;
    uint32_t               max_compressed_bytes_ = 0;
    uint32_t               cur_pos_ = UINT32_MAX;
    char                   last_err_[96]{};
};

// Loads minimal validated scene catalog & revision metadata from `manifest.json` in pilot SD bundle.
struct NgaPackManifest {
    static constexpr size_t kMaxScenes = 6U;
    uint32_t        schema_version = 0;
    uint32_t        min_firmware_build = 0;
    char            pack_revision[32]{};
    V2SceneTimeline scenes[kMaxScenes]{};
    uint8_t         scene_count = 0;
    bool LoadFromFile(const char* manifest_abs_path, char* err, size_t err_sz);
};

// ==============================================================================
// Rev.12-C Sequential Paired L2+L3 Format (NGP1)
// Single contiguous [L2 payload][L3 payload] read per frame pair eliminates
// interleaved seeks and L2-vs-L3 ext_io_mutex_ contention while preserving LZ4 + CRC32.
// ==============================================================================
#pragma pack(push, 1)
struct Ngp1Header {
    char     magic[4];
    uint16_t version;
    uint16_t flags;
    uint16_t pair_count;
    uint16_t l2_w;
    uint16_t l2_h;
    uint16_t l3_w;
    uint16_t l3_h;
    uint32_t timebase_ms;
    uint32_t duration_ms;
    uint32_t l2_max_raw_bytes;
    uint32_t l3_max_raw_bytes;
    uint32_t header_crc32;
};

struct Ngp1Entry {
    uint32_t timestamp_ms;
    uint32_t duration_ms;
    uint32_t pair_offset;
    uint32_t pair_bytes;
    uint32_t l2_len;
    uint16_t l2_flags;
    uint16_t l3_flags;
    uint32_t l2_crc32;
    uint32_t l3_len;
    uint32_t l3_crc32;
    uint16_t l2_w;
    uint16_t l2_h;
    uint16_t l3_w;
    uint16_t l3_h;
    uint32_t reserved;
};
#pragma pack(pop)

static_assert(sizeof(Ngp1Header) == 38U, "Ngp1Header must match 38-byte wire format");
static_assert(sizeof(Ngp1Entry) == 48U, "Ngp1Entry must match 48-byte wire format");

constexpr uint16_t kNgp1Version = 1U;
constexpr uint16_t kNgp1FlagAllowLz4 = 0x0002U;
constexpr uint16_t kNgp1FrameRaw = 0U;
constexpr uint16_t kNgp1FrameLz4 = 1U;

bool ValidateNgp1Metadata(const uint8_t* data,
                          size_t size,
                          size_t file_size,
                          Ngp1Header& out_hdr,
                          std::vector<Ngp1Entry>& out_entries,
                          char* err,
                          size_t err_sz);

class Ngp1Reader {
public:
    Ngp1Reader() = default;
    ~Ngp1Reader();

    Ngp1Reader(const Ngp1Reader&) = delete;
    Ngp1Reader& operator=(const Ngp1Reader&) = delete;

    bool Open(const char* abs_path, bool unbuffered = false);
    void Close();

    bool IsOpen() const { return fp_ != nullptr; }
    const Ngp1Header& Header() const { return hdr_; }
    const Ngp1Entry& Entry(size_t idx) const { return entries_[idx]; }
    size_t PairCount() const { return entries_.size(); }
    bool HasL3() const { return hdr_.l3_w > 0U && hdr_.l3_h > 0U && hdr_.l3_max_raw_bytes > 0U; }
    uint32_t MaxPairBytes() const { return max_pair_bytes_; }
    const char* LastError() const { return last_err_; }

    size_t PairIndexAtTime(uint32_t elapsed_ms) const;

    // Reads contiguous [L2][L3] pair payload in a SINGLE fread (skips fseek when sequential).
    bool ReadPairRaw(size_t idx,
                     uint8_t* dst_pair_buf,
                     size_t dst_cap,
                     uint32_t& out_l2_len,
                     uint32_t& out_l3_len,
                     uint32_t& out_l2_crc,
                     uint32_t& out_l3_crc,
                     Nga1ReadTimings* timings = nullptr);

    // Decodes one layer (RAW copy or LZ4 block) outside ext_io_mutex_.
    bool DecodeLayer(bool is_l3,
                     size_t idx,
                     const uint8_t* comp_ptr,
                     uint32_t comp_len,
                     uint8_t* dst_raw,
                     size_t dst_cap,
                     uint32_t& out_raw_len,
                     uint32_t* out_dec_us = nullptr);

    bool VerifyLayerCrc(const uint8_t* data, uint32_t len, uint32_t expected_crc, uint32_t* out_crc_us = nullptr);
    bool VerifyLayerCrcAndMeta(const uint8_t* data,
                               uint16_t w,
                               uint16_t h,
                               uint32_t expected_crc,
                               uint32_t* out_row_sigs,
                               uint16_t& nz_x1,
                               uint16_t& nz_y1,
                               uint16_t& nz_x2,
                               uint16_t& nz_y2,
                               bool& nz_valid,
                               uint32_t* out_crc_us = nullptr);

private:
    FILE*                  fp_ = nullptr;
    Ngp1Header             hdr_{};
    std::vector<Ngp1Entry> entries_{};
    uint32_t               file_size_ = 0;
    uint32_t               max_pair_bytes_ = 0;
    uint32_t               cur_pos_ = UINT32_MAX;
    char                   last_err_[96]{};
};

} // namespace deskbot
