#include "deskbot_rtc_scheduler.h"
#include "deskbot_scenario_types.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>
#include <sys/time.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace deskbot_fw {

namespace {

constexpr const char* kTag = "DeskbotRtcSched";
constexpr const char* kNvsNs = "deskbot_alarm";
constexpr const char* kNvsKey = "alarms_v1";
constexpr const char* kNvsSoundCfgKey = "alarm_cfg_v1";
constexpr const char* kDatedKey = "dated_v1";
constexpr uint8_t kRegSeconds = 0x04U;
constexpr int64_t kMinValidEpoch2024 = 1704067200LL; // 2024-01-01 00:00:00 UTC

uint8_t BcdToDec(uint8_t b) {
    return static_cast<uint8_t>(((b >> 4U) * 10U) + (b & 0x0FU));
}

uint8_t DecToBcd(uint8_t d) {
    return static_cast<uint8_t>(((d / 10U) << 4U) | (d % 10U));
}

bool IsLeapYear(int y) {
    return ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0);
}

int DaysInMonth(int y, int m) {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 1 && IsLeapYear(y)) {
        return 29;
    }
    return (m >= 0 && m < 12) ? kDays[m] : 30;
}

} // namespace

DeskbotRtcScheduler::~DeskbotRtcScheduler() {
    if (mutex_ != nullptr) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
}

void DeskbotRtcScheduler::EpochToUtcTm(int64_t epoch, struct tm& out_tm) {
    std::memset(&out_tm, 0, sizeof(out_tm));
    if (epoch < 0) {
        epoch = 0;
    }
    int64_t days = epoch / 86400LL;
    int64_t rem = epoch % 86400LL;
    out_tm.tm_hour = static_cast<int>(rem / 3600LL);
    rem %= 3600LL;
    out_tm.tm_min = static_cast<int>(rem / 60LL);
    out_tm.tm_sec = static_cast<int>(rem % 60LL);
    out_tm.tm_wday = static_cast<int>((days + 4LL) % 7LL); // 1970-01-01 was Thursday (4)

    int y = 1970;
    while (true) {
        const int64_t dy = IsLeapYear(y) ? 366LL : 365LL;
        if (days < dy) {
            break;
        }
        days -= dy;
        y++;
    }
    out_tm.tm_year = y - 1900;
    out_tm.tm_yday = static_cast<int>(days);

    int m = 0;
    while (m < 11) {
        const int dm = DaysInMonth(y, m);
        if (days < dm) {
            break;
        }
        days -= dm;
        m++;
    }
    out_tm.tm_mon = m;
    out_tm.tm_mday = static_cast<int>(days + 1LL);
}

int64_t DeskbotRtcScheduler::UtcTmToEpoch(const struct tm& tm_val) {
    const int year = tm_val.tm_year + 1900;
    int64_t days = 0;
    for (int y = 1970; y < year; ++y) {
        days += IsLeapYear(y) ? 366LL : 365LL;
    }
    for (int m = 0; m < tm_val.tm_mon; ++m) {
        days += DaysInMonth(year, m);
    }
    days += static_cast<int64_t>(std::max(1, tm_val.tm_mday) - 1);
    return days * 86400LL +
           static_cast<int64_t>(tm_val.tm_hour) * 3600LL +
           static_cast<int64_t>(tm_val.tm_min) * 60LL +
           static_cast<int64_t>(tm_val.tm_sec);
}

AlarmStoreNvs DeskbotRtcScheduler::MakeDefaultStore() {
    AlarmStoreNvs s{};
    s.magic = 0x4442414CU;
    s.version = 1U;
    s.tz_offset_min = 420; // UTC+7
    s.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&s), offsetof(AlarmStoreNvs, crc32));
    return s;
}

bool DeskbotRtcScheduler::ValidateStore(const AlarmStoreNvs& s) {
    if (s.magic != 0x4442414CU || s.version != 1U) {
        return false;
    }
    if (s.tz_offset_min < -720 || s.tz_offset_min > 840) {
        return false;
    }
    const uint32_t expected = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&s), offsetof(AlarmStoreNvs, crc32));
    return expected == s.crc32;
}

AlarmStoreNvs DeskbotRtcScheduler::LoadStoreFromNvs() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return MakeDefaultStore();
    }
    AlarmStoreNvs s{};
    size_t len = sizeof(s);
    const esp_err_t err = nvs_get_blob(handle, kNvsKey, &s, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(s) || !ValidateStore(s)) {
        return MakeDefaultStore();
    }
    return s;
}

