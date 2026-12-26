#pragma once

#include "ogg_demuxer.h"

#include <cstdio>

namespace deskbot_fw {

// Keeps the unread suffix of a file chunk when the PCM ring limits packet dispatch.
// The caller owns the file and reusable input buffer and calls Reset on open/rewind.
class OggInput {
public:
    enum class Result { kMore, kEnd, kReadError, kInvalidStream };

    void Reset() { offset_ = length_ = 0; }

    Result Pump(FILE* file, uint8_t* buffer, size_t capacity, OggDemuxer& demuxer,
                size_t packet_budget) {
        if (packet_budget == 0) return Result::kMore;
        if (offset_ == length_) {
            offset_ = 0;
            length_ = std::fread(buffer, 1U, capacity, file);
            if (std::ferror(file)) return Result::kReadError;
            if (length_ == 0) {
                return demuxer.Finish() ? Result::kEnd : Result::kInvalidStream;
            }
        }
        const size_t packets_before = demuxer.PacketCount();
        const size_t consumed = demuxer.Process(buffer + offset_, length_ - offset_, packet_budget);
        // A zero-length lacing terminator can complete a buffered packet
        // without consuming bytes from this chunk.
        if (demuxer.HasError() || (consumed == 0 && demuxer.PacketCount() == packets_before)) {
            return Result::kInvalidStream;
        }
        offset_ += consumed;
        return Result::kMore;
    }

private:
    size_t offset_ = 0;
    size_t length_ = 0;
};

} // namespace deskbot_fw
