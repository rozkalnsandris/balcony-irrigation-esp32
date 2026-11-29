#include <unity.h>
#include "local_watering_policy.h"

using namespace local_watering;

constexpr std::uint64_t kDayStart = 1800000000ULL;
constexpr std::uint32_t kDay = 20000U;
constexpr char kPayload[] = "water45:1800000100";

void setUp() {}
void tearDown() {}

Snapshot validSnapshot() {
  Snapshot s;
  s.unixSeconds = kDayStart + 100U;
  s.dayStartUnix = kDayStart;
  s.dayEndUnix = kDayStart + 86400U;
  s.day = kDay;
  s.millis = 1000U;
  s.epoch = 7U;
  s.clockVerified = true;
  s.readyAndOff = true;
  s.stopInhibited = false;
  return s;
}

Request validRequest() { return {kDayStart + 100U, 1000U, 7U}; }

void test_sync_event_age() {
  TEST_ASSERT_EQUAL_UINT32(1U, syncEventTick(0));
  TEST_ASSERT_EQUAL_UINT32(11U, syncEventTick(10999999));
  TEST_ASSERT_EQUAL_UINT32(kInvalidSyncEvent, syncEventTick(-1));
  TEST_ASSERT_EQUAL_UINT32(kInvalidSyncEvent, syncEventTick(
      static_cast<std::int64_t>(UINT32_MAX - 1U) * kMicrosPerSecond));
  const auto event = syncEventTick(10000000);
  TEST_ASSERT_TRUE(syncEventFresh(event, 10000000));
  TEST_ASSERT_TRUE(syncEventFresh(event, 11999999));
  TEST_ASSERT_FALSE(syncEventFresh(event, 12000000));
  TEST_ASSERT_FALSE(syncEventFresh(event, 9999999));
  TEST_ASSERT_FALSE(syncEventFresh(0U, 10000000));
  TEST_ASSERT_FALSE(syncEventFresh(kInvalidSyncEvent, 10000000));
  TEST_ASSERT_FALSE(syncEventFresh(event, -1));
  TEST_ASSERT_TRUE(syncEventFloor(event) == 10000000);
}

void test_exact_request() {
  Request r;
  TEST_ASSERT_TRUE(decode(true, false, kPayload, sizeof(kPayload)-1U, 1000U, 7U, r));
  TEST_ASSERT_TRUE(r.sentAt == kDayStart + 100U);
  TEST_ASSERT_EQUAL_UINT32(1000U, r.receivedMs);
  TEST_ASSERT_EQUAL_UINT32(7U, r.epoch);
  TEST_ASSERT_FALSE(decode(false, false, kPayload, sizeof(kPayload)-1U, 0U, 0U, r));
  TEST_ASSERT_TRUE(r.sentAt == 0U);
  TEST_ASSERT_FALSE(decode(true, true, kPayload, sizeof(kPayload)-1U, 0U, 0U, r));
  TEST_ASSERT_FALSE(decode(true, false, kPayload, sizeof(kPayload), 0U, 0U, r));
  TEST_ASSERT_FALSE(decode(true, false, "water45:18000001x0", 18U, 0U, 0U, r));
  TEST_ASSERT_FALSE(decode(true, false, "water45:0000000000", 18U, 0U, 0U, r));
  TEST_ASSERT_FALSE(decode(true, false, "ON", 2U, 0U, 0U, r));
  TEST_ASSERT_FALSE(decode(true, false, nullptr, 18U, 0U, 0U, r));
  char malformed[] = "water45:1800000100";
  malformed[12] = 0;
  TEST_ASSERT_FALSE(decode(true, false, malformed, 18U, 0U, 0U, r));
}

void test_freshness_and_stop() {
  const Request r = validRequest();
  Snapshot s = validSnapshot();
  TEST_ASSERT_TRUE(current(r, s));
  s.unixSeconds += 4U;
  s.millis += 4999U;
  TEST_ASSERT_TRUE(current(r, s));
  ++s.unixSeconds;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.millis += 5000U;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); --s.unixSeconds;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); ++s.epoch;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.stopInhibited = true;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.readyAndOff = false;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.clockVerified = false;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.dayStartUnix = s.unixSeconds + 1U;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.dayEndUnix = s.dayStartUnix;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.day = 0U;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot(); s.dayEndUnix = s.dayStartUnix + 23U * 3600U;
  TEST_ASSERT_TRUE(current(r, s));
  s.dayEndUnix = s.dayStartUnix + 25U * 3600U;
  TEST_ASSERT_TRUE(current(r, s));
  s.dayEndUnix = s.dayStartUnix + 26U * 3600U;
  TEST_ASSERT_FALSE(current(r, s));
  s = validSnapshot();
  Request wrap = r; wrap.receivedMs = 0xfffffff0U; s.millis = 10U;
  TEST_ASSERT_TRUE(current(wrap, s));
}

