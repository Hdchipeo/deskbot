#!/usr/bin/env python3
"""Compare bounded SD Opus streaming against continuous host decoding."""
import argparse
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIRMWARE = ROOT / "firmware/xiaozhi-esp32/main"
BOARD = FIRMWARE / "boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot"
DEMUX = FIRMWARE / "audio/demuxer"

SOURCE = r'''
#include "deskbot_ogg_input.h"
#include <opus.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <vector>

constexpr size_t kCapacity = 8192;
constexpr size_t kMaxPacketSamples = 2880;
using Result = deskbot_fw::OggInput::Result;

struct Decoder {
    std::unique_ptr<OpusDecoder, decltype(&opus_decoder_destroy)>
        codec{opus_decoder_create(24000, 1, nullptr), opus_decoder_destroy};
    std::array<int16_t, kMaxPacketSamples> pcm{};
    size_t Decode(const uint8_t* bytes, size_t size) {
        assert(codec);
        const auto count = opus_decode(codec.get(), bytes, size, pcm.data(), pcm.size(), 0);
        assert(count > 0);
        return static_cast<size_t>(count);
    }
};

std::vector<int16_t> DecodeReference(const std::vector<uint8_t>& bytes) {
    OggDemuxer demux;
    Decoder decoder;
    std::vector<int16_t> expected;
    demux.OnPacket([&](const uint8_t* data, int, int, size_t len) {
        const size_t count = decoder.Decode(data, len);
        expected.insert(expected.end(), decoder.pcm.begin(), decoder.pcm.begin() + count);
    });
    assert(demux.Process(bytes.data(), bytes.size()) == bytes.size());
    assert(demux.Finish() && !expected.empty());
    return expected;
}

void CheckStream(const std::vector<uint8_t>& bytes, const std::vector<int16_t>& expected,
                 size_t chunk, unsigned repeats) {
    std::unique_ptr<FILE, decltype(&std::fclose)> file(std::tmpfile(), std::fclose);
    assert(file && std::fwrite(bytes.data(), 1, bytes.size(), file.get()) == bytes.size());
    std::rewind(file.get());
    std::vector<uint8_t> buffer(chunk);
    OggDemuxer demux;
    deskbot_fw::OggInput input;
    Decoder decoder;
    std::deque<int16_t> ring;
    size_t budget = 0;
    size_t samples = 0;
    demux.OnPacket([&](const uint8_t* data, int, int, size_t len) {
        assert(budget > 0);
        --budget;
        assert(kCapacity - ring.size() >= kMaxPacketSamples);
        const size_t count = decoder.Decode(data, len);
        ring.insert(ring.end(), decoder.pcm.begin(), decoder.pcm.begin() + count);
    });
    bool ended = false;
    unsigned completed = 0;
    while (!ended || !ring.empty()) {
        if (!ended && ring.size() < 480) {
            while (!ended && kCapacity - ring.size() >= kMaxPacketSamples) {
                budget = (kCapacity - ring.size()) / kMaxPacketSamples;
                const auto result = input.Pump(file.get(), buffer.data(), buffer.size(), demux, budget);
                assert(result == Result::kMore || result == Result::kEnd);
                if (result == Result::kEnd && ++completed == repeats) ended = true;
                else if (result == Result::kEnd) {
                    std::rewind(file.get());
                    demux.Reset();
                    input.Reset();
                    assert(opus_decoder_ctl(decoder.codec.get(), OPUS_RESET_STATE) == OPUS_OK);
                }
            }
        }
        assert(ended || ring.size() >= 480);
        const size_t block = std::min<size_t>(480, ring.size());
        for (size_t i = 0; i < block; ++i) {
            assert(samples < expected.size() * repeats);
            assert(ring.front() == expected[samples++ % expected.size()]);
            ring.pop_front();
        }
    }
    assert(samples == expected.size() * repeats);
}

void CheckTruncated(const std::vector<uint8_t>& bytes) {
    std::unique_ptr<FILE, decltype(&std::fclose)> file(std::tmpfile(), std::fclose);
    assert(file && std::fwrite(bytes.data(), 1, bytes.size() - 1, file.get()) == bytes.size() - 1);
    std::rewind(file.get());
    OggDemuxer demux;
    deskbot_fw::OggInput input;
    std::array<uint8_t, 2048> buffer{};
    Result result = Result::kMore;
    while (result == Result::kMore) {
        result = input.Pump(file.get(), buffer.data(), buffer.size(), demux, 1);
    }
    assert(result == Result::kInvalidStream);
}

int main(int argc, char** argv) {
    size_t total_samples = 0;
    for (int i = 1; i < argc; ++i) {
        std::unique_ptr<FILE, decltype(&std::fclose)> file(std::fopen(argv[i], "rb"), std::fclose);
        assert(file && std::fseek(file.get(), 0, SEEK_END) == 0);
        const long length = std::ftell(file.get());
        assert(length > 0);
        std::rewind(file.get());
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        assert(std::fread(bytes.data(), 1, bytes.size(), file.get()) == bytes.size());
        const auto expected = DecodeReference(bytes);
        CheckStream(bytes, expected, 2048, 1);
        CheckStream(bytes, expected, 251, 1);
        if (i == 1) {
            CheckStream(bytes, expected, 1, 2);
            CheckStream(bytes, expected, 2048, 3);
            CheckTruncated(bytes);
        }
        total_samples += expected.size();
    }
    std::printf("PASS %d clips, %zu PCM samples per pass, zero missing/reordered samples. Loop, splits, and truncated EOF PASS.\n",
                argc - 1, total_samples);
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("voice_dir", type=Path)
    args = parser.parse_args()
    paths = sorted(args.voice_dir.glob("v*_*.ogg"))
    if len(paths) != 88:
        parser.error(f"expected 88 Ogg files, found {len(paths)}")
    opus_flags = shlex.split(subprocess.check_output(
        ["pkg-config", "--cflags", "--libs", "opus"], text=True))
    with tempfile.TemporaryDirectory(prefix="deskbot-sd-opus-") as name:
        tmp = Path(name)
        (tmp / "esp_log.h").write_text(
            "#pragma once\n" + "".join(f"#define ESP_LOG{level}(...) ((void)0)\n" for level in "EWID"))
        source = tmp / "probe.cpp"
        source.write_text(SOURCE)
        binary = tmp / "probe"
        subprocess.run(["c++", "-std=c++17", "-O2", "-Wall", "-Wextra",
                        "-I", str(tmp), "-I", str(DEMUX), "-I", str(BOARD),
                        str(source), str(DEMUX / "ogg_demuxer.cc"), *opus_flags,
                        "-o", str(binary)], check=True)
        subprocess.run([str(binary), *map(str, paths)], check=True)


if __name__ == "__main__":
    main()
