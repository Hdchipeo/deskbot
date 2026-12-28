#include "voice_net_worker.h"
#include "voice_wake_telemetry.h"
#include "../boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_ota_retry.h"
#include "../boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_voice_gateway_config.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

using deskbot_fw::BoundedDnsCache;
using deskbot_fw::ClassifyVoiceFault;
using deskbot_fw::ComputeVoiceGatewayCrc;
using deskbot_fw::FaultClassificationInput;
using deskbot_fw::FinalizeVoiceGatewayConfig;
using deskbot_fw::FormatWakeId;
using deskbot_fw::ValidateVoiceGatewayConfig;
using deskbot_fw::VoiceFaultDomain;
using deskbot_fw::VoiceGatewayConfigNvs;
using deskbot_fw::VoiceNetCmdType;
using deskbot_fw::VoiceNetControlCmd;
using deskbot_fw::VoiceNetQueue;
using deskbot_fw::VoiceNetWorkItem;
using deskbot_fw::VoiceTransportMode;
using deskbot_fw::WakeLatencySample;

void TestWakeTelemetryAndFormatting() {
    char id[32]{};
    FormatWakeId(123456789ULL, 42U, id, sizeof(id));
    assert(std::strncmp(id, "wk_", 3) == 0);
    assert(std::strlen(id) <= 24U);

    WakeLatencySample s;
    const int64_t t0 = 10'000'000LL;
    s.Reset(id, t0, true, true);
    s.t_local_ack_us = t0 + 18'000LL;
    s.t_radio_wake_us = t0 + 21'000LL;
    s.t_first_capture_us = t0 + 75'000LL;
    s.open_dns_ms = 42;
    s.dns_cache_hit = false;
    s.open_ws_ms = 310;
    s.open_hello_ms = 240;
    s.t_ready_us = t0 + 620'000LL;
    s.t_first_upload_us = t0 + 635'000LL;
    s.t_first_speaker_us = t0 + 1'180'000LL;
    s.greeting_sent = true;
    std::snprintf(s.session_id, sizeof(s.session_id), "sess_abc123");
    std::snprintf(s.transport, sizeof(s.transport), "nemo_pilot");

    assert(s.local_ack_ms() == 18);
    assert(s.radio_wake_ms() == 21);
    assert(s.first_capture_ms() == 75);
    assert(s.dns_ms() == 42);
    assert(s.tcp_tls_ws_ms() == 310);
    assert(s.server_hello_ms() == 240);
    assert(s.wake_to_ready_ms() == 620);
    assert(s.first_upload_ms() == 635);
    assert(s.first_speaker_ms() == 1180);

    char line[320]{};
    const int n = s.FormatSummaryLine(line, sizeof(line));
    assert(n > 0 && static_cast<size_t>(n) < sizeof(line));
    assert(std::strstr(line, "WKT wake_id=wk_") != nullptr);
    assert(std::strstr(line, "ack_ms=18") != nullptr);
    assert(std::strstr(line, "ready_ms=620") != nullptr);
    assert(std::strstr(line, "greet=sent") != nullptr);
    assert(std::strstr(line, "fault=none") != nullptr);

    // Unset timestamps report -1 cleanly.
    s.Reset("wk_unset", t0, false, false);
    assert(s.first_speaker_ms() == -1);
    assert(s.fallback_ms() == -1);
    s.FormatSummaryLine(line, sizeof(line));
    assert(std::strstr(line, "greet=off") != nullptr);
}

void TestBoundedDnsCache() {
    BoundedDnsCache cache;
    const uint8_t ip1[4] = {104, 21, 1, 2};
    uint8_t out[4]{};

    assert(!cache.Lookup("voice.chotdiy.store", 1000LL, out));
    assert(cache.misses() == 1U && cache.hits() == 0U);

    cache.Store("voice.chotdiy.store", ip1, 1000LL, 5'000'000LL);
    assert(cache.Lookup("voice.chotdiy.store", 2'000'000LL, out));
    assert(std::memcmp(out, ip1, 4U) == 0);
    assert(cache.hits() == 1U);

    // Expired after TTL.
    assert(!cache.Lookup("voice.chotdiy.store", 6'000'000LL, out));
    assert(cache.misses() == 2U);

    // Bounded capacity eviction stays safe.
    for (int i = 0; i < 16; ++i) {
        char host[32]{};
        std::snprintf(host, sizeof(host), "h%d.example.com", i);
        const uint8_t ip[4] = {10, 0, 0, static_cast<uint8_t>(i)};
        cache.Store(host, ip, 10'000'000LL, 60'000'000LL);
    }
    assert(cache.Lookup("h15.example.com", 11'000'000LL, out));
    assert(out[3] == 15U);
}

