#pragma once

#include <cstdint>
#include <ctime>
#include <driver/i2c_master.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string>

namespace deskbot_fw {

struct AlarmSlot {
    uint8_t id = 0U;            // 1..8 (0 = empty)
    uint8_t enabled = 0U;       // 0 or 1
    uint8_t hour = 7U;          // 0..23
    uint8_t minute = 0U;        // 0..59
    uint8_t days_mask = 0x7FU;  // 0=once, 0x7F=daily, bit0=Sun..bit6=Sat
    uint8_t kind = 0U;          // 0=alarm, 1=reminder, 2=relax
    uint8_t volume_pct = 85U;   // 10..100
    uint8_t reserved = 0U;
    char    label[24]{};
    char    sound_path[48]{};
    char    scenario_family[24]{};
};

struct AlarmStoreNvs {
    uint32_t  magic = 0x4442414CU; // "DBAL"
    uint16_t  version = 1U;
    int16_t   tz_offset_min = 420; // UTC+7 Vietnam default
    AlarmSlot slots[8]{};
    uint32_t  crc32 = 0U;
};

struct DatedEvent {
    int64_t epoch_utc = 0;
    char label[24]{};
};

struct RtcTriggerEvent {
    bool    triggered = false;
    bool    dated = false;
    uint8_t kind = 0U;      // 0=alarm, 1=reminder, 2=relax
    uint8_t id = 0U;
    uint8_t volume_pct = 85U;
    char    label[24]{};
    char    sound_path[48]{};
    char    scenario_family[24]{};
};

// PCF85063 Hardware RTC bridge + NVS-persisted alarm/routine/countdown scheduler.
// Restores system wall-clock time on offline boot and syncs back to PCF85063 once SNTP locks.
class DeskbotRtcScheduler {
public:
    static constexpr size_t  kMaxAlarms = 8U;
    static constexpr size_t  kMaxDatedEvents = 32U;
    static constexpr uint8_t kPcf85063Addr = 0x51U;

    DeskbotRtcScheduler() = default;
    ~DeskbotRtcScheduler();

    DeskbotRtcScheduler(const DeskbotRtcScheduler&) = delete;
    DeskbotRtcScheduler& operator=(const DeskbotRtcScheduler&) = delete;

    bool Init(i2c_master_bus_handle_t i2c_bus);

    bool IsRtcPresent() const { return rtc_dev_ != nullptr; }
    bool IsRinging() const { return ringing_; }

    bool SetUtcEpoch(int64_t epoch_utc);
    bool SetTimezoneOffsetMin(int16_t tz_offset_min);
    int16_t GetTimezoneOffsetMin() const { return store_.tz_offset_min; }

    bool SetAlarm(const AlarmSlot& slot);
    bool ReplaceDatedEvents(const DatedEvent* events, size_t count);
    bool DeleteAlarm(uint8_t id);
    bool EnableAlarm(uint8_t id, bool enabled);

    bool SetCountdownTimer(uint32_t minutes, const char* label = nullptr, const char* sound_path = nullptr);
    bool Snooze(uint8_t minutes = 5U);
    void Dismiss();

    // Poll at ~1 Hz from MotionTask.
    void Tick1Hz(RtcTriggerEvent& out_event);

    std::string GetStatusJson() const;

    static void EpochToUtcTm(int64_t epoch, struct tm& out_tm);
    static int64_t UtcTmToEpoch(const struct tm& tm_val);

private:
    bool ReadRtcTimeLocked(struct tm& out_utc) const;
    bool WriteRtcTimeLocked(const struct tm& utc) const;
    void MaybeSyncRtcFromSystemLocked(int64_t sys_utc);
    static void FillDefaultsForKind(AlarmSlot& slot);

    static AlarmStoreNvs MakeDefaultStore();
    static bool ValidateStore(const AlarmStoreNvs& s);
    static AlarmStoreNvs LoadStoreFromNvs();
    static void SaveStoreToNvs(AlarmStoreNvs s);

    i2c_master_dev_handle_t rtc_dev_ = nullptr;
    mutable SemaphoreHandle_t mutex_ = nullptr;
    AlarmStoreNvs store_{};
    DatedEvent dated_events_[kMaxDatedEvents]{};
    static bool SaveDatedEvents(const DatedEvent* events);

    int64_t  last_rtc_check_us_ = 0;
    int64_t  last_rtc_check_epoch_ = 0;
    bool     ringing_ = false;
    uint8_t  last_ring_id_ = 0U;
    uint8_t  last_ring_kind_ = 0U;
    uint8_t  last_ring_vol_ = 85U;
    char     last_ring_label_[24]{};
    char     last_ring_sound_[48]{};
    char     last_ring_scen_[24]{};

    int64_t  timer_deadline_us_ = 0LL;
    char     timer_label_[24]{};
    char     timer_sound_[48]{};
    int64_t  snooze_deadline_us_ = 0LL;
    int64_t  last_checked_min_key_ = -1LL;
    bool     initialized_ = false;
};

} // namespace deskbot_fw