void DeskbotRtcScheduler::SaveStoreToNvs(AlarmStoreNvs s) {
    s.magic = 0x4442414CU;
    s.version = 1U;
    s.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&s), offsetof(AlarmStoreNvs, crc32));
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(handle, kNvsKey, &s, sizeof(s)) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

AlarmSoundConfigNvs DeskbotRtcScheduler::MakeDefaultSoundConfig() {
    AlarmSoundConfigNvs cfg{};
    cfg.magic = 0x44424143U;
    cfg.version = 1U;
    cfg.alarm_volume_pct = 85U;
    cfg.notify_volume_pct = 80U;
    std::snprintf(cfg.alarm_sound, sizeof(cfg.alarm_sound), "%s", "alarms/apple_reflection_glow.ogg");
    std::snprintf(cfg.notify_sound, sizeof(cfg.notify_sound), "%s", "notify/ios_tri_glass.ogg");
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(AlarmSoundConfigNvs, crc32));
    return cfg;
}

AlarmSoundConfigNvs DeskbotRtcScheduler::SanitizeSoundConfig(AlarmSoundConfigNvs cfg) {
    cfg.magic = 0x44424143U;
    cfg.version = 1U;
    cfg.alarm_volume_pct = static_cast<uint8_t>(std::clamp<int>(cfg.alarm_volume_pct, 10, 100));
    cfg.notify_volume_pct = static_cast<uint8_t>(std::clamp<int>(cfg.notify_volume_pct, 10, 100));
    cfg.alarm_sound[sizeof(cfg.alarm_sound) - 1U] = '\0';
    cfg.notify_sound[sizeof(cfg.notify_sound) - 1U] = '\0';
    if (cfg.alarm_sound[0] == '\0') {
        std::snprintf(cfg.alarm_sound, sizeof(cfg.alarm_sound), "%s", "alarms/apple_reflection_glow.ogg");
    }
    if (cfg.notify_sound[0] == '\0') {
        std::snprintf(cfg.notify_sound, sizeof(cfg.notify_sound), "%s", "notify/ios_tri_glass.ogg");
    }
    cfg.crc32 = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(AlarmSoundConfigNvs, crc32));
    return cfg;
}

bool DeskbotRtcScheduler::ValidateSoundConfig(const AlarmSoundConfigNvs& cfg) {
    if (cfg.magic != 0x44424143U || cfg.version != 1U) {
        return false;
    }
    if (cfg.alarm_volume_pct < 10U || cfg.alarm_volume_pct > 100U ||
        cfg.notify_volume_pct < 10U || cfg.notify_volume_pct > 100U) {
        return false;
    }
    const uint32_t expected = deskbot::ComputeScenarioCrc32(
        reinterpret_cast<const uint8_t*>(&cfg), offsetof(AlarmSoundConfigNvs, crc32));
    return expected == cfg.crc32;
}

AlarmSoundConfigNvs DeskbotRtcScheduler::LoadSoundConfigFromNvs() {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return MakeDefaultSoundConfig();
    }
    AlarmSoundConfigNvs cfg{};
    size_t len = sizeof(cfg);
    const esp_err_t err = nvs_get_blob(handle, kNvsSoundCfgKey, &cfg, &len);
    nvs_close(handle);
    if (err != ESP_OK || len != sizeof(cfg) || !ValidateSoundConfig(cfg)) {
        return MakeDefaultSoundConfig();
    }
    return SanitizeSoundConfig(cfg);
}

bool DeskbotRtcScheduler::SaveSoundConfigToNvs(AlarmSoundConfigNvs cfg) {
    cfg = SanitizeSoundConfig(cfg);
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_set_blob(handle, kNvsSoundCfgKey, &cfg, sizeof(cfg));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err == ESP_OK;
}