void TestFaultClassifier() {
    // USB/VBUS drop on USB-only power (die cooled 20C during absence).
    FaultClassificationInput power{};
    power.reset_is_usb_or_brownout = true;
    power.ext_power_good = true;
    power.battery_pct = 0;
    power.die_temp_drop_c = 20.1f;
    power.abrupt_disconnect_no_sock_err = true;
    assert(ClassifyVoiceFault(power) == VoiceFaultDomain::kPowerUsbVbus);

    // Wi-Fi silent stall with continuous uptime (NOT power loss).
    FaultClassificationInput wifi{};
    wifi.send_timeout = true;
    assert(ClassifyVoiceFault(wifi) == VoiceFaultDomain::kWifiTls);

    // Tunnel / edge hello timeout.
    FaultClassificationInput tunnel{};
    tunnel.hello_timeout = true;
    assert(ClassifyVoiceFault(tunnel) == VoiceFaultDomain::kTunnelEdge);

    // Gateway internal error.
    FaultClassificationInput gw{};
    gw.ws_close_code = 1011;
    assert(ClassifyVoiceFault(gw) == VoiceFaultDomain::kGateway);

    // Provider Gemini billing/quota/goAway.
    FaultClassificationInput prov{};
    prov.close_reason = "provider_go_away";
    assert(ClassifyVoiceFault(prov) == VoiceFaultDomain::kProviderGemini);

    // DSP degraded.
    FaultClassificationInput dsp{};
    dsp.dsp_degraded = true;
    assert(ClassifyVoiceFault(dsp) == VoiceFaultDomain::kDsp);

    // Audio queue backpressure / stall.
    FaultClassificationInput aq{};
    aq.close_reason = "downlink_send_timeout";
    assert(ClassifyVoiceFault(aq) == VoiceFaultDomain::kAudioQueue);
}