void test_final_start_slack() {
  const Request r = validRequest();
  const Snapshot first = validSnapshot();
  Snapshot s = first;
  s.unixSeconds += 3U;
  s.millis += 4899U;
  TEST_ASSERT_TRUE(finalFresh(r, first, s));
  ++s.millis;
  TEST_ASSERT_FALSE(finalFresh(r, first, s));
  s = first; s.unixSeconds += 4U;
  TEST_ASSERT_FALSE(finalFresh(r, first, s));
  s = first; ++s.epoch;
  TEST_ASSERT_FALSE(finalFresh(r, first, s));
}

void test_durable_day_and_rollback() {
  TEST_ASSERT_FALSE(mayReserve({false, kDay-1U}, kDay));
  TEST_ASSERT_FALSE(mayReserve({true, 0U}, kDay));
  TEST_ASSERT_FALSE(mayReserve({true, kDay}, kDay));
  TEST_ASSERT_FALSE(mayReserve({true, kDay+1U}, kDay));
  TEST_ASSERT_TRUE(mayReserve({true, kDay-1U}, kDay));
  const Request r = validRequest();
  Snapshot first = validSnapshot(); ++first.unixSeconds;
  const Snapshot earlier = validSnapshot();
  TEST_ASSERT_FALSE(sameWindow(r, first, earlier));
}

const char* category(char code) {
  switch (code) {
    case 'D': return "sauss";
    case 'W': return "mitrs";
    case 'M': return "videjs";
    case 'U': return "";
    default: return "unexpected";
  }
}

bool populate(ha_fresh_offer::Scan& scan, const char* codes) {
  std::size_t i = 0U;
  for (int channel = 0; channel < sensor_enable_policy::kSensorCount; ++channel) {
    if (!sensor_enable_policy::isEnabled(channel)) continue;
    if (codes[i] == 0) return false;
    if (!scan.append(channel, category(codes[i++]))) return false;
  }
  return codes[i] == 0 && scan.complete();
}

bool eligible(const char* codes) {
  ha_fresh_offer::Scan scan;
  return populate(scan, codes) && qualifies(scan);
}

void test_sensor_policy_unchanged() {
  TEST_ASSERT_TRUE(eligible("DDDWWWWWWW"));
  TEST_ASSERT_TRUE(eligible("DDDWWWWWUU"));
  TEST_ASSERT_FALSE(eligible("DDWWWWWWWW"));
  TEST_ASSERT_FALSE(eligible("DDWWWWWWUU"));
  TEST_ASSERT_FALSE(eligible("DDDDWWWUUU"));
  TEST_ASSERT_FALSE(eligible("DDDDWWWWWM"));
  TEST_ASSERT_FALSE(eligible("DDDDWWWWWX"));
  TEST_ASSERT_FALSE(eligible("DDD"));
  TEST_ASSERT_FALSE(eligible("DDDDDDDDDDD"));
  ha_fresh_offer::Scan partial;
  TEST_ASSERT_TRUE(partial.append(0, "sauss"));
  TEST_ASSERT_FALSE(qualifies(partial));
}

struct FakeAdapter {
  Snapshot s = validSnapshot();
  DayRecord record{true, kDay-1U};
  const char* codes = "DDDWWWWWWW";
  bool reserveOk = true;
  bool storeReadbackOk = true;
  bool scanOk = true;
  bool stopDuringScan = false;
  bool rollbackDuringScan = false;
  bool slowScan = false;
  bool startOk = true;
  unsigned reservations = 0U, scans = 0U, starts = 0U;
  std::uint32_t scanStart = 0U, guardedStart = 0U;