void DeskbotRtcScheduler::FillDefaultsForKindLocked(AlarmSlot& slot) const {
    if (slot.volume_pct < 10U || slot.volume_pct > 100U) {
        slot.volume_pct = (slot.kind == 1U) ? sound_cfg_.notify_volume_pct
                                            : ((slot.kind == 2U) ? 70U : sound_cfg_.alarm_volume_pct);
    }
    if (slot.sound_path[0] == '\0') {
        if (slot.kind == 1U) {
            std::snprintf(slot.sound_path, sizeof(slot.sound_path), "%s",
                          sound_cfg_.notify_sound[0] ? sound_cfg_.notify_sound : "notify/ios_tri_glass.ogg");
        } else if (slot.kind == 2U) {
            std::snprintf(slot.sound_path, sizeof(slot.sound_path), "%s", "relax/rain_window.ogg");
        } else {
            std::snprintf(slot.sound_path, sizeof(slot.sound_path), "%s",
                          sound_cfg_.alarm_sound[0] ? sound_cfg_.alarm_sound : "alarms/apple_reflection_glow.ogg");
        }
    }
    if (slot.scenario_family[0] == '\0') {
        if (slot.kind == 1U) {
            std::snprintf(slot.scenario_family, sizeof(slot.scenario_family), "%s", "drink_water");
        } else if (slot.kind == 2U) {
            std::snprintf(slot.scenario_family, sizeof(slot.scenario_family), "%s", "emo_zen_chill");
        } else {
            std::snprintf(slot.scenario_family, sizeof(slot.scenario_family), "%s", "morning_wakeup");
        }
    }
    if (slot.label[0] == '\0') {
        std::snprintf(slot.label, sizeof(slot.label), "%s",
                      (slot.kind == 1U) ? "Reminder" : ((slot.kind == 2U) ? "Relax" : "Alarm"));
    }
}

bool DeskbotRtcScheduler::ReadRtcTimeLocked(struct tm& out_utc) const {
    if (rtc_dev_ == nullptr) {
        return false;
    }
    uint8_t reg = kRegSeconds;
    uint8_t buf[7]{};
    if (i2c_master_transmit_receive(rtc_dev_, &reg, 1U, buf, sizeof(buf), 50) != ESP_OK) {
        return false;
    }
    if ((buf[0] & 0x80U) != 0U) {
        return false; // Oscillator stop flag set -> RTC time uninitialized
    }
    std::memset(&out_utc, 0, sizeof(out_utc));
    out_utc.tm_sec = BcdToDec(buf[0] & 0x7FU);
    out_utc.tm_min = BcdToDec(buf[1] & 0x7FU);
    out_utc.tm_hour = BcdToDec(buf[2] & 0x3FU);
    out_utc.tm_mday = BcdToDec(buf[3] & 0x3FU);
    out_utc.tm_wday = buf[4] & 0x07U;
    out_utc.tm_mon = static_cast<int>(BcdToDec(buf[5] & 0x1FU)) - 1;
    out_utc.tm_year = static_cast<int>(BcdToDec(buf[6])) + 100; // 2000 + YY
    return (out_utc.tm_year >= 124 && out_utc.tm_year <= 199 &&
            out_utc.tm_mon >= 0 && out_utc.tm_mon <= 11 &&
            out_utc.tm_mday >= 1 && out_utc.tm_mday <= 31);
}

bool DeskbotRtcScheduler::WriteRtcTimeLocked(const struct tm& utc) const {
    if (rtc_dev_ == nullptr || utc.tm_year < 100 || utc.tm_year > 199) {
        return false;
    }
    uint8_t pkt[8]{};
    pkt[0] = kRegSeconds;
    pkt[1] = DecToBcd(static_cast<uint8_t>(std::clamp(utc.tm_sec, 0, 59))) & 0x7FU;
    pkt[2] = DecToBcd(static_cast<uint8_t>(std::clamp(utc.tm_min, 0, 59)));
    pkt[3] = DecToBcd(static_cast<uint8_t>(std::clamp(utc.tm_hour, 0, 23)));
    pkt[4] = DecToBcd(static_cast<uint8_t>(std::clamp(utc.tm_mday, 1, 31)));
    pkt[5] = static_cast<uint8_t>(std::clamp(utc.tm_wday, 0, 6));
    pkt[6] = DecToBcd(static_cast<uint8_t>(std::clamp(utc.tm_mon + 1, 1, 12)));
    pkt[7] = DecToBcd(static_cast<uint8_t>(utc.tm_year - 100));
    return i2c_master_transmit(rtc_dev_, pkt, sizeof(pkt), 50) == ESP_OK;
}

