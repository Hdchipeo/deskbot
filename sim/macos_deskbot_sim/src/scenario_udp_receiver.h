#pragma once

#include "deskbot_eyes.h"
#include "deskbot_idle_director.h"
#include "deskbot_scenario_codec.h"
#include "deskbot_scenario_engine.h"
#include "studio_panel.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace deskbot_sim {

// Non-blocking localhost UDP receiver (default port 19877) for Deskbot Scenario Studio
// live hot-reload preview (.dbs binary frames & "2CMD" control packets).
class ScenarioUdpReceiver {
public:
    ScenarioUdpReceiver() = default;
    ~ScenarioUdpReceiver() { Close(); }

    bool Init(uint16_t port = 19877) {
        Close();
        fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd_ < 0) {
            return false;
        }
        int yes = 1;
        (void)::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

        const int flags = ::fcntl(fd_, F_GETFL, 0);
        if (flags >= 0) {
            (void)::fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
        }

        struct sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

        if (::bind(fd_, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
            Close();
            return false;
        }
        return true;
    }

    void Close() {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }

    void Poll(deskbot::DeskbotEyes& eyes,
              deskbot::ScenarioEngine& scenarios,
              deskbot::IdleDirector& idle_director,
              StudioPanel& panel) {
        if (fd_ < 0) {
            return;
        }
        uint8_t buf[deskbot::kDbsMaxPacketSize];
        for (int iter = 0; iter < 8; ++iter) {
            const ssize_t n = ::recvfrom(fd_, buf, sizeof(buf), 0, nullptr, nullptr);
            if (n < 4) {
                break;
            }
            const uint32_t magic = static_cast<uint32_t>(buf[0]) |
                                   (static_cast<uint32_t>(buf[1]) << 8) |
                                   (static_cast<uint32_t>(buf[2]) << 16) |
                                   (static_cast<uint32_t>(buf[3]) << 24);
            if (magic == deskbot::kDbsMagic) {
                deskbot::ScenarioDef def{};
                if (deskbot::DecodeBinaryScenario(buf, static_cast<size_t>(n), def)) {
                    idle_director.NotifyUserActivity();
                    scenarios.PlayCustomScenario(def, 30);
                    panel.RefreshActiveHighlights();
                    std::printf("[STUDIO-RX] Live preview '%s' (%zd bytes, dur=%u ms)\n",
                                def.name, n, def.duration_ms);
                }
            } else if (magic == deskbot::kCmdMagic && n >= static_cast<ssize_t>(deskbot::kCmdPacketBytes)) {
                const auto cmd = static_cast<deskbot::StudioUdpCmd>(buf[4]);
                const uint8_t arg1 = buf[5];
                const int8_t arg2 = static_cast<int8_t>(buf[6]);
                const uint8_t arg3 = buf[7];
                switch (cmd) {
                    case deskbot::StudioUdpCmd::kStopScenario:
                        scenarios.StopScenario(true);
                        idle_director.NotifyUserActivity();
                        panel.RefreshActiveHighlights();
                        break;
                    case deskbot::StudioUdpCmd::kSetWeather:
                        if (arg1 < static_cast<uint8_t>(deskbot::WeatherCondition::kCount)) {
                            const auto wc = static_cast<deskbot::WeatherCondition>(arg1);
                            scenarios.SetWeather(wc, arg2);
                            if (arg3 != 0U) {
                                const auto wid = deskbot::ScenarioIdForWeather(wc, arg2);
                                if (wid != deskbot::ScenarioId::kNone) {
                                    idle_director.NotifyUserActivity();
                                    scenarios.PlayScenario(wid, 0, 25);
                                }
                            }
                            panel.RefreshActiveHighlights();
                        }
                        break;
                    case deskbot::StudioUdpCmd::kSetKawaiiFace:
                        panel.SetKawaiiFaceEnabled(arg1 != 0U);
                        break;
                    case deskbot::StudioUdpCmd::kPlayBuiltin:
                        if (arg1 > 0U && arg1 < static_cast<uint8_t>(deskbot::ScenarioId::kCount)) {
                            idle_director.NotifyUserActivity();
                            scenarios.PlayScenario(static_cast<deskbot::ScenarioId>(arg1), 0, 25);
                            panel.RefreshActiveHighlights();
                        }
                        break;
                }
                (void)eyes;
            }
        }
    }

private:
    int fd_ = -1;
};

} // namespace deskbot_sim
