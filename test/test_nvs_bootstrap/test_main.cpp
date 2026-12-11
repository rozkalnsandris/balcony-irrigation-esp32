#include <unity.h>
#include "local_watering_policy.h"

using namespace local_watering;

void setUp() {}
void tearDown() {}

void test_no_mqtt_seed_command() {
  Request r;
  TEST_ASSERT_FALSE(decode(true, false, "nvsseed:1796947200", 18, 20000, 4, r));
}

void test_bootstrap_gate() {
  Snapshot s;
  s.clockVerified = true;
  s.readyAndOff = true;
  s.stopInhibited = true; // Boot-day watering inhibit remains in force.
  s.day = 46434;
  s.dayStartUnix = 1796947200;
  s.dayEndUnix = s.dayStartUnix + 86400;
  s.unixSeconds = s.dayStartUnix + 10;
  constexpr int64_t uptime = 20000000;
  TEST_ASSERT_TRUE(bootstrapEligible(s, s.day, uptime, false, false, false));
  TEST_ASSERT_TRUE(s.stopInhibited);
  TEST_ASSERT_FALSE(bootstrapEligible(s, 0, uptime, false, false, false));
  TEST_ASSERT_FALSE(bootstrapEligible(s, s.day+1, uptime, false, false, false));
  TEST_ASSERT_FALSE(bootstrapEligible(s, s.day, uptime, true, false, false));
  TEST_ASSERT_FALSE(bootstrapEligible(s, s.day, uptime, false, true, false));
  TEST_ASSERT_FALSE(bootstrapEligible(s, s.day, uptime, false, false, true));
  TEST_ASSERT_FALSE(bootstrapEligible(s, s.day, -1, false, false, false));
  TEST_ASSERT_FALSE(bootstrapEligible(s, s.day, kBootstrapMaxUptimeUs, false, false, false));
  auto bad = s; bad.clockVerified = false;
  TEST_ASSERT_FALSE(bootstrapEligible(bad, s.day, uptime, false, false, false));
  bad = s; bad.readyAndOff = false;
  TEST_ASSERT_FALSE(bootstrapEligible(bad, s.day, uptime, false, false, false));
  bad = s; bad.unixSeconds = s.dayEndUnix;
  TEST_ASSERT_FALSE(bootstrapEligible(bad, s.day, uptime, false, false, false));
  bad = s; bad.dayEndUnix = s.dayStartUnix + 3600;
  TEST_ASSERT_FALSE(bootstrapEligible(bad, s.day, uptime, false, false, false));
}

struct Adapter {
  bool pendingState = true;
  bool consumeOK = true;
  bool recheckOK = true;
  unsigned pendingCalls = 0, consumeCalls = 0, recheckCalls = 0, seedCalls = 0;
  uint32_t seededDay = 0;
  const char* result = "seeded";
  bool pending() { ++pendingCalls; return pendingState; }
  bool consume() {
    ++consumeCalls;
    if (consumeOK) pendingState = false;
    return consumeOK;
  }
  bool stillEligible(uint32_t) { ++recheckCalls; return recheckOK; }
  const char* seed(uint32_t d) {
    ++seedCalls; seededDay = d; return result;
  }
};

void test_durable_consumption_before_seed() {
  Adapter a;
  constexpr uint32_t day = 46434;
  TEST_ASSERT_EQUAL_STRING("seeded", bootstrapOnce(a, day));
  TEST_ASSERT_EQUAL_UINT32(1, a.consumeCalls);
  TEST_ASSERT_EQUAL_UINT32(1, a.recheckCalls);
  TEST_ASSERT_EQUAL_UINT32(1, a.seedCalls);
  TEST_ASSERT_EQUAL_UINT32(day, a.seededDay);
  // Model reset with already-consumed persistent OTA state.
  Adapter reboot;
  reboot.pendingState = a.pendingState;
  TEST_ASSERT_EQUAL_STRING("not_pending", bootstrapOnce(reboot, day));
  TEST_ASSERT_EQUAL_UINT32(0, reboot.consumeCalls);
  TEST_ASSERT_EQUAL_UINT32(0, reboot.seedCalls);
}

void test_refuse_uncertainty() {
  Adapter a; a.pendingState = false;
  TEST_ASSERT_EQUAL_STRING("not_pending", bootstrapOnce(a, 46434));
  TEST_ASSERT_EQUAL_UINT32(0, a.consumeCalls);
  TEST_ASSERT_EQUAL_UINT32(0, a.seedCalls);
  Adapter b; b.consumeOK = false;
  TEST_ASSERT_EQUAL_STRING("ota_uncertain", bootstrapOnce(b, 46434));
  TEST_ASSERT_EQUAL_UINT32(0, b.recheckCalls);
  TEST_ASSERT_EQUAL_UINT32(0, b.seedCalls);
  Adapter c; c.recheckOK = false;
  TEST_ASSERT_EQUAL_STRING("refused", bootstrapOnce(c, 46434));
  TEST_ASSERT_EQUAL_UINT32(0, c.seedCalls);
  TEST_ASSERT_FALSE(c.pendingState);
  Adapter d; d.result = "uncertain";
  TEST_ASSERT_EQUAL_STRING("uncertain", bootstrapOnce(d, 46434));
  TEST_ASSERT_EQUAL_UINT32(1, d.seedCalls);
  TEST_ASSERT_FALSE(d.pendingState);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_no_mqtt_seed_command);
  RUN_TEST(test_bootstrap_gate);
  RUN_TEST(test_durable_consumption_before_seed);
  RUN_TEST(test_refuse_uncertainty);
  return UNITY_END();
}
