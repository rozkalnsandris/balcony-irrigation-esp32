#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "ha_fresh_offer_policy.h"

namespace local_watering {

// Pure candidate policy, not connected to MQTT, flash storage or GPIO.
// HA sends one non-retained, time-bounded request after its weather check.
constexpr std::uint64_t kEarliestUnix = 1700000000ULL;
constexpr std::uint64_t kMaxAgeSeconds = 5U;
constexpr std::size_t kRequestLength = 18U;  // water45: + 10 digits

// Encode callback uptime seconds plus one; zero means no event. Reject
// negative or out-of-range uptime rather than allowing a wrapped tick.
constexpr std::uint32_t kInvalidSyncEvent = UINT32_MAX;
constexpr std::int64_t kMicrosPerSecond = 1000000LL;
inline std::uint32_t syncEventTick(std::int64_t mono) {
  if (mono < 0 || mono / kMicrosPerSecond >= UINT32_MAX - 1ULL)
    return kInvalidSyncEvent;
  return static_cast<std::uint32_t>(mono / kMicrosPerSecond) + 1U;
}
inline bool syncEventFresh(std::uint32_t event, std::int64_t mono) {
  const auto now = syncEventTick(mono);
  // Same or adjacent second: actual callback-to-observation delay <2 s.
  return event != 0U && event != kInvalidSyncEvent &&
         now != kInvalidSyncEvent && now >= event && now - event <= 1U;
}
inline std::int64_t syncEventFloor(std::uint32_t event) {
  return static_cast<std::int64_t>(event - 1U) * kMicrosPerSecond;
}

struct Request {
  std::uint64_t sentAt = 0U;
  std::uint32_t receivedMs = 0U;
  std::uint32_t epoch = 0U;
};

inline bool decode(bool fromHA, bool retained, const char* bytes,
                   std::size_t size, std::uint32_t receivedMs,
                   std::uint32_t epoch, Request& out) {
  out = {};
  if (!fromHA || retained || bytes == nullptr || size != kRequestLength ||
      std::memcmp(bytes, "water45:", 8U) != 0) return false;
  std::uint64_t sent = 0U;
  for (std::size_t i = 8U; i < size; ++i) {
    if (bytes[i] < '0' || bytes[i] > '9') return false;
    sent = sent * 10U + static_cast<unsigned>(bytes[i] - '0');
  }
  if (sent < kEarliestUnix) return false;
  out = {sent, receivedMs, epoch};
  return true;
}

// The production adapter must supply a synchronized, rollback-checked
// Europe/Berlin clock and an ordered local-day key (nonzero calendar ordinal).
// A plausible Unix timestamp alone is NOT verified time.
struct Snapshot {
  std::uint64_t unixSeconds = 0U;
  std::uint64_t dayStartUnix = 0U;
  std::uint64_t dayEndUnix = 0U;
  std::uint32_t day = 0U;
  std::uint32_t millis = 0U;
  std::uint32_t epoch = 0U;
  bool clockVerified = false;
  bool readyAndOff = false;
  bool stopInhibited = true;
};

inline bool current(const Request& request, const Snapshot& s) {
  if (!s.clockVerified || !s.readyAndOff || s.stopInhibited || s.day == 0U ||
      s.dayStartUnix < kEarliestUnix ||
      s.dayEndUnix <= s.dayStartUnix ||
      s.dayEndUnix - s.dayStartUnix < 23U * 3600U ||
      s.dayEndUnix - s.dayStartUnix > 25U * 3600U ||
      s.unixSeconds < s.dayStartUnix || s.unixSeconds >= s.dayEndUnix ||
      request.sentAt < s.dayStartUnix || request.sentAt > s.unixSeconds ||
      s.unixSeconds - request.sentAt >= kMaxAgeSeconds) return false;
  return ha_bounded_watering::queueFresh(s.millis, request.receivedMs,
                                          request.epoch, s.epoch);
}

inline bool sameWindow(const Request& request, const Snapshot& first,
                       const Snapshot& next) {
  return current(request, next) && next.day == first.day &&
         next.dayStartUnix == first.dayStartUnix &&
         next.dayEndUnix == first.dayEndUnix &&
         next.unixSeconds >= first.unixSeconds;
}

// Commissioning only: a separate exact, non-retained request on the HA
// route. A zero configured day disables this path in ordinary builds.
inline bool decodeBootstrap(bool fromHA, bool retained, const char* bytes,
                            std::size_t size, std::uint32_t receivedMs,
                            std::uint32_t epoch, Request& out) {
  out = {};
  if (!fromHA || retained || bytes == nullptr || size != kRequestLength ||
      std::memcmp(bytes, "nvsseed:", 8U) != 0) return false;
  std::uint64_t sent = 0U;
  for (std::size_t i = 8U; i < size; ++i) {
    if (bytes[i] < '0' || bytes[i] > '9') return false;
    sent = sent * 10U + static_cast<unsigned>(bytes[i] - '0');
  }
  if (sent < kEarliestUnix) return false;
  out = {sent, receivedMs, epoch};
  return true;
}

inline bool bootstrapEligible(const Request& request, const Snapshot& s,
                              std::uint32_t configuredDay, bool actualStop,
                              bool attempted, bool releaseApproved) {
  // No replay of a still-fresh request across reboot: require at least
  // ten seconds of uptime, longer than the entire request lifetime.
  // The boot-day watering inhibit is deliberately NOT cleared or changed.
  return configuredDay != 0U && s.day == configuredDay &&
         !actualStop && !attempted && !releaseApproved &&
         s.clockVerified && s.readyAndOff && s.millis >= 10000U &&
         s.dayStartUnix >= kEarliestUnix && s.dayEndUnix > s.dayStartUnix &&
         s.dayEndUnix - s.dayStartUnix >= 23U * 3600U &&
         s.dayEndUnix - s.dayStartUnix <= 25U * 3600U &&
         s.unixSeconds >= s.dayStartUnix && s.unixSeconds < s.dayEndUnix &&
         request.sentAt >= s.dayStartUnix && request.sentAt <= s.unixSeconds &&
         s.unixSeconds - request.sentAt < kMaxAgeSeconds &&
         ha_bounded_watering::queueFresh(s.millis, request.receivedMs,
                                         request.epoch, s.epoch);
}

// Durable high-water mark: an unavailable or uninitialized store is blocked,
// never silently initialized from a command. STOP must persist a same-day
// inhibit or keep the controller inhibited until explicit recovery.
struct DayRecord {
  bool verified = false;
  std::uint32_t lastBlockedDay = 0U;
};

inline bool mayReserve(const DayRecord& record, std::uint32_t day) {
  return record.verified && record.lastBlockedDay != 0U &&
         day > record.lastBlockedDay;
}

inline bool qualifies(const ha_fresh_offer::Scan& scan) {
  if (!scan.complete()) return false;
  unsigned dry = 0U, wet = 0U, unknown = 0U;
  for (std::size_t i = 0; i < ha_fresh_offer::kSampleCount; ++i) {
    switch (scan.codes()[i]) {
      case 'D': ++dry; break;
      case 'W': ++wet; break;
      case 'U': ++unknown; break;
      default: return false;  // M and unexpected categories block.
    }
  }
  return unknown <= 2U && dry >= 2U && wet + unknown < 8U;
}

// Leave at least one whole second of wall-clock slack (integer timestamp)
// and 100 ms of queue slack for the existing final hardware guard.
inline bool finalFresh(const Request& request, const Snapshot& checked,
                       const Snapshot& now) {
  return sameWindow(request, checked, now) &&
         now.unixSeconds - request.sentAt < kMaxAgeSeconds - 1U &&
         static_cast<std::uint32_t>(now.millis - request.receivedMs) <
             ha_bounded_watering::kMaxQueuedMs - 100U;
}

enum class Outcome : std::uint8_t {
  blocked, storageFault, moistureBlocked, startRefused, started
};

// One straight-line attempt. The adapter must serialize calls, verify durable
// monotonic reservation with no rollback, and keep STOP independent of this
// function. No retries, offer, ticket, network reply or extension here.
// scanFresh uses the existing ordered bounded scan and services urgent STOP.
// startGuarded must recheck request/day/epoch and readiness at the final gate,
// use the original scan-start deadline and existing GPTimer OFF protection.
// Its true result means software start only, not physical pump feedback.
template <typename Adapter>
Outcome run(const Request& request, Adapter& adapter) {
  const Snapshot first = adapter.snapshot();
  if (!current(request, first)) return Outcome::blocked;
  if (!mayReserve(adapter.readDay(), first.day)) return Outcome::blocked;
  // Reserve BEFORE scan (including wet/failed scans) and before any ON.
  if (!adapter.reserveDay(first.day)) return Outcome::storageFault;
  const DayRecord reserved = adapter.readDay();
  if (!reserved.verified || reserved.lastBlockedDay != first.day)
    return Outcome::storageFault;

  const Snapshot beforeScan = adapter.snapshot();
  if (!sameWindow(request, first, beforeScan)) return Outcome::blocked;
  ha_fresh_offer::Scan scan;
  if (!adapter.scanFresh(scan, beforeScan.millis, beforeScan.epoch))
    return Outcome::blocked;
  const Snapshot afterScan = adapter.snapshot();
  if (!sameWindow(request, beforeScan, afterScan) ||
      !ha_fresh_offer::scanCurrent(afterScan.millis, beforeScan.millis,
                                   beforeScan.epoch, afterScan.epoch,
                                   afterScan.readyAndOff)) return Outcome::blocked;
  if (!qualifies(scan)) return Outcome::moistureBlocked;
  return adapter.startGuarded(request, afterScan, beforeScan.millis)
      ? Outcome::started : Outcome::startRefused;
}

}  // namespace local_watering
