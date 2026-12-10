#pragma once

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

namespace deskbot_sim {

// Non-blocking localhost UDP broadcaster (50 Hz) to stream live Pan/Tilt & Emotion state to MuJoCo.
class UdpPoseBroadcaster {
public:
    UdpPoseBroadcaster() = default;
    ~UdpPoseBroadcaster() { Close(); }

    bool Init(const char* host = "127.0.0.1", uint16_t port = 19876) {
        Close();
        fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd_ < 0) {
            return false;
        }
        const int flags = ::fcntl(fd_, F_GETFL, 0);
        if (flags >= 0) {
            ::fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
        }
        std::memset(&addr_, 0, sizeof(addr_));
        addr_.sin_family = AF_INET;
        addr_.sin_port = htons(port);
        ::inet_pton(AF_INET, host, &addr_.sin_addr);
        return true;
    }

    void Close() {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    void SendPose(float pan_deg, float tilt_deg,
                  uint16_t pan_us, uint16_t tilt_us,
                  bool pan_attached, bool tilt_attached,
                  float est_current_ma,
                  const char* emotion, const char* state) {
        if (fd_ < 0) {
            return;
        }
        char buf[320];
        const int n = std::snprintf(
            buf, sizeof(buf),
            "{\"pan_deg\":%.2f,\"tilt_deg\":%.2f,\"pan_us\":%u,\"tilt_us\":%u,"
            "\"pan_attached\":%s,\"tilt_attached\":%s,\"current_ma\":%.1f,"
            "\"emotion\":\"%s\",\"state\":\"%s\"}",
            static_cast<double>(pan_deg), static_cast<double>(tilt_deg),
            pan_us, tilt_us,
            pan_attached ? "true" : "false",
            tilt_attached ? "true" : "false",
            static_cast<double>(est_current_ma),
            emotion ? emotion : "neutral",
            state ? state : "Idle");
        if (n > 0) {
            (void)::sendto(fd_, buf, static_cast<size_t>(n), 0,
                           reinterpret_cast<const struct sockaddr*>(&addr_), sizeof(addr_));
        }
    }

private:
    int fd_ = -1;
    struct sockaddr_in addr_{};
};

} // namespace deskbot_sim