bool DeskbotRtcScheduler::Init(i2c_master_bus_handle_t i2c_bus) {
    if (initialized_) {
        return true;
    }
    mutex_ = xSemaphoreCreateMutex();
    if (mutex_ == nullptr) {
        return false;
    }
    store_ = LoadStoreFromNvs();
    sound_cfg_ = LoadSoundConfigFromNvs();
    nvs_handle_t dated_handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &dated_handle) == ESP_OK) {
        size_t bytes = sizeof(dated_events_);
        if (nvs_get_blob(dated_handle,kDatedKey,dated_events_,&bytes) != ESP_OK ||
            bytes != sizeof(dated_events_)) std::memset(dated_events_,0,sizeof(dated_events_));
        nvs_close(dated_handle);
        for (auto& event : dated_events_) event.label[sizeof(event.label)-1] = 0;
    }

    if (i2c_bus != nullptr && i2c_master_probe(i2c_bus, kPcf85063Addr, 50) == ESP_OK) {
        i2c_device_config_t dev_cfg = {};
        dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        dev_cfg.device_address = kPcf85063Addr;
        dev_cfg.scl_speed_hz = 100000;
        if (i2c_master_bus_add_device(i2c_bus, &dev_cfg, &rtc_dev_) != ESP_OK) {
            rtc_dev_ = nullptr;
        }
    }

    if (rtc_dev_ != nullptr) {
        struct tm rtc_tm{};
        if (ReadRtcTimeLocked(rtc_tm)) {
            const int64_t rtc_epoch = UtcTmToEpoch(rtc_tm);
            timeval sys_tv{};
            gettimeofday(&sys_tv, nullptr);
            if (sys_tv.tv_sec < kMinValidEpoch2024 && rtc_epoch >= kMinValidEpoch2024) {
                timeval tv{};
                tv.tv_sec = static_cast<time_t>(rtc_epoch);
                settimeofday(&tv, nullptr);
                ESP_LOGI(kTag, "Restored offline wall clock from PCF85063 (%04d-%02d-%02d %02d:%02d:%02d UTC)",
                         rtc_tm.tm_year + 1900, rtc_tm.tm_mon + 1, rtc_tm.tm_mday,
                         rtc_tm.tm_hour, rtc_tm.tm_min, rtc_tm.tm_sec);
            }
        } else {
            ESP_LOGI(kTag, "PCF85063 detected at 0x51 (waiting for SNTP/manual time set)");
        }
    } else {
        ESP_LOGW(kTag, "PCF85063 RTC not detected on I2C bus; running software alarm clock");
    }

    initialized_ = true;
    return true;
}

void DeskbotRtcScheduler::MaybeSyncRtcFromSystemLocked(int64_t sys_utc) {
    if (rtc_dev_ == nullptr || sys_utc < kMinValidEpoch2024) return;
    const int64_t now_us = esp_timer_get_time();
    if (last_rtc_check_us_ != 0 &&
        now_us-last_rtc_check_us_ < 30000000LL &&
        std::llabs((sys_utc-last_rtc_check_epoch_)-(now_us-last_rtc_check_us_)/1000000LL) <= 3LL) return;
    struct tm rtc_tm{};
    bool need_write = !ReadRtcTimeLocked(rtc_tm);
    if (!need_write) {
        const int64_t rtc_epoch = UtcTmToEpoch(rtc_tm);
        need_write = std::llabs(sys_utc - rtc_epoch) > 3LL;
    }
    if (need_write) {
        struct tm sys_tm{};
        EpochToUtcTm(sys_utc, sys_tm);
        if (WriteRtcTimeLocked(sys_tm)) {
            ESP_LOGI(kTag, "Synced PCF85063 RTC from UTC system clock");
        }
    }
    last_rtc_check_us_ = esp_timer_get_time();
    last_rtc_check_epoch_ = sys_utc;
}

bool DeskbotRtcScheduler::SetUtcEpoch(int64_t epoch_utc) {
    if (!initialized_ || epoch_utc < kMinValidEpoch2024) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    timeval tv{};
    tv.tv_sec = static_cast<time_t>(epoch_utc);
    settimeofday(&tv, nullptr);
    struct tm utc_tm{};
    EpochToUtcTm(epoch_utc, utc_tm);
    const bool rtc_ok = (rtc_dev_ == nullptr) || WriteRtcTimeLocked(utc_tm);
    last_rtc_check_us_ = esp_timer_get_time();
    last_rtc_check_epoch_ = epoch_utc;
    xSemaphoreGive(mutex_);
    return rtc_ok;
}

