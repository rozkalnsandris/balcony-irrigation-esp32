#pragma once

#include "local_watering_policy.h"

#if BALCONY_HA_BOUNDED_PROTOCOL
#include <Arduino.h>
#include <atomic>
#include <sys/time.h>
#include <time.h>
#include "esp_sntp.h"
#include "esp_timer.h"
#include "nvs.h"

namespace local_watering {

// Single loop-task observer; the SNTP callback only signals a sync event.
// No flash, network, or GPIO work in the callback. Fail closed for observed
// rollback/jumps; SNTP does not authenticate the clock.
class Clock {
 public:
  void registerSyncCallback() {
    esp_sntp_set_time_sync_notification_cb(onSync);
  }

  bool read(Snapshot& s) {
    s.clockVerified = false;
    if (fault_) return false;
    const uint32_t event = syncEvent_.exchange(0U);
    const bool synced = event != 0U;
    if (!anchored_ && !synced) return false;
    timeval tv{};
    const int64_t mono = esp_timer_get_time();
    if (synced && !syncEventFresh(event, mono)) return fail();
    if (gettimeofday(&tv, nullptr) != 0 || tv.tv_sec < static_cast<time_t>(kEarliestUnix) ||
        tv.tv_sec > 9999999999LL || tv.tv_usec < 0 || tv.tv_usec >= 1000000 ||
        mono < 0) return fail();
    const int64_t wall = static_cast<int64_t>(tv.tv_sec) * 1000000LL + tv.tv_usec;
    if (anchored_) {
      const int64_t expected = anchorWall_ + (mono - anchorMono_);
      if (mono < lastMono_ || wall < lastWall_ ||
          wall < expected - 2000000LL || wall > expected + 2000000LL)
        return fail();
      if (!synced && mono - lastSyncMono_ > 7200000000LL) return false;
    }
    if (synced) {
      anchored_ = true;
      anchorWall_ = wall;
      anchorMono_ = mono;
      // Use callback time (rounded down), not consumption time, for age.
      lastSyncMono_ = syncEventFloor(event);
    }
    lastMono_ = mono;
    lastWall_ = wall;
    const time_t now = tv.tv_sec;
    struct tm local{};
    if (localtime_r(&now, &local) == nullptr || local.tm_year < 123 ||
        local.tm_yday < 0 || local.tm_yday > 365) return fail();
    const auto day = static_cast<uint32_t>(local.tm_year * 366 + local.tm_yday + 1);
    if (bootDay_ == 0U) bootDay_ = day;
    if (day < lastDay_) return fail();
    lastDay_ = day;
    local.tm_hour = 0; local.tm_min = 0; local.tm_sec = 0;
    local.tm_isdst = -1;
    struct tm next = local;
    ++next.tm_mday;
    const time_t start = mktime(&local);
    const time_t end = mktime(&next);
    if (start < static_cast<time_t>(kEarliestUnix) || end <= start ||
        end - start < 23 * 3600 || end - start > 25 * 3600 ||
        now < start || now >= end) return fail();
    s.unixSeconds = static_cast<uint64_t>(now);
    s.dayStartUnix = static_cast<uint64_t>(start);
    s.dayEndUnix = static_cast<uint64_t>(end);
    s.day = day;
    s.clockVerified = true;
    return true;
  }

  bool bootDayBlocked(uint32_t day) const {
    return bootDay_ == 0U || day <= bootDay_;
  }

 private:
  static void onSync(timeval*) {
    syncEvent_.store(syncEventTick(esp_timer_get_time()));
  }
  inline static std::atomic<uint32_t> syncEvent_{0U};
  bool fail() { fault_ = true; return false; }
  bool fault_ = false, anchored_ = false;
  int64_t anchorWall_ = 0, anchorMono_ = 0, lastSyncMono_ = 0;
  int64_t lastWall_ = 0, lastMono_ = 0;
  uint32_t bootDay_ = 0, lastDay_ = 0;
};

// Observation only: do not call DayStore::read(), which updates its
// high-water mark and fault latch. This is a raw typed-record diagnostic,
// not a verified day, storage health or admission result.
inline const char* readBlockedDayDiagnostic(uint32_t& day) {
  day = 0U;
  nvs_handle_t h;
  const auto opened = nvs_open("localwatering", NVS_READONLY, &h);
  if (opened == ESP_ERR_NVS_NOT_FOUND) return "missing";
  if (opened != ESP_OK) return "read_error";
  uint32_t value = 0U;
  const auto status = nvs_get_u32(h, "blockedday", &value);
  nvs_close(h);
  if (status == ESP_ERR_NVS_NOT_FOUND) return "missing";
  if (status == ESP_ERR_NVS_TYPE_MISMATCH) return "type_mismatch";
  if (status != ESP_OK) return "read_error";
  if (value == 0U) return "zero";
  day = value;
  return "present";
}

// Commissioning primitive, called only after the separate one-shot gate.
// No overwrite, erase, partition initialization or retry. NVS_READWRITE
// can create the namespace; the key must still be absent on that handle.
inline const char* seedMissingBlockedDay(uint32_t day) {
  uint32_t observed = 0U;
  if (day == 0U ||
      std::strcmp(readBlockedDayDiagnostic(observed), "missing") != 0)
    return "refused";
  nvs_handle_t h;
  if (nvs_open("localwatering", NVS_READWRITE, &h) != ESP_OK)
    return "uncertain";
  const auto found = nvs_find_key(h, "blockedday", nullptr);
  if (found != ESP_ERR_NVS_NOT_FOUND) {
    nvs_close(h);
    return found == ESP_OK ? "refused" : "uncertain";
  }
  const bool committed = nvs_set_u32(h, "blockedday", day) == ESP_OK &&
                         nvs_commit(h) == ESP_OK;
  nvs_close(h);
  if (!committed) return "uncertain";
  const char* result = readBlockedDayDiagnostic(observed);
  return std::strcmp(result, "present") == 0 && observed == day
      ? "seeded" : "uncertain";
}

// No initialization, erase, default or retry. Bootstrap and NVS identity
// must be reviewed separately. The boot-day inhibit covers a reset before
// a commit; a storage failure latches until reset and then blocks that day.
class DayStore {
 public:
  DayRecord read() {
    if (fault_) return {};
    nvs_handle_t h;
    if (nvs_open("localwatering", NVS_READONLY, &h) != ESP_OK) return fail();
    uint32_t value = 0U;
    const esp_err_t status = nvs_get_u32(h, "blockedday", &value);
    nvs_close(h);
    if (status != ESP_OK || value == 0U || value < lastSeen_) return fail();
    lastSeen_ = value;
    return {true, value};
  }

  bool reserve(uint32_t day) {
    const auto old = read();
    if (!mayReserve(old, day)) return false;
    nvs_handle_t h;
    if (nvs_open("localwatering", NVS_READWRITE, &h) != ESP_OK) {
      fail(); return false;
    }
    uint32_t current = 0U;
    const bool written = nvs_get_u32(h, "blockedday", &current) == ESP_OK &&
        current == old.lastBlockedDay &&
        nvs_set_u32(h, "blockedday", day) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!written) { fail(); return false; }
    const auto confirmed = read();
    if (!confirmed.verified || confirmed.lastBlockedDay != day) {
      fail(); return false;
    }
    return true;
  }

 private:
  DayRecord fail() { fault_ = true; return {}; }
  bool fault_ = false;
  uint32_t lastSeen_ = 0U;
};

}  // namespace local_watering
#endif