void TestVoiceNetQueueOwnershipAndPreemption() {
    VoiceNetQueue q;
    const uint32_t g1 = q.BeginGeneration();

    // Fill audio queue past kMaxAudioPackets; verify bounded drop-oldest.
    for (size_t i = 0; i < VoiceNetQueue::kMaxAudioPackets + 10U; ++i) {
        auto pkt = std::make_unique<AudioStreamPacket>();
        pkt->timestamp = static_cast<uint32_t>(i);
        q.PushAudio(std::move(pkt), g1, static_cast<int64_t>(i * 60'000ULL));
    }
    assert(q.audio_depth() == VoiceNetQueue::kMaxAudioPackets);
    assert(q.audio_drop_count() == 10U);

    // Push urgent abort control; verify it preempts all buffered audio.
    VoiceNetControlCmd abort_cmd{};
    abort_cmd.type = VoiceNetCmdType::kAbort;
    abort_cmd.generation = g1;
    abort_cmd.abort_reason = kAbortReasonWakeWordDetected;
    assert(q.PushControl(std::move(abort_cmd)));

    VoiceNetWorkItem popped{};
    assert(q.WaitPop(popped));
    assert(popped.is_control && popped.control.type == VoiceNetCmdType::kAbort);

    // Next popped audio frame should be timestamp 10 (0..9 dropped oldest).
    assert(q.WaitPop(popped));
    assert(!popped.is_control && popped.audio.packet->timestamp == 10U);

    // Generation cancellation flushes stale audio immediately.
    const uint32_t g2 = q.BeginGeneration();
    assert(g2 > g1);
    assert(!q.IsCurrent(g1));
    assert(q.IsCurrent(g2));
    auto stale = std::make_unique<AudioStreamPacket>();
    stale->timestamp = 999U;
    assert(!q.PushAudio(std::move(stale), g1, 1000LL));

    auto fresh = std::make_unique<AudioStreamPacket>();
    fresh->timestamp = 1U;
    assert(q.PushAudio(std::move(fresh), g2, 2000LL));
    q.CancelGeneration(g2);
    assert(q.audio_depth() == 0U);

    // Record first upload timestamp once.
    q.BeginGeneration();
    q.RecordAudioUploaded(500'000LL);
    q.RecordAudioUploaded(560'000LL);
    assert(q.first_upload_us() == 500'000LL);
    assert(q.uploaded_packets() == 2U);

    // Concurrent producer / consumer stress check under ASan/UBSan.
    const uint32_t g3 = q.BeginGeneration();
    std::atomic<uint32_t> consumed{0U};
    std::thread worker([&]() {
        VoiceNetWorkItem item{};
        while (q.WaitPop(item)) {
            if (item.is_control && item.control.type == VoiceNetCmdType::kShutdown) {
                break;
            }
            if (!item.is_control) {
                consumed.fetch_add(1U, std::memory_order_relaxed);
            }
        }
    });
    for (int i = 0; i < 400; ++i) {
        auto p = std::make_unique<AudioStreamPacket>();
        p->timestamp = static_cast<uint32_t>(i);
        q.PushAudio(std::move(p), g3, static_cast<int64_t>(i));
        if (i == 200) {
            VoiceNetControlCmd ctl{};
            ctl.type = VoiceNetCmdType::kStartListening;
            ctl.generation = g3;
            q.PushControl(std::move(ctl));
        }
    }
    VoiceNetControlCmd shut{};
    shut.type = VoiceNetCmdType::kShutdown;
    q.PushControl(std::move(shut));
    q.Stop();
    worker.join();
    assert(consumed.load() > 0U);
}

void TestVoiceGatewayConfigBinaryCompat() {
    // Legacy v1 struct with reserved[0..2]=0 validates identically with wake_greeting_enabled=0.
    VoiceGatewayConfigNvs legacy{};
    legacy.mode = static_cast<uint8_t>(VoiceTransportMode::kNemoPilot);
    legacy.protocol_version = 2U;
    legacy.fallback_to_xiaozhi = 1U;
    legacy.wake_greeting_enabled = 0U;
    legacy.hello_timeout_ms = 6000U;
    legacy.cooldown_sec = 30U;
    std::snprintf(legacy.ws_url, sizeof(legacy.ws_url), "wss://voice.chotdiy.store/voice");
    std::snprintf(legacy.token, sizeof(legacy.token), "nv1.db001.1.0123456789abcdef0123456789abcdef");
    FinalizeVoiceGatewayConfig(legacy);
    assert(ValidateVoiceGatewayConfig(legacy));
    assert(legacy.wake_greeting_enabled == 0U);

    // Toggling wake_greeting_enabled updates CRC cleanly and stays within struct budget.
    VoiceGatewayConfigNvs updated = legacy;
    updated.wake_greeting_enabled = 1U;
    assert(updated.crc32 != ComputeVoiceGatewayCrc(updated));  // CRC protects the new field.
    FinalizeVoiceGatewayConfig(updated);
    assert(ValidateVoiceGatewayConfig(updated));
    assert(updated.wake_greeting_enabled == 1U);
    static_assert(sizeof(VoiceGatewayConfigNvs) <= 320U, "NVS budget exceeded");
}

void TestCancelPreemptionSharedLifetimeAndStandbyState() {
    struct FakeProtocol {
        std::atomic<bool> cancelled{false};
        std::atomic<bool> opened{false};
        std::atomic<bool> resume_ok{true};
        int opens = 0;
        int resumes = 0;
        void CancelPendingIo() { cancelled.store(true, std::memory_order_release); }
        void ClearCancelPendingIo() { cancelled.store(false, std::memory_order_release); }
        bool OpenAudioChannel() {
            ++opens;
            if (cancelled.load(std::memory_order_acquire)) return false;
            opened.store(true, std::memory_order_release);
            return true;
        }
        bool ResumeWarmSession() {
            ++resumes;
            return opened.load(std::memory_order_acquire) && resume_ok.load(std::memory_order_acquire);
        }
    };

    // 1. shared_ptr prevents use-after-free when owner swaps protocol while worker runs.
    std::mutex proto_mu;
    auto proto = std::make_shared<FakeProtocol>();
    std::shared_ptr<FakeProtocol> worker_ref;
    {
        std::lock_guard<std::mutex> lk(proto_mu);
        worker_ref = proto;
    }
    proto->CancelPendingIo();
    {
        std::lock_guard<std::mutex> lk(proto_mu);
        proto = std::make_shared<FakeProtocol>();
    }
    assert(!worker_ref->OpenAudioChannel());
    assert(worker_ref->opens == 1);
    worker_ref.reset();

    // 2. Warm standby reuses open WS; failed resume transparently reopens fresh channel.
    auto p2 = std::make_shared<FakeProtocol>();
    assert(p2->OpenAudioChannel());
    assert(p2->ResumeWarmSession());
    assert(p2->resumes == 1 && p2->opens == 1);
    p2->resume_ok.store(false);
    assert(!p2->ResumeWarmSession());
    assert(p2->OpenAudioChannel());
    assert(p2->opens == 2);

    // 3. Stale OnAudioChannelClosed guard: older gen never clobbers newer Connecting/Listening.
    auto should_ignore_close = [](uint32_t closed_gen, uint32_t cur_gen, int state) {
        constexpr int kConnecting = 1, kListening = 2;
        return closed_gen != 0U && cur_gen > closed_gen &&
               (state == kConnecting || state == kListening);
    };
    assert(should_ignore_close(1U, 2U, 1));
    assert(should_ignore_close(1U, 2U, 2));
    assert(!should_ignore_close(2U, 2U, 2));
    assert(!should_ignore_close(1U, 2U, 0));

    // 4. Urgent abort preempts kStandby and buffered audio in VoiceNetQueue.
    VoiceNetQueue q;
    const uint32_t g = q.BeginGeneration();
    auto pkt = std::make_unique<AudioStreamPacket>();
    pkt->timestamp = 60U;
    q.PushAudio(std::move(pkt), g, 1000LL);
    VoiceNetControlCmd stby{};
    stby.type = VoiceNetCmdType::kStandby;
    stby.generation = g;
    q.PushControl(std::move(stby));
    VoiceNetControlCmd ab{};
    ab.type = VoiceNetCmdType::kAbort;
    ab.generation = g;
    ab.abort_reason = kAbortReasonWakeWordDetected;
    q.PushControl(std::move(ab));
    VoiceNetWorkItem out{};
    assert(q.WaitPop(out) && out.is_control && out.control.type == VoiceNetCmdType::kAbort);
    assert(q.WaitPop(out) && out.is_control && out.control.type == VoiceNetCmdType::kStandby);

    // 5. AEC mode selection: realtime only on Nemo pilot with device AEC, AutoStop on XiaoZhi.
    auto pick_mode = [](bool device_aec, bool nemo_pilot) {
        return (device_aec && nemo_pilot) ? kListeningModeRealtime : kListeningModeAutoStop;
    };
    assert(pick_mode(true, true) == kListeningModeRealtime);
    assert(pick_mode(true, false) == kListeningModeAutoStop);
    assert(pick_mode(false, true) == kListeningModeAutoStop);
}

void TestWakeEarlySpeechTracker() {
    deskbot_fw::WakeEarlySpeechTracker t;
    constexpr int64_t kT0 = 10000000LL;
    t.Reset(kT0);

    // 1. Wake-word tail and wake_ack chime bleed inside [0, 550ms] must NOT suppress.
    t.OnVadSample(kT0 + 50000LL, true);
    t.OnVadSample(kT0 + 300000LL, true);
    t.OnVadSample(kT0 + 540000LL, true);
    assert(!t.confirmed());
    t.OnVadSample(kT0 + 560000LL, false);
    assert(!t.IsEarlySpeechConfirmed(kT0 + 600000LL, false));

    // 2. Brief transient VAD spikes (<240ms) after guard must NOT suppress.
    t.OnVadSample(kT0 + 700000LL, true);
    t.OnVadSample(kT0 + 880000LL, true);
    assert(!t.confirmed());
    t.OnVadSample(kT0 + 900000LL, false);
    assert(!t.confirmed());

    // 3. Sustained speech starting before 550ms and continuing >=240ms past 550ms suppresses.
    t.Reset(kT0);
    t.OnVadSample(kT0 + 200000LL, true);
    t.OnVadSample(kT0 + 550000LL, true);
    assert(!t.confirmed());
    t.OnVadSample(kT0 + 780000LL, true);
    assert(!t.confirmed());
    assert(t.IsEarlySpeechConfirmed(kT0 + 790000LL, true));

    // 4. Sustained speech starting at 700ms for 240ms suppresses.
    t.Reset(kT0);
    t.OnVadSample(kT0 + 700000LL, true);
    assert(!t.confirmed());
    t.OnVadSample(kT0 + 940000LL, true);
    assert(t.confirmed());

    // 5. Reset on next wake clears prior latched confirmation.
    t.Reset(kT0 + 5000000LL);
    assert(!t.confirmed());
    assert(!t.IsEarlySpeechConfirmed(kT0 + 5050000LL, true));
}

void TestInstantConnectPolicyAndQueuePreemption() {
    deskbot_fw::InstantConnectPolicy policy;
    constexpr int64_t kT0 = 100000000LL;
    assert(!policy.ShouldPreconnectNow(kT0));
    assert(!policy.ShouldHeartbeatNow(kT0));

    // Wi-Fi connect allows immediate preconnect and resets backoff.
    policy.OnWifiConnected(kT0);
    assert(policy.ShouldPreconnectNow(kT0));
    policy.OnPreconnectStarted();
    assert(!policy.ShouldPreconnectNow(kT0));

    // Bounded exponential backoff: 2, 4, 8, 16, 30, 60, 60.
    constexpr int64_t kExpectedSec[7] = {2, 4, 8, 16, 30, 60, 60};
    int64_t now = kT0;
    for (int i = 0; i < 7; ++i) {
        policy.OnPreconnectFailure(now);
        assert(!policy.ShouldPreconnectNow(now + (kExpectedSec[i] - 1) * 1000000LL));
        assert(policy.ShouldPreconnectNow(now + kExpectedSec[i] * 1000000LL));
        now += kExpectedSec[i] * 1000000LL;
    }

    // Success resets streak and arms heartbeat interval.
    policy.OnPreconnectSuccess(now, 25);
    assert(policy.in_standby());
    assert(policy.fail_streak() == 0U);
    assert(!policy.ShouldHeartbeatNow(now + 24LL * 1000000LL));
    assert(policy.ShouldHeartbeatNow(now + 25LL * 1000000LL));
    policy.MarkHeartbeatSent(now + 25LL * 1000000LL);
    assert(!policy.ShouldHeartbeatNow(now + 49LL * 1000000LL));

    // Channel close clears standby and schedules bounded reconnect.
    policy.OnChannelClosed(now + 30LL * 1000000LL);
    assert(!policy.in_standby());
    assert(!policy.ShouldPreconnectNow(now + 31LL * 1000000LL));
    assert(policy.ShouldPreconnectNow(now + 32LL * 1000000LL));

    // Wi-Fi reconnect resets backoff immediately.
    policy.OnWifiDisconnected();
    assert(!policy.ShouldPreconnectNow(now + 100LL * 1000000LL));
    policy.OnWifiConnected(now + 101LL * 1000000LL);
    assert(policy.fail_streak() == 0U);
    assert(policy.ShouldPreconnectNow(now + 101LL * 1000000LL));

    // VoiceNetQueue deduplicates kPreconnect/kHeartbeat and purges both on kOpen.
    VoiceNetQueue q;
    VoiceNetControlCmd pc1{};
    pc1.type = VoiceNetCmdType::kPreconnect;
    VoiceNetControlCmd pc2{};
    pc2.type = VoiceNetCmdType::kPreconnect;
    VoiceNetControlCmd hb1{};
    hb1.type = VoiceNetCmdType::kHeartbeat;
    VoiceNetControlCmd hb2{};
    hb2.type = VoiceNetCmdType::kHeartbeat;
    assert(q.PushControl(pc1));
    assert(q.PushControl(pc2));
    assert(q.PushControl(hb1));
    assert(q.PushControl(hb2));
    assert(q.control_depth() == 2U);

    VoiceNetControlCmd open{};
    open.type = VoiceNetCmdType::kOpen;
    open.generation = q.BeginGeneration();
    assert(q.PushControl(open));
    assert(q.control_depth() == 1U);
    VoiceNetWorkItem out{};
    assert(q.WaitPop(out) && out.is_control && out.control.type == VoiceNetCmdType::kOpen);

    // Standby clears queued audio and resume ACK watchdog trips only after timeout without RX.
    const uint32_t g_stby = q.BeginGeneration();
    auto stale_pcm = std::make_unique<AudioStreamPacket>();
    stale_pcm->timestamp = 120U;
    assert(q.PushAudio(std::move(stale_pcm), g_stby, kT0));
    assert(q.audio_depth() == 1U);
    q.ClearAudio();
    assert(q.audio_depth() == 0U);

    auto resume_timed_out = [](bool pending, int64_t tx_us, int64_t rx_us, int64_t now_us, int64_t timeout_us) {
        return pending && (now_us - tx_us) >= timeout_us &&
               (rx_us == 0 || (now_us - rx_us) >= timeout_us);
    };
    assert(!resume_timed_out(false, kT0, 0, kT0 + 5000000LL, 4000000LL));
    assert(!resume_timed_out(true, kT0, 0, kT0 + 3999999LL, 4000000LL));
    assert(!resume_timed_out(true, kT0, kT0 + 2000000LL, kT0 + 5000000LL, 4000000LL));
    assert(resume_timed_out(true, kT0, 0, kT0 + 4000000LL, 4000000LL));
    assert(resume_timed_out(true, kT0, kT0 + 1000000LL, kT0 + 5000000LL, 4000000LL));
}

void TestDirectProdRouteHysteresisAndSecondaryNvs() {
    using deskbot_fw::FinalizeVoiceRouteSecondary;
    using deskbot_fw::MakeDefaultVoiceRouteSecondary;
    using deskbot_fw::ValidateVoiceRouteSecondary;
    using deskbot_fw::VoiceRouteSecondaryNvs;
    using deskbot_fw::VoiceRouteSelector;

    // 1. Companion NVS validation (leaves cfg_v1 binary-unchanged).
    VoiceRouteSecondaryNvs def = MakeDefaultVoiceRouteSecondary();
    assert(ValidateVoiceRouteSecondary(def, "wss://voice-direct.chotdiy.store:8444/voice"));

    VoiceRouteSecondaryNvs sec = def;
    std::snprintf(sec.secondary_ws_url, sizeof(sec.secondary_ws_url), "wss://voice.chotdiy.store/voice");
    FinalizeVoiceRouteSecondary(sec);
    assert(ValidateVoiceRouteSecondary(sec, "wss://voice-direct.chotdiy.store:8444/voice"));
    // Duplicate primary == secondary rejected.
    assert(!ValidateVoiceRouteSecondary(sec, "wss://voice.chotdiy.store/voice"));
    // Plaintext public URL rejected.
    VoiceRouteSecondaryNvs bad = def;
    std::snprintf(bad.secondary_ws_url, sizeof(bad.secondary_ws_url), "ws://voice.chotdiy.store/voice");
    FinalizeVoiceRouteSecondary(bad);
    assert(!ValidateVoiceRouteSecondary(bad, "wss://voice-direct.chotdiy.store:8444/voice"));
    // Bad CRC rejected.
    VoiceRouteSecondaryNvs corrupt = sec;
    corrupt.crc32 ^= 0x01U;
    assert(!ValidateVoiceRouteSecondary(corrupt, "wss://voice-direct.chotdiy.store:8444/voice"));

    // 2. Hysteresis failover & exponential backoff recovery probes.
    VoiceRouteSelector sel;
    sel.Configure(/*has_secondary=*/true, /*threshold=*/2, /*base_cd_s=*/60, /*probe_s=*/180, /*hold_s=*/60);
    constexpr int64_t kSec = 1000000LL;
    int64_t t = 100 * kSec;
    assert(sel.ShouldAttemptPrimary(t));

    // Single transient failure does NOT demote Primary (hysteresis threshold = 2).
    assert(!sel.OnPrimaryFailure(t));
    assert(sel.ShouldAttemptPrimary(t));

    // Second consecutive failure demotes Primary into 60s cooldown.
    assert(sel.OnPrimaryFailure(t + 1 * kSec));
    assert(!sel.ShouldAttemptPrimary(t + 30 * kSec));

    // Secondary takes over; held during active turn & during stable_hold_sec.
    sel.OnSecondarySuccess(t + 2 * kSec);
    assert(sel.active() == VoiceRouteSelector::RouteTier::kSecondary);
    assert(sel.secondary_failover_count() == 1U);
    assert(!sel.ShouldProbePrimary(t + 65 * kSec, /*in_idle=*/false));
    assert(!sel.ShouldProbePrimary(t + 50 * kSec, /*in_idle=*/true));
    assert(sel.ShouldProbePrimary(t + 65 * kSec, /*in_idle=*/true));

    // Failed probe doubles/extends cooldown (180s recovery_probe_sec) and keeps Secondary.
    assert(sel.OnPrimaryFailure(t + 65 * kSec));
    sel.OnSecondarySuccess(t + 66 * kSec);
    assert(!sel.ShouldAttemptPrimary(t + 200 * kSec));
    assert(sel.ShouldProbePrimary(t + 250 * kSec, /*in_idle=*/true));

    // Successful probe resets streak & cooldown and restores Primary Direct.
    sel.OnPrimarySuccess();
    assert(sel.active() == VoiceRouteSelector::RouteTier::kPrimary);
    assert(sel.primary_fail_streak() == 0U);
    assert(sel.ShouldAttemptPrimary(t + 251 * kSec));

    // Single-route mode (no Secondary Tunnel): repeated failures stay capped at base_cooldown_sec (30s).
    VoiceRouteSelector single;
    single.Configure(/*has_secondary=*/false, /*failover_threshold=*/2U,
                     /*base_cooldown_sec=*/30U, /*recovery_probe_sec=*/180U, /*stable_hold_sec=*/60U);
    assert(!single.OnPrimaryFailure(t));
    assert(single.OnPrimaryFailure(t + 1 * kSec));
    assert(!single.ShouldAttemptPrimary(t + 25 * kSec));
    assert(single.ShouldAttemptPrimary(t + 32 * kSec));
    assert(single.OnPrimaryFailure(t + 32 * kSec));
    assert(!single.ShouldAttemptPrimary(t + 55 * kSec));
    assert(single.ShouldAttemptPrimary(t + 63 * kSec));
}

void TestOtaEagainRetryPolicy() {
    using deskbot_fw::OtaReadAction;
    using deskbot_fw::OtaReadRetryPolicy;

    OtaReadRetryPolicy p;
    // Four transient EAGAIN timeouts are retried and cleared when bytes arrive.
    for (int i = 0; i < 4; ++i) {
        assert(p.OnReadError(true) == OtaReadAction::kRetryRead);
    }
    assert(p.consecutive_eagain == OtaReadRetryPolicy::kMaxConsecutiveEagain);
    // Fifth consecutive EAGAIN aborts the stream.
    assert(p.OnReadError(true) == OtaReadAction::kAbortStream);

    // Receiving bytes resets the EAGAIN streak.
    p.OnReadBytes(1024U);
    assert(p.consecutive_eagain == 0U);
    assert(p.OnReadError(true) == OtaReadAction::kRetryRead);

    // Non-EAGAIN fatal error aborts immediately.
    p.ResetStream();
    assert(p.OnReadError(false) == OtaReadAction::kAbortStream);

    // Exactly two bounded stream attempts are allowed.
    assert(OtaReadRetryPolicy::CanRestartStream(0U));
    assert(!OtaReadRetryPolicy::CanRestartStream(1U));
}

}  // namespace

int main() {
    TestWakeTelemetryAndFormatting();
    TestBoundedDnsCache();
    TestFaultClassifier();
    TestVoiceNetQueueOwnershipAndPreemption();
    TestVoiceGatewayConfigBinaryCompat();
    TestCancelPreemptionSharedLifetimeAndStandbyState();
    TestWakeEarlySpeechTracker();
    TestInstantConnectPolicyAndQueuePreemption();
    TestDirectProdRouteHysteresisAndSecondaryNvs();
    TestOtaEagainRetryPolicy();
    std::puts("voice_wake_latency_tests: PASS");
    return 0;
}