bool DeskbotRtcScheduler::SetTimezoneOffsetMin(int16_t tz_offset_min) {
    if (!initialized_ || tz_offset_min < -720 || tz_offset_min > 840) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    store_.tz_offset_min = tz_offset_min;
    SaveStoreToNvs(store_);
    xSemaphoreGive(mutex_);
    return true;
}

bool DeskbotRtcScheduler::SaveDatedEvents(const DatedEvent* events) {
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs,NVS_READWRITE,&handle) != ESP_OK) return false;
    auto err = nvs_set_blob(handle,kDatedKey,events,sizeof(DatedEvent)*kMaxDatedEvents);
    if (err == ESP_OK) err = nvs_commit(handle);
    nvs_close(handle);
    return err == ESP_OK;
}

bool DeskbotRtcScheduler::ReplaceDatedEvents(const DatedEvent* events,size_t count) {
    if (!initialized_ || count > kMaxDatedEvents || !events) return false;
    if (xSemaphoreTake(mutex_,pdMS_TO_TICKS(100)) != pdTRUE) return false;
    // Caller initializes the whole array. Commit once, separately from daily alarms.
    const bool same = std::memcmp(dated_events_,events,sizeof(dated_events_)) == 0;
    const bool ok = same || SaveDatedEvents(events);
    if (ok && !same) std::memcpy(dated_events_,events,sizeof(dated_events_));
    xSemaphoreGive(mutex_);
    return ok;
}

bool DeskbotRtcScheduler::SetAlarm(const AlarmSlot& in_slot) {
    if (!initialized_ || in_slot.hour > 23U || in_slot.minute > 59U || in_slot.kind > 2U) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    AlarmSlot slot = in_slot;
    slot.enabled = 1U;
    FillDefaultsForKindLocked(slot);

    int target_idx = -1;
    if (slot.id >= 1U && slot.id <= kMaxAlarms) {
        for (size_t i = 0; i < kMaxAlarms; ++i) {
            if (store_.slots[i].id == slot.id) {
                target_idx = static_cast<int>(i);
                break;
            }
        }
        if (target_idx < 0) {
            target_idx = static_cast<int>(slot.id - 1U);
        }
    } else {
        for (size_t i = 0; i < kMaxAlarms; ++i) {
            if (store_.slots[i].id == 0U) {
                target_idx = static_cast<int>(i);
                slot.id = static_cast<uint8_t>(i + 1U);
                break;
            }
        }
    }

    if (target_idx < 0) {
        xSemaphoreGive(mutex_);
        return false;
    }
    store_.slots[target_idx] = slot;
    SaveStoreToNvs(store_);
    xSemaphoreGive(mutex_);
    return true;
}

bool DeskbotRtcScheduler::DeleteAlarm(uint8_t id) {
    if (!initialized_ || id == 0U || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    bool found = false;
    for (size_t i = 0; i < kMaxAlarms; ++i) {
        if (store_.slots[i].id == id) {
            std::memset(&store_.slots[i], 0, sizeof(AlarmSlot));
            found = true;
            break;
        }
    }
    if (found) {
        SaveStoreToNvs(store_);
    }
    xSemaphoreGive(mutex_);
    return found;
}

bool DeskbotRtcScheduler::ClearAlarmsFrom(uint8_t first_slot_id) {
    if (!initialized_ || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    bool dirty = false;
    for (size_t i = 0; i < kMaxAlarms; ++i) {
        if (store_.slots[i].id >= first_slot_id && store_.slots[i].id != 0U) {
            std::memset(&store_.slots[i], 0, sizeof(AlarmSlot));
            dirty = true;
        }
    }
    if (dirty) {
        SaveStoreToNvs(store_);
    }
    xSemaphoreGive(mutex_);
    return true;
}

AlarmSoundConfigNvs DeskbotRtcScheduler::GetSoundConfig() const {
    if (!initialized_ || mutex_ == nullptr) {
        return MakeDefaultSoundConfig();
    }
    AlarmSoundConfigNvs out = MakeDefaultSoundConfig();
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
        out = sound_cfg_;
        xSemaphoreGive(mutex_);
    }
    return out;
}

bool DeskbotRtcScheduler::SetSoundConfig(AlarmSoundConfigNvs cfg) {
    if (!initialized_ || mutex_ == nullptr) {
        return false;
    }
    cfg = SanitizeSoundConfig(cfg);
    if (!SaveSoundConfigToNvs(cfg)) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
        sound_cfg_ = cfg;
        xSemaphoreGive(mutex_);
    }
    return true;
}

