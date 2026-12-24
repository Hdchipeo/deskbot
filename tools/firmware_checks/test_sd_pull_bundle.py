"""Host-side C++ test verifying DeskbotCloudBridge POSIX ustar header parsing & sandbox checks."""

from pathlib import Path
import io
import subprocess
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SRC = (
    ROOT
    / "firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_cloud_bridge.cc"
).read_text(encoding="utf-8")

helper_start = SRC.index("bool TarIsZeroBlock(")
helper_end = SRC.index("} // namespace", helper_start)
tar_helpers = SRC[helper_start:helper_end]

HARNESS = (
    r"""
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

"""
    + tar_helpers
    + r"""

static bool CheckMemberAllowed(const uint8_t hdr[512], uint64_t& out_size, std::string& out_path) {
    if (std::memcmp(hdr + 257, "ustar", 5) != 0 || !TarVerifyChecksum(hdr)) return false;
    if (!TarParseOctal(hdr + 124, 12, out_size)) return false;
    char rel[260]{};
    if (!TarBuildEntryPath(hdr, rel, sizeof(rel))) return false;
    if (std::strstr(rel, "..") != nullptr || rel[0] == '/') return false;
    if (std::strncmp(rel, "sounds/", 7) != 0) return false;
    char typeflag = static_cast<char>(hdr[156]);
    if (typeflag != '0' && typeflag != '\0') return false;
    out_path = rel;
    return true;
}

int main(int argc, char** argv) {
    assert(argc == 4);
    auto read_hdr = [](const char* path, uint8_t hdr[512]) {
        FILE* fp = std::fopen(path, "rb");
        assert(fp != nullptr);
        assert(std::fread(hdr, 1, 512, fp) == 512);
        std::fclose(fp);
    };

    uint8_t hdr[512]{};
    uint64_t sz = 0;
    std::string p;

    read_hdr(argv[1], hdr);
    assert(CheckMemberAllowed(hdr, sz, p));
    assert(p == "sounds/alarms/apple_reflection_glow.ogg");
    assert(sz == 11);

    // Corrupted checksum must fail
    hdr[10] ^= 0xFF;
    assert(!TarVerifyChecksum(hdr));

    // Path traversal must fail
    read_hdr(argv[2], hdr);
    assert(!CheckMemberAllowed(hdr, sz, p));

    // Non-sounds/ path must fail
    read_hdr(argv[3], hdr);
    assert(!CheckMemberAllowed(hdr, sz, p));

    std::puts("PASS test_sd_pull_bundle");
    return 0;
}
"""
)


def make_tar(path: Path, member_name: str, payload: bytes) -> None:
    with tarfile.open(path, "w", format=tarfile.USTAR_FORMAT) as tf:
        ti = tarfile.TarInfo(name=member_name)
        ti.size = len(payload)
        ti.mtime = 0
        tf.addfile(ti, io.BytesIO(payload))


with tempfile.TemporaryDirectory() as td:
    tmp = Path(td)
    good = tmp / "good.tar"
    trav = tmp / "trav.tar"
    outside = tmp / "outside.tar"
    make_tar(good, "sounds/alarms/apple_reflection_glow.ogg", b"hello_world")
    make_tar(trav, "sounds/../deskbot.json", b"{}")
    make_tar(outside, "firmware/update.bin", b"bad")

    cpp = tmp / "check.cpp"
    exe = tmp / "check"
    cpp.write_text(HARNESS, encoding="utf-8")
    subprocess.run(["c++", "-std=c++17", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe), str(good), str(trav), str(outside)], check=True)
