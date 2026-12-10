#include <unity.h>
#include "local_watering_policy.h"

using namespace local_watering;

void setUp() {}
void tearDown() {}

void test_decode_bootstrap() {
  Request r;
  const char good[] = "nvsseed:1796947200";
  TEST_ASSERT_TRUE(decodeBootstrap(true, false, good, 18, 20000, 4, r));
  TEST_ASSERT_EQUAL_UINT64(1796947200ULL, r.sentAt);
  TEST_ASSERT_FALSE(decodeBootstrap(false, false, good, 18, 20000, 4, r));
  TEST_ASSERT_FALSE(decodeBootstrap(true, true, good, 18, 20000, 4, r));
  TEST_ASSERT_FALSE(decodeBootstrap(true, false, good, 17, 20000, 4, r));
  TEST_ASSERT_FALSE(decodeBootstrap(true, false, "water45:1796947200", 18, 20000, 4, r));
  TEST_ASSERT_FALSE(decodeBootstrap(true, false, "nvsseed:179694720x", 18, 20000, 4, r));
  TEST_ASSERT_FALSE(decode(true, false, good, 18, 20000, 4, r));
}

void test_bootstrap_gate() {
  Snapshot s;
  s.clockVerified = true;
  s.readyAndOff = true;
  s.stopInhibited = true;  // Boot day remains inhibited for watering.
  s.day = 46434;
  s.dayStartUnix = 1796947200;
  s.dayEndUnix = s.dayStartUnix + 86400;
  s.unixSeconds = s.dayStartUnix + 10;
  s.millis = 20000;
  s.epoch = 4;
  Request r{s.unixSeconds - 1, 19900, 4};
  TEST_ASSERT_TRUE(bootstrapEligible(r, s, s.day, false, false, false));
  TEST_ASSERT_TRUE(s.stopInhibited);
  TEST_ASSERT_FALSE(bootstrapEligible(r, s, 0, false, false, false));
  TEST_ASSERT_FALSE(bootstrapEligible(r, s, s.day+1, false, false, false));
  TEST_ASSERT_FALSE(bootstrapEligible(r, s, s.day, true, false, false));
  TEST_ASSERT_FALSE(bootstrapEligible(r, s, s.day, false, true, false));
  TEST_ASSERT_FALSE(bootstrapEligible(r, s, s.day, false, false, true));
  auto bad = s; bad.clockVerified = false;
  TEST_ASSERT_FALSE(bootstrapEligible(r, bad, s.day, false, false, false));
  bad = s; bad.readyAndOff = false;
  TEST_ASSERT_FALSE(bootstrapEligible(r, bad, s.day, false, false, false));
  bad = s; bad.millis = 9999;
  TEST_ASSERT_FALSE(bootstrapEligible(r, bad, s.day, false, false, false));
  bad = s; bad.epoch++;
  TEST_ASSERT_FALSE(bootstrapEligible(r, bad, s.day, false, false, false));
  auto stale = r; stale.sentAt = s.unixSeconds - 5;
  TEST_ASSERT_FALSE(bootstrapEligible(stale, s, s.day, false, false, false));
  stale = r; stale.receivedMs = s.millis - 5000;
  TEST_ASSERT_FALSE(bootstrapEligible(stale, s, s.day, false, false, false));
  stale = r; stale.sentAt = s.unixSeconds + 1;
  TEST_ASSERT_FALSE(bootstrapEligible(stale, s, s.day, false, false, false));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_decode_bootstrap);
  RUN_TEST(test_bootstrap_gate);
  return UNITY_END();
}