bool DeskbotRtcScheduler::EnableAlarm(uint8_t id, bool enabled) {
    if (!initialized_ || id == 0U || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    bool found = false;
    for (size_t i = 0; i < kMaxAlarms; ++i) {
        if (store_.slots[i].id == id) {
            store_.slots[i].enabled = enabled ? 1U : 0U;
            found = true;
            break;
        }
    }
    if (found) {
        SaveStoreToNvs(store_);
    }
    xSemaphoreGive(mutex_);
    return found;
}

bool DeskbotRtcScheduler::SetCountdownTimer(uint32_t minutes, const char* label, const char* sound_path) {
    if (!initialized_ || minutes == 0U || minutes > 1440U) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    timer_deadline_us_ = esp_timer_get_time() + static_cast<int64_t>(minutes) * 60000000LL;
    std::snprintf(timer_label_, sizeof(timer_label_), "%.23s",
                  (label != nullptr && label[0] != '\0') ? label : "Timer");
    const char* default_notify =
        (sound_cfg_.notify_sound[0] != '\0') ? sound_cfg_.notify_sound : "notify/timer_finish_01.ogg";
    std::snprintf(timer_sound_, sizeof(timer_sound_), "%.47s",
                  (sound_path != nullptr && sound_path[0] != '\0') ? sound_path : default_notify);
    xSemaphoreGive(mutex_);
    return true;
}

void DeskbotRtcScheduler::CancelCountdownTimer() {
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    timer_deadline_us_ = 0LL;
    timer_label_[0] = '\0';
    timer_sound_[0] = '\0';
    xSemaphoreGive(mutex_);
}

bool DeskbotRtcScheduler::GetActiveTimerInfo(uint32_t& out_remaining_sec,
                                             char* out_label,
                                             size_t label_sz) const {
    out_remaining_sec = 0U;
    if (out_label != nullptr && label_sz > 0U) {
        out_label[0] = '\0';
    }
    if (!initialized_ || mutex_ == nullptr || xSemaphoreTake(mutex_, pdMS_TO_TICKS(20)) != pdTRUE) {
        return false;
    }
    const int64_t now_us = esp_timer_get_time();
    const bool active = (timer_deadline_us_ > now_us);
    if (active) {
        out_remaining_sec = static_cast<uint32_t>((timer_deadline_us_ - now_us + 999999LL) / 1000000LL);
        if (out_label != nullptr && label_sz > 0U) {
            std::snprintf(out_label, label_sz, "%.23s", timer_label_[0] ? timer_label_ : "Hẹn giờ");
        }
    }
    xSemaphoreGive(mutex_);
    return active;
}

bool DeskbotRtcScheduler::Snooze(uint8_t minutes) {
    if (!initialized_ || minutes == 0U || minutes > 60U) {
        return false;
    }
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }
    ringing_ = false;
    snooze_deadline_us_ = esp_timer_get_time() + static_cast<int64_t>(minutes) * 60000000LL;
    xSemaphoreGive(mutex_);
    return true;
}

void DeskbotRtcScheduler::Dismiss() {
    if (!initialized_ || xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) != pdTRUE) {
        return;
    }
    ringing_ = false;
    snooze_deadline_us_ = 0LL;
    xSemaphoreGive(mutex_);
}

