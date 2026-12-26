#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace deskbot {

constexpr size_t kV2PilotFileCount = 11U;
constexpr size_t kV2PilotPairFileCount = 9U;
constexpr size_t kV2Approved6FileCount = 21U;
constexpr size_t kV2PilotMaxSingleFileBytes = 12U * 1024U * 1024U; // Largest file is art_l2.nga (~8.38 MB)
constexpr size_t kV2Approved6MaxTotalBytes = 16U * 1024U * 1024U; // Hard cap for 21-file approved6 (~10.25 MB)
constexpr size_t kV2PilotMaxSumsBytes = 8192U;
constexpr uint64_t kV2PilotMinFreeSdBytes = 40ULL * 1024ULL * 1024ULL; // 40 MiB headroom

// Exact allowlist + compile-time trusted SHA-256 digests for `rev5-pilot-v1` (11 extracted files).
// Zero ZIP extraction on ESP32; zero writes outside /sdcard/media/v2_pilot{,_stage}.
struct PilotTrustedEntry {
    const char* name;
    const char* trusted_sha256;
};

inline constexpr PilotTrustedEntry kV2PilotTrustedFiles[kV2PilotFileCount] = {
    {"manifest.json", "01ee76df63dba9661ba6fe93f6add094b4458779ddd45a0d819668b26ec2f57f"},
    {"art_l2.nga",    "6c37198af3854fda609b3608addbffc459b3b927753c8f837c6765fb02d55f0a"},
    {"art_l2.bin",    "9d39e6428567d5ee079aa42343549707956c2b587f7749621d5a5462d63a4ef7"},
    {"art_l3.nga",    "ee822cdfd190ede1b64e30c6f8e372ba87a04037a5e3518b1559a03b39592bd4"},
    {"art_l3.bin",    "61658bdf5e81530bb495e756ae5cbd4b17161179f4392cb9680fac91e3a01147"},
    {"cof_l2.nga",    "29a10309b88f6e4fc93d49971766a25db94bbd940e9adfa58614bca63fce5a7c"},
    {"cof_l2.bin",    "b02e935d618fef8948d860e27ddf4a14736536bd827b6c28287050440677a610"},
    {"cof_l3.nga",    "1e8e7c17e987650f948224af2f1a4d8f3a9f2d2c9d26c255665cb71076e8d385"},
    {"cof_l3.bin",    "881940749e71cdb4b524c24a8be49944db66a7a766ce9e2328c6ee0e5fb00b23"},
    {"wrk_l2.nga",    "4c296429e398ca5c5ad8679a83a94e08d34193aea54f3c8e6b5127df83de598e"},
    {"wrk_l2.bin",    "9cef17eae54ab3bfc81ceca61ed39cda40b187ad2df2daf2665959546dbe52fb"},
};

// Exact allowlist + compile-time trusted SHA-256 digests for Rev.9 LZ4-HC9 pilot pack (11 files).
// Staged separately into /sdcard/media/v2_pilot_lz4{,_stage}; NEVER overwrites RAW /sdcard/media/v2_pilot.
inline constexpr PilotTrustedEntry kV2PilotLz4TrustedFiles[kV2PilotFileCount] = {
    {"manifest.json", "01ee76df63dba9661ba6fe93f6add094b4458779ddd45a0d819668b26ec2f57f"},
    {"art_l2.nga",    "9e4b42af05d7ade2e90dfae006e8f84c4da7b195ebf8e1af8d4cb25298ca3220"},
    {"art_l2.bin",    "9d39e6428567d5ee079aa42343549707956c2b587f7749621d5a5462d63a4ef7"},
    {"art_l3.nga",    "3c1d06096afb8e7ee92c81c2148809b5a6048bdd4fd772f91b65ad9be9db325a"},
    {"art_l3.bin",    "61658bdf5e81530bb495e756ae5cbd4b17161179f4392cb9680fac91e3a01147"},
    {"cof_l2.nga",    "531536ef36c5605d40f962df945e4ef924609ec51f576994b72040bc6db460f2"},
    {"cof_l2.bin",    "b02e935d618fef8948d860e27ddf4a14736536bd827b6c28287050440677a610"},
    {"cof_l3.nga",    "cc16387d126226479219e92a8a9741956b18e26df5ba462a79d6647361eb71cf"},
    {"cof_l3.bin",    "881940749e71cdb4b524c24a8be49944db66a7a766ce9e2328c6ee0e5fb00b23"},
    {"wrk_l2.nga",    "6a2ee78cd3e983c10bdbc4778a6de81aa6a116ee3a93ecc00a683551fd41433b"},
    {"wrk_l2.bin",    "9cef17eae54ab3bfc81ceca61ed39cda40b187ad2df2daf2665959546dbe52fb"},
};

