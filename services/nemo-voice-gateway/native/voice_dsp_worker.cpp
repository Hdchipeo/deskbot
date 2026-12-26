#include <signalsmith-stretch/signalsmith-stretch.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
constexpr int rate = 24000;
constexpr int window = rate * 38 / 1000;
constexpr int hop = rate * 8 / 1000;
constexpr std::size_t max_samples = rate * 60 / 1000;
constexpr std::uint32_t flush_request = 0xffffffffU;
constexpr int peak_limit = 29204; // -1 dBFS, rounded down in PCM16
constexpr float release = 1.0f / (0.04f * rate);

void write_u32(std::uint32_t value) {
    const std::array<char, 4> bytes{
        static_cast<char>(value), static_cast<char>(value >> 8),
        static_cast<char>(value >> 16), static_cast<char>(value >> 24),
    };
    std::cout.write(bytes.data(), bytes.size());
}

std::uint32_t read_u32(const std::array<unsigned char, 4>& bytes) {
    return std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8
        | std::uint32_t(bytes[2]) << 16 | std::uint32_t(bytes[3]) << 24;
}

class Stream {
public:
    Stream(float pitch, float formant) {
        stretch.configure(1, window, hop, false);
        stretch.setTransposeSemitones(pitch);
        stretch.setFormantFactor(formant, true);
        delay = stretch.inputLatency() + stretch.outputLatency();
        if (delay <= 0 || delay > static_cast<int>(max_samples)) {
            throw std::runtime_error("invalid native delay");
        }
        reset();
    }

    void reset() {
        stretch.reset();
        discard = delay;
        has_input = false;
        limiter_gain = 1.0f;
    }

    void dispatch(std::uint32_t size) {
        if (size == 0) {
            reset();
            reply(0, 0);
            return;
        }
        if (size == flush_request) {
            if (has_input) {
                std::fill_n(input.begin(), delay, 0.0f);
                process(delay);
            } else {
                reply(0, 0);
            }
            reset();
            return;
        }
        if ((size & 1U) || size > pcm.size()) {
            throw std::runtime_error("invalid PCM size");
        }
        if (!std::cin.read(reinterpret_cast<char*>(pcm.data()), size)) {
            throw std::runtime_error("truncated PCM");
        }
        for (std::size_t i = 0; i < size / 2; ++i) {
            const int sample = int(pcm[2 * i]) | int(pcm[2 * i + 1]) << 8;
            input[i] = (sample >= 32768 ? sample - 65536 : sample) / 32768.0f;
        }
        has_input = true;
        process(static_cast<int>(size / 2));
    }

private:
    void reply(std::size_t bytes, std::uint32_t limited) {
        write_u32(static_cast<std::uint32_t>(bytes));
        write_u32(limited);
        std::cout.write(reinterpret_cast<const char*>(pcm.data()), bytes);
        if (!std::cout.flush()) {
            throw std::runtime_error("closed output");
        }
    }

    void process(int samples) {
        const float* in[] = {input.data()};
        float* out[] = {output.data()};
        stretch.process(in, samples, out, samples);
        const auto leading = std::min(discard, samples);
        discard -= leading;
        std::uint32_t limited = 0;
        for (int i = leading; i < samples; ++i) {
            const float value = output[i] * 32768.0f;
            if (!std::isfinite(value)) {
                throw std::runtime_error("invalid native output");
            }
            const float magnitude = std::abs(value);
            const float peak_gain = magnitude > peak_limit ? peak_limit / magnitude : 1.0f;
            limiter_gain = std::min(peak_gain, limiter_gain + (1.0f - limiter_gain) * release);
            limited += limiter_gain < 1.0f;
            const auto sample = static_cast<std::uint16_t>(
                static_cast<int>(std::lround(value * limiter_gain))
            );
            const auto offset = std::size_t(2 * (i - leading));
            pcm[offset] = static_cast<unsigned char>(sample);
            pcm[offset + 1] = static_cast<unsigned char>(sample >> 8);
        }
        reply(std::size_t(2 * (samples - leading)), limited);
    }

    signalsmith::stretch::SignalsmithStretch<float> stretch{42};
    std::array<float, max_samples> input{}, output{};
    std::array<unsigned char, max_samples * 2> pcm{};
    int delay = 0;
    int discard = 0;
    bool has_input = false;
    float limiter_gain = 1.0f;
};
}

int main(int argc, char** argv) {
    try {
        std::ios::sync_with_stdio(false);
        std::cin.tie(nullptr);
        const float pitch = argc == 3 ? std::stof(argv[1]) : 2.0f;
        const float formant = argc == 3 ? std::stof(argv[2]) : 1.03f;
        if ((argc != 1 && argc != 3) || !std::isfinite(pitch) || pitch < -4.0f || pitch > 4.0f ||
            !std::isfinite(formant) || formant < 0.95f || formant > 1.08f) {
            return 1;
        }
        Stream stream(pitch, formant);
        std::cout.write("NDS1", 4).flush();
        std::array<unsigned char, 4> request{};
        while (std::cin.read(reinterpret_cast<char*>(request.data()), request.size())) {
            stream.dispatch(read_u32(request));
        }
        return std::cin.bad() || std::cin.gcount() ? 1 : 0;
    } catch (const std::exception&) {
        return 1;
    }
}