void DeskbotRtcScheduler::Tick1Hz(RtcTriggerEvent& out_event) {
    std::memset(&out_event, 0, sizeof(out_event));
    if (!initialized_ || xSemaphoreTake(mutex_, pdMS_TO_TICKS(20)) != pdTRUE) {
        return;
    }

    const int64_t now_us = esp_timer_get_time();

    // 1. Check countdown timer
    if (timer_deadline_us_ > 0LL && now_us >= timer_deadline_us_) {
        timer_deadline_us_ = 0LL;
        out_event.triggered = true;
        out_event.kind = 1U;
        out_event.id = 0U;
        out_event.volume_pct = sound_cfg_.notify_volume_pct;
        std::snprintf(out_event.label, sizeof(out_event.label), "%.23s", timer_label_);
        std::snprintf(out_event.sound_path, sizeof(out_event.sound_path), "%.47s",
                      timer_sound_[0] ? timer_sound_ : (sound_cfg_.notify_sound[0] ? sound_cfg_.notify_sound : "notify/timer_finish_01.ogg"));
        std::snprintf(out_event.scenario_family, sizeof(out_event.scenario_family), "%s", "celebrate_win");
        xSemaphoreGive(mutex_);
        return;
    }

    // 2. Check active snooze
    if (snooze_deadline_us_ > 0LL && now_us >= snooze_deadline_us_) {
        snooze_deadline_us_ = 0LL;
        ringing_ = true;
        out_event.triggered = true;
        out_event.kind = last_ring_kind_;
        out_event.id = last_ring_id_;
        out_event.volume_pct = last_ring_vol_;
        std::snprintf(out_event.label, sizeof(out_event.label), "%.23s", last_ring_label_);
        std::snprintf(out_event.sound_path, sizeof(out_event.sound_path), "%.47s",
                      (last_ring_sound_[0] != '\0') ? last_ring_sound_ : "alarms/apple_reflection_glow.ogg");
        std::snprintf(out_event.scenario_family, sizeof(out_event.scenario_family), "%.23s",
                      (last_ring_scen_[0] != '\0') ? last_ring_scen_ : "morning_wakeup");
        xSemaphoreGive(mutex_);
        return;
    }

    // 3. Check calendar wall-clock schedule
    timeval tv{};
    gettimeofday(&tv, nullptr);
    const int64_t utc_epoch = static_cast<int64_t>(tv.tv_sec);
    MaybeSyncRtcFromSystemLocked(utc_epoch);

    if (utc_epoch >= kMinValidEpoch2024) {
        const int64_t local_epoch = utc_epoch + static_cast<int64_t>(store_.tz_offset_min) * 60LL;
        const int64_t min_key = local_epoch / 60LL;
        if (min_key != last_checked_min_key_) {
            last_checked_min_key_ = min_key;
            struct tm local_tm{};
            EpochToUtcTm(local_epoch, local_tm);
            const uint8_t wbit = static_cast<uint8_t>(1U << std::clamp(local_tm.tm_wday, 0, 6));
            bool dirty = false;

            for (size_t i = 0; i < kMaxAlarms; ++i) {
                AlarmSlot& s = store_.slots[i];
                if (s.id == 0U || s.enabled == 0U) {
                    continue;
                }
                if (s.hour != static_cast<uint8_t>(local_tm.tm_hour) ||
                    s.minute != static_cast<uint8_t>(local_tm.tm_min)) {
                    continue;
                }
                if (s.days_mask != 0U && (s.days_mask & wbit) == 0U) {
                    continue;
                }
                if (!out_event.triggered) {
                    out_event.triggered = true;
                    out_event.kind = s.kind;
                    out_event.id = s.id;
                    out_event.volume_pct = s.volume_pct;
                    std::snprintf(out_event.label, sizeof(out_event.label), "%.23s", s.label);
                    std::snprintf(out_event.sound_path, sizeof(out_event.sound_path), "%.47s", s.sound_path);
                    std::snprintf(out_event.scenario_family, sizeof(out_event.scenario_family), "%.23s", s.scenario_family);

                    if (s.kind == 0U) {
                        ringing_ = true;
                    }
                    last_ring_id_ = s.id;
                    last_ring_kind_ = s.kind;
                    last_ring_vol_ = s.volume_pct;
                    std::snprintf(last_ring_label_, sizeof(last_ring_label_), "%.23s", s.label);
                    std::snprintf(last_ring_sound_, sizeof(last_ring_sound_), "%.47s", s.sound_path);
                    std::snprintf(last_ring_scen_, sizeof(last_ring_scen_), "%.23s", s.scenario_family);
                }
                if (s.days_mask == 0U) {
                    s.enabled = 0U;
                    dirty = true;
                }
            }
            if (dirty) {
                SaveStoreToNvs(store_);
            }
        }
    }

    if (!out_event.triggered && utc_epoch >= kMinValidEpoch2024) {
        bool dated_dirty = false;
        for (auto& event : dated_events_) {
            if (event.epoch_utc < kMinValidEpoch2024 || utc_epoch < event.epoch_utc) continue;
            // Avoid ringing for expired events when a robot was offline or its clock was corrected.
            if (utc_epoch-event.epoch_utc < 60) {
                out_event.triggered = true;
                out_event.dated = true;
                out_event.kind = 1U;
                out_event.volume_pct = sound_cfg_.notify_volume_pct;
                std::snprintf(out_event.label,sizeof(out_event.label),"%s",event.label);
                std::snprintf(out_event.sound_path,sizeof(out_event.sound_path),"%.47s",
                              sound_cfg_.notify_sound[0] ? sound_cfg_.notify_sound : "notify/timer_finish_01.ogg");
                std::snprintf(out_event.scenario_family,sizeof(out_event.scenario_family),"greet_hello");
            }
            event = {};
            dated_dirty = true;
            if (out_event.triggered) break;
        }
        if (dated_dirty) SaveDatedEvents(dated_events_);
    }
    xSemaphoreGive(mutex_);
}