// Exact allowlist + compile-time trusted SHA-256 digests for Rev.12-C sequential paired NGP1 pack (9 files).
// Staged separately into /sdcard/media/v2_pilot_pair{,_stage}; NEVER overwrites RAW or LZ4 packs.
inline constexpr PilotTrustedEntry kV2PilotPairTrustedFiles[kV2PilotPairFileCount] = {
    {"manifest.json", "a00dda8d8d78d3de40d7fdc8625e450b65426f790ab86df10325df086c6bfdc1"},
    {"art_pair.ngp",  "8e3657cc3af2d623c908836642f100947d5f76fc9dd88701e6f4dae41bc92dc8"},
    {"art_l2.bin",    "9d39e6428567d5ee079aa42343549707956c2b587f7749621d5a5462d63a4ef7"},
    {"art_l3.bin",    "61658bdf5e81530bb495e756ae5cbd4b17161179f4392cb9680fac91e3a01147"},
    {"cof_pair.ngp",  "6523399aa584101d63fec650b7fbe9d3af1f36d2709d060a6d884337c1bb7433"},
    {"cof_l2.bin",    "b02e935d618fef8948d860e27ddf4a14736536bd827b6c28287050440677a610"},
    {"cof_l3.bin",    "881940749e71cdb4b524c24a8be49944db66a7a766ce9e2328c6ee0e5fb00b23"},
    {"wrk_pair.ngp",  "053f2f460a6015308cd77f2149824790d9e387cb8d329b17131472e0185bc07b"},
    {"wrk_l2.bin",    "9cef17eae54ab3bfc81ceca61ed39cda40b187ad2df2daf2665959546dbe52fb"},
};

inline constexpr const char* kV2PilotPairAllowlist[kV2PilotPairFileCount] = {
    "manifest.json",
    "art_pair.ngp",
    "art_l2.bin",
    "art_l3.bin",
    "cof_pair.ngp",
    "cof_l2.bin",
    "cof_l3.bin",
    "wrk_pair.ngp",
    "wrk_l2.bin",
};