  Snapshot snapshot() { return s; }
  DayRecord readDay() { return record; }
  bool reserveDay(std::uint32_t day) {
    ++reservations;
    if (!reserveOk) return false;
    if (storeReadbackOk) record.lastBlockedDay = day;
    return true;
  }
  bool scanFresh(ha_fresh_offer::Scan& scan, std::uint32_t started,
                 std::uint32_t epoch) {
    ++scans;
    scanStart = started;
    if (record.lastBlockedDay != s.day || epoch != s.epoch) return false;
    s.millis += slowScan ? 2000U : 500U;
    if (stopDuringScan) { ++s.epoch; s.stopInhibited = true; }
    if (rollbackDuringScan) --s.unixSeconds;
    return scanOk && populate(scan, codes);
  }
  bool startGuarded(const Request& r, const Snapshot& checked, std::uint32_t started) {
    ++starts;
    guardedStart = started;
    return startOk && sameWindow(r, checked, s) &&
           record.lastBlockedDay == s.day && started == scanStart;
  }
};

void test_one_local_attempt_and_reboot_record() {
  FakeAdapter a;
  TEST_ASSERT_TRUE(run(validRequest(), a) == Outcome::started);
  TEST_ASSERT_EQUAL_UINT32(1U, a.reservations);
  TEST_ASSERT_EQUAL_UINT32(1U, a.scans);
  TEST_ASSERT_EQUAL_UINT32(1U, a.starts);
  TEST_ASSERT_EQUAL_UINT32(1000U, a.guardedStart);
  TEST_ASSERT_TRUE(run(validRequest(), a) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(1U, a.starts);
  FakeAdapter rebooted;
  rebooted.record = a.record;
  TEST_ASSERT_TRUE(run(validRequest(), rebooted) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(0U, rebooted.starts);
}

void test_storage_failures_never_scan_or_start() {
  FakeAdapter a; a.reserveOk = false;
  TEST_ASSERT_TRUE(run(validRequest(), a) == Outcome::storageFault);
  TEST_ASSERT_EQUAL_UINT32(0U, a.scans);
  TEST_ASSERT_EQUAL_UINT32(0U, a.starts);
  FakeAdapter b; b.storeReadbackOk = false;
  TEST_ASSERT_TRUE(run(validRequest(), b) == Outcome::storageFault);
  TEST_ASSERT_EQUAL_UINT32(0U, b.scans);
  TEST_ASSERT_EQUAL_UINT32(0U, b.starts);
  FakeAdapter c; c.record.verified = false;
  TEST_ASSERT_TRUE(run(validRequest(), c) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(0U, c.reservations);
}

void test_scan_stop_and_failure_consume_day() {
  FakeAdapter a; a.stopDuringScan = true;
  TEST_ASSERT_TRUE(run(validRequest(), a) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(kDay, a.record.lastBlockedDay);
  TEST_ASSERT_EQUAL_UINT32(0U, a.starts);
  FakeAdapter b; b.codes = "DDWWWWWWWW";
  TEST_ASSERT_TRUE(run(validRequest(), b) == Outcome::moistureBlocked);
  TEST_ASSERT_TRUE(run(validRequest(), b) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(0U, b.starts);
  FakeAdapter c; c.slowScan = true;
  TEST_ASSERT_TRUE(run(validRequest(), c) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(0U, c.starts);
  FakeAdapter d; d.scanOk = false;
  TEST_ASSERT_TRUE(run(validRequest(), d) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(kDay, d.record.lastBlockedDay);
  FakeAdapter e; e.rollbackDuringScan = true;
  TEST_ASSERT_TRUE(run(validRequest(), e) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(0U, e.starts);
  FakeAdapter f; f.startOk = false;
  TEST_ASSERT_TRUE(run(validRequest(), f) == Outcome::startRefused);
  TEST_ASSERT_TRUE(run(validRequest(), f) == Outcome::blocked);
  TEST_ASSERT_EQUAL_UINT32(1U, f.starts);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sync_event_age);
  RUN_TEST(test_exact_request);
  RUN_TEST(test_freshness_and_stop);
  RUN_TEST(test_durable_day_and_rollback);
  RUN_TEST(test_final_start_slack);
  RUN_TEST(test_sensor_policy_unchanged);
  RUN_TEST(test_one_local_attempt_and_reboot_record);
  RUN_TEST(test_storage_failures_never_scan_or_start);
  RUN_TEST(test_scan_stop_and_failure_consume_day);
  return UNITY_END();
}