std::string DeskbotRtcScheduler::GetStatusJson() const {
    if (!initialized_ || mutex_ == nullptr) {
        return "{}";
    }
    std::string out;
    if (xSemaphoreTake(mutex_, pdMS_TO_TICKS(100)) == pdTRUE) {
        timeval tv{};
        gettimeofday(&tv, nullptr);
        const int64_t utc_epoch = static_cast<int64_t>(tv.tv_sec);
        const bool time_valid = (utc_epoch >= kMinValidEpoch2024);
        struct tm local_tm{};
        EpochToUtcTm(utc_epoch + static_cast<int64_t>(store_.tz_offset_min) * 60LL, local_tm);

        const int64_t now_us = esp_timer_get_time();
        const int32_t timer_sec = (timer_deadline_us_ > now_us)
                                      ? static_cast<int32_t>((timer_deadline_us_ - now_us) / 1000000LL)
                                      : 0;
        const int32_t snooze_sec = (snooze_deadline_us_ > now_us)
                                       ? static_cast<int32_t>((snooze_deadline_us_ - now_us) / 1000000LL)
                                       : 0;

        char hdr[240]{};
        std::snprintf(hdr, sizeof(hdr),
                      "{\"rtc_present\":%s,\"time_valid\":%s,\"epoch_utc\":%lld,\"local_time\":\"%04d-%02d-%02d %02d:%02d:%02d\","
                      "\"tz_offset_min\":%d,\"ringing\":%s,\"timer_sec\":%ld,\"snooze_sec\":%ld,\"alarms\":[",
                      rtc_dev_ ? "true" : "false",
                      time_valid ? "true" : "false",
                      static_cast<long long>(utc_epoch),
                      local_tm.tm_year + 1900,
                      local_tm.tm_mon + 1,
                      local_tm.tm_mday,
                      local_tm.tm_hour,
                      local_tm.tm_min,
                      local_tm.tm_sec,
                      static_cast<int>(store_.tz_offset_min),
                      ringing_ ? "true" : "false",
                      static_cast<long>(timer_sec),
                      static_cast<long>(snooze_sec));
        out = hdr;

        bool first = true;
        for (size_t i = 0; i < kMaxAlarms; ++i) {
            const auto& s = store_.slots[i];
            if (s.id == 0U) {
                continue;
            }
            if (!first) {
                out += ",";
            }
            first = false;
            char item[256]{};
            std::snprintf(item, sizeof(item),
                          "{\"id\":%u,\"enabled\":%s,\"time\":\"%02u:%02u\",\"days\":%u,"
                          "\"kind\":%u,\"vol\":%u,\"label\":\"%.23s\",\"sound\":\"%.47s\",\"scenario\":\"%.23s\"}",
                          static_cast<unsigned>(s.id),
                          s.enabled ? "true" : "false",
                          static_cast<unsigned>(s.hour),
                          static_cast<unsigned>(s.minute),
                          static_cast<unsigned>(s.days_mask),
                          static_cast<unsigned>(s.kind),
                          static_cast<unsigned>(s.volume_pct),
                          s.label,
                          s.sound_path,
                          s.scenario_family);
            out += item;
        }
        out += "],\"sound_config\":{";
        char sc_buf[192]{};
        std::snprintf(sc_buf, sizeof(sc_buf),
                      "\"alarm_sound\":\"%.47s\",\"notify_sound\":\"%.47s\","
                      "\"alarm_volume_pct\":%u,\"notify_volume_pct\":%u}}",
                      sound_cfg_.alarm_sound,
                      sound_cfg_.notify_sound,
                      static_cast<unsigned>(sound_cfg_.alarm_volume_pct),
                      static_cast<unsigned>(sound_cfg_.notify_volume_pct));
        out += sc_buf;
        xSemaphoreGive(mutex_);
    }
    return out.empty() ? std::string("{}") : out;
}

} // namespace deskbot_fw