// Exact allowlist + compile-time trusted SHA-256 digests for U2/P7b `u2-approved6-v1` (21 files, ~10.25 MB).
// Strictly ONLY the 6 approved signature scenes & 14 approved props (zero review_required assets).
// Staged separately into /sdcard/media/v2_approved6{,_stage,_prev}; NEVER overwrites Library50 or pilot packs.
inline constexpr PilotTrustedEntry kV2Approved6TrustedFiles[kV2Approved6FileCount] = {
    {"manifest.json", "60732ab3c2c90c2fb3033b6916cd94965cba2763aebf81cb8207020afc34fe01"},
    {"art_pair.ngp",  "46ac85f3c121f0af12919da0c042565e22560f13a451112753993c75e0686576"},
    {"bed_pair.ngp",  "1324219897ab1fcb2a5341394c0936e06cdf56a9d126c17359f5990f477c6223"},
    {"cod_pair.ngp",  "7bdd210e6e06f3258a42d610482dec751656b06c1df25cc2e6ee76735cbfda38"},
    {"cof_pair.ngp",  "3d3ca091291dbbe9a6a31a731a2c5c25451a2a21f866b8b17e6edb7c8f21b0c1"},
    {"wat_pair.ngp",  "a5161e93d87ec42d1af5343b55fbae914de02f79b6b0ab9d0d10d6a2029acd3a"},
    {"wrk_pair.ngp",  "45429697c760d2abab558238907b13dc1c14612c8780af6f061ea3c54629f161"},
    {"p001.bin",      "137831813363e54309e3994c3142cd1290ea08eb031906f75611f198aad49d1b"},
    {"p002.bin",      "cc65c2d47c3f1f97ff6948019a820e6f7f2493c07e119b97cfba612ca60469fd"},
    {"p011.bin",      "86d26e632a9618d7d0f11e6212cb7b897a0c1aa5a46cdf45643a8d780e7dbf19"},
    {"p012.bin",      "e83492da76efa594bbb6c2122034a7e686b78f71266a7de32284ae5fa623d4a9"},
    {"p014.bin",      "a8060364bbcef84a92fa640305031c7e394df8b12bac0347568a596a0f7984c2"},
    {"p015.bin",      "b8af6e03a3e681e1c6e72bc5294d06cd2db136b37c63a3ad848cf9bfa315e799"},
    {"p021.bin",      "33ab370211a5a91d048cb310910924df00fea56e4df05eeb9ab6fc76b431e4c9"},
    {"p035.bin",      "21d2ba5589ae8e955db8e4de720bed8b9cafa7ddb6c0301d6c61b90bae588618"},
    {"p042.bin",      "dec5bcac94828859046c53a2597c15591599f0c16ae08d5bdf27bbbb21e9365f"},
    {"p044.bin",      "ac8096215d3153b315f6034773de9078872d02095da1886d08c1f1524325bf64"},
    {"p045.bin",      "cd24fe84da1d1320ec3a61da213fc68d56f54bae11e3dfd21864fdc101a87f0f"},
    {"p062.bin",      "55c0de9f254452ea5a62e82cd2fdd802a178e1d0cafbdac99346f335a189b691"},
    {"p080.bin",      "2bf84964738a7794fc8df4973eca4669e04d43c49e81a86a7c44e041eb23e4ca"},
    {"p089.bin",      "d341a7ce1ead4ccc4f4e85d4ff404d2fc2844a1151d7e4681acd17525fc6c387"},
};

inline constexpr const char* kV2Approved6Allowlist[kV2Approved6FileCount] = {
    "manifest.json",
    "art_pair.ngp",
    "bed_pair.ngp",
    "cod_pair.ngp",
    "cof_pair.ngp",
    "wat_pair.ngp",
    "wrk_pair.ngp",
    "p001.bin",
    "p002.bin",
    "p011.bin",
    "p012.bin",
    "p014.bin",
    "p015.bin",
    "p021.bin",
    "p035.bin",
    "p042.bin",
    "p044.bin",
    "p045.bin",
    "p062.bin",
    "p080.bin",
    "p089.bin",
};

inline constexpr const char* kV2PilotAllowlist[kV2PilotFileCount] = {
    "manifest.json",
    "art_l2.nga",
    "art_l2.bin",
    "art_l3.nga",
    "art_l3.bin",
    "cof_l2.nga",
    "cof_l2.bin",
    "cof_l3.nga",
    "cof_l3.bin",
    "wrk_l2.nga",
    "wrk_l2.bin",
};

struct PilotFileHash {
    const char* name = nullptr;
    char sha256[65]{};
    bool present = false;
};

