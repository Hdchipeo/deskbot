#include "voice_stall_guard.h"

#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>

namespace {

using deskbot_fw::IdempotentCloseGate;
using deskbot_fw::SendFailureTracker;
using deskbot_fw::SpeakingStallWatchdog;

void TestMonotonicWatchdogSurvivesEventLoopStall() {
    SpeakingStallWatchdog wd;
    const int64_t t0 = 1'000'000LL;
    wd.Reset(t0);

    // Simulate 10s blocking EspSsl::Send() stalling the main loop between checks.
    assert(!wd.CheckExpired(t0 + 10'000'000LL, true, false));
    // Next check only 2s later hits the 12s monotonic deadline (not 12 ticks = 120s).
    assert(wd.CheckExpired(t0 + 12'000'000LL, true, false));

    // Playback actively running refreshes deadline and never false-trips.
    wd.Reset(t0);
    assert(!wd.CheckExpired(t0 + 11'500'000LL, false, false));
    assert(!wd.CheckExpired(t0 + 23'000'000LL, true, false));
    assert(wd.CheckExpired(t0 + 23'500'000LL, true, false));

    // Aborted speaking uses shorter 3s monotonic deadline even if playback_idle=false.
    wd.Reset(t0);
    assert(!wd.CheckExpired(t0 + 2'900'000LL, false, true));
    assert(wd.CheckExpired(t0 + 3'000'000LL, false, true));

    // Clear + lazy initialize starts cleanly without immediate expiry.
    wd.Clear();
    assert(!wd.CheckExpired(t0 + 50'000'000LL, true, false));
    assert(wd.CheckExpired(t0 + 62'000'000LL, true, false));
}

void TestSendFailureTracker() {
    SendFailureTracker tracker;
    // First short failure does not trip; second does and resets streak.
    assert(!tracker.RecordFailure(100'000LL));
    assert(tracker.streak() == 1);
    assert(tracker.RecordFailure(100'000LL));
    assert(tracker.streak() == 0);

    // Success resets streak.
    assert(!tracker.RecordFailure(100'000LL));
    tracker.RecordSuccess();
    assert(tracker.streak() == 0);

    // Single blocking >=5s send failure trips immediately.
    assert(tracker.RecordFailure(5'000'000LL));
    assert(tracker.streak() == 0);

    // Concurrent reset/failure race test under ASan/UBSan.
    std::atomic<bool> stop{false};
    std::thread rx_thread([&]() {
        while (!stop.load(std::memory_order_relaxed)) {
            tracker.RecordSuccess();
        }
    });
    int trips = 0;
    for (int i = 0; i < 50000; ++i) {
        if (tracker.RecordFailure(1000LL)) {
            ++trips;
        }
    }
    stop.store(true, std::memory_order_relaxed);
    rx_thread.join();
    assert(trips >= 0);
}

void TestIdempotentCloseGateConcurrency() {
    IdempotentCloseGate gate;
    for (int round = 0; round < 500; ++round) {
        gate.MarkOpened();
        std::atomic<int> closed_count{0};
        std::atomic<int> scheduled_count{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t) {
            threads.emplace_back([&]() {
                if (gate.ConsumeClosedOnce()) {
                    closed_count.fetch_add(1, std::memory_order_relaxed);
                }
                if (gate.TryScheduleDeferredClose()) {
                    scheduled_count.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& th : threads) {
            th.join();
        }
        assert(closed_count.load() == 1);
        assert(scheduled_count.load() == 1);
        gate.ClearScheduledClose();
        assert(gate.TryScheduleDeferredClose());
    }
}

}  // namespace

int main() {
    TestMonotonicWatchdogSurvivesEventLoopStall();
    TestSendFailureTracker();
    TestIdempotentCloseGateConcurrency();
    std::puts("voice_stall_guard_tests: PASS");
    return 0;
}