namespace detail {

inline bool ParseIpv4Octets(const char* host, size_t len, uint8_t out[4]) {
    size_t idx = 0;
    size_t i = 0;
    while (idx < 4U) {
        if (i >= len || !std::isdigit(static_cast<unsigned char>(host[i]))) return false;
        unsigned val = 0;
        size_t digits = 0;
        while (i < len && std::isdigit(static_cast<unsigned char>(host[i]))) {
            val = val * 10U + static_cast<unsigned>(host[i] - '0');
            ++digits;
            ++i;
            if (digits > 3U || val > 255U) return false;
        }
        // Reject ambiguous leading zeros like 01.02.03.04
        if (digits > 1U && host[i - digits] == '0') return false;
        out[idx++] = static_cast<uint8_t>(val);
        if (idx < 4U) {
            if (i >= len || host[i] != '.') return false;
            ++i;
        }
    }
    return i == len;
}

inline bool IsPrivateRfc1918Ipv4(const uint8_t ip[4]) {
    if (ip[0] == 10U) return true;
    if (ip[0] == 192U && ip[1] == 168U) return true;
    if (ip[0] == 172U && ip[1] >= 16U && ip[1] <= 31U) return true;
    return false;
}

inline bool IsHexChar(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

inline char LowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

inline int FindPilotAllowlistIndex(const char* name,
                                   const char* const* allowlist = kV2PilotAllowlist,
                                   size_t count = kV2PilotFileCount) {
    if (!name || !allowlist) return -1;
    for (size_t i = 0; i < count; ++i) {
        if (std::strcmp(name, allowlist[i]) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace detail

// Accepts ONLY `https://...` or private RFC1918 LAN `http://...` base URLs.
// Rejects public plain HTTP, loopback, file://, traversal, queries, fragments, control chars, or trailing slash.
inline bool ValidatePilotBaseUrl(const char* raw_url, char* out_clean, size_t out_sz) {
    if (!raw_url || !out_clean || out_sz < 16U) return false;
    size_t len = std::strlen(raw_url);
    while (len > 0U && raw_url[len - 1U] == '/') {
        --len;
    }
    if (len == 0U || len > 192U || len >= out_sz) return false;

    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(raw_url[i]);
        if (c <= 0x20U || c >= 0x7FU || c == '\\' || c == '?' || c == '#' || c == '"' || c == '\'') {
            return false;
        }
        if (i + 1U < len && raw_url[i] == '.' && raw_url[i + 1U] == '.') {
            return false;
        }
    }

    bool is_https = false;
    size_t scheme_len = 0U;
    if (len > 8U && std::strncmp(raw_url, "https://", 8U) == 0) {
        is_https = true;
        scheme_len = 8U;
    } else if (len > 7U && std::strncmp(raw_url, "http://", 7U) == 0) {
        is_https = false;
        scheme_len = 7U;
    } else {
        return false;
    }

    // Isolate authority (`host[:port]`)
    size_t auth_end = scheme_len;
    while (auth_end < len && raw_url[auth_end] != '/') {
        if (raw_url[auth_end] == '@') return false; // Disallow embedded credentials
        ++auth_end;
    }
    if (auth_end == scheme_len) return false;

    size_t host_end = scheme_len;
    while (host_end < auth_end && raw_url[host_end] != ':') {
        ++host_end;
    }
    const char* host = raw_url + scheme_len;
    const size_t host_len = host_end - scheme_len;
    if (host_len == 0U) return false;

    // Validate optional numeric port
    if (host_end < auth_end) {
        size_t p = host_end + 1U;
        if (p >= auth_end) return false;
        unsigned port = 0;
        while (p < auth_end) {
            if (!std::isdigit(static_cast<unsigned char>(raw_url[p]))) return false;
            port = port * 10U + static_cast<unsigned>(raw_url[p] - '0');
            if (port > 65535U) return false;
            ++p;
        }
        if (port == 0U) return false;
    }

    if (!is_https) {
        uint8_t ip[4]{};
        if (!detail::ParseIpv4Octets(host, host_len, ip) || !detail::IsPrivateRfc1918Ipv4(ip)) {
            return false;
        }
    } else {
        // Basic hostname sanity (no empty labels / leading dot)
        if (host[0] == '.' || host[host_len - 1U] == '.') return false;
    }

    std::memcpy(out_clean, raw_url, len);
    out_clean[len] = '\0';
    return true;
}

// Strictly parses `SHA256SUMS` and requires exact N/N allowlisted pilot entries with no extras or duplicates.
inline bool ParseAndVerifyPilotSha256SumsN(const char* text,
                                           size_t len,
                                           const char* const* allowlist,
                                           size_t expected_count,
                                           const PilotTrustedEntry* trusted_files,
                                           PilotFileHash* out,
                                           char* err,
                                           size_t err_sz) {
    if (!trusted_files || !allowlist || expected_count == 0U) return false;
    auto set_err = [&](const char* msg) {
        if (err && err_sz > 0U) {
            std::snprintf(err, err_sz, "%s", msg);
        }
    };
    if (!text || len == 0U || len > kV2PilotMaxSumsBytes || !out) {
        set_err("sums_size_invalid");
        return false;
    }
    for (size_t i = 0; i < expected_count; ++i) {
        out[i] = PilotFileHash{};
        out[i].name = allowlist[i];
    }

    size_t pos = 0U;
    size_t parsed_count = 0U;
    while (pos < len) {
        size_t line_end = pos;
        while (line_end < len && text[line_end] != '\n' && text[line_end] != '\r') {
            ++line_end;
        }
        size_t next_pos = line_end;
        while (next_pos < len && (text[next_pos] == '\n' || text[next_pos] == '\r')) {
            ++next_pos;
        }
        if (line_end > pos) {
            const char* line = text + pos;
            const size_t l_len = line_end - pos;
            if (l_len < 66U) {
                set_err("sums_line_too_short");
                return false;
            }
            char hex[65]{};
            for (size_t i = 0; i < 64U; ++i) {
                if (!detail::IsHexChar(line[i])) {
                    set_err("sums_bad_hex");
                    return false;
                }
                hex[i] = detail::LowerAscii(line[i]);
            }
            size_t fn = 64U;
            if (line[fn] != ' ' && line[fn] != '\t') {
                set_err("sums_missing_sep");
                return false;
            }
            while (fn < l_len && (line[fn] == ' ' || line[fn] == '\t')) ++fn;
            if (fn < l_len && line[fn] == '*') ++fn;
            if (fn >= l_len) {
                set_err("sums_missing_filename");
                return false;
            }
            size_t fn_end = l_len;
            while (fn_end > fn && (line[fn_end - 1U] == ' ' || line[fn_end - 1U] == '\t')) {
                --fn_end;
            }
            const size_t name_len = fn_end - fn;
            if (name_len == 0U || name_len >= 48U) {
                set_err("sums_bad_filename");
                return false;
            }
            char name[48]{};
            std::memcpy(name, line + fn, name_len);
            name[name_len] = '\0';
            if (std::strchr(name, '/') != nullptr || std::strchr(name, '\\') != nullptr ||
                std::strstr(name, "..") != nullptr) {
                set_err("sums_unsafe_filename");
                return false;
            }
            const int idx = detail::FindPilotAllowlistIndex(name, allowlist, expected_count);
            if (idx < 0) {
                set_err("sums_unexpected_file");
                return false;
            }
            if (out[idx].present) {
                set_err("sums_duplicate_file");
                return false;
            }
            if (std::strcmp(hex, trusted_files[idx].trusted_sha256) != 0) {
                set_err("sums_untrusted_hash");
                return false;
            }
            std::memcpy(out[idx].sha256, hex, 65U);
            out[idx].present = true;
            ++parsed_count;
        }
        pos = next_pos;
    }

    if (parsed_count != expected_count) {
        set_err("sums_incomplete_count");
        return false;
    }
    return true;
}

inline bool ParseAndVerifyPilotSha256Sums(const char* text,
                                          size_t len,
                                          PilotFileHash out[kV2PilotFileCount],
                                          char* err,
                                          size_t err_sz,
                                          const PilotTrustedEntry* trusted_files = kV2PilotTrustedFiles) {
    return ParseAndVerifyPilotSha256SumsN(text, len, kV2PilotAllowlist, kV2PilotFileCount,
                                           trusted_files ? trusted_files : kV2PilotTrustedFiles,
                                           out, err, err_sz);
}

} // namespace deskbot
