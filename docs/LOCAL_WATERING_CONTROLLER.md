# Simplified local watering candidate (#79)

Build-only firmware candidate integration. No installed firmware, HA
configuration, device or physical behavior changes. Candidate starts are
hard-inhibited in source. The matching HA reference (RPi5_main PR #1566,
merged source `119c5e1f072f9a49bbee645a87e6ee20a6c51bd6`) retains all five
hard inhibits; the #75 acceptance-scope documentation merged in PR #90, but device qualification and release are outstanding. The standalone photo task #2 is retired; actual physical evidence remains required for candidate release.

## One owner for each decision

HA handles schedule (11:00 Europe/Berlin), current weather/frost checks and
Telegram. ESP32 performs the complete fresh ten-sensor scan, owns the daily
attempt marker, decides whether to start and enforces STOP and the existing
45-second scan-start cutoff using the existing GPTimer. No extra service or production timer. The revised #75 scope is controller-dependent; interrupt loss, controller/output failure or welded contacts can defeat physical motor cutoff. No unconditional physical 45-second bound is claimed.

Candidate wire: one exact `water45:<10 decimal Unix seconds>` on the existing
HA command route, non-retained, after a successful weather check. No duration
argument, offer/ticket roundtrip or separate start. The old ticket/offer/start
wire is no longer accepted in this candidate. Legacy/default/OTA environments
remain unchanged. Existing OFF/STOP is independent.

Timestamp is freshness evidence, not authentication. Require the reviewed
sole publisher; no automatic retransmission by HA and no alternate start
bypass. Existing telemetry describes software state, not physical feedback.
No missing response authorizes another attempt.

## Integrated admission

Verify clock/readiness/queue age/STOP epoch; reserve the local day and read
it back; collect fresh ordered samples; apply existing moisture thresholds;
request a guarded start once. A wet, canceled, failed or refused attempt
consumes the day if reservation completed. M blocks, up to two U count as
wet, at least two D and W+U<8 (at least three D for ten samples). No policy
relaxation. Existing GPTimer and private single-use permit are reused; the
permit never travels over MQTT.

The candidate registers the SNTP notification callback before configuring
CET/CEST. The callback records a monotonic uptime-second event (encoded as seconds + 1);
negative or unrepresentable uptime is invalid. The loop accepts only a
same/adjacent-second event (less than two seconds of actual callback-to-read
delay) and measures the two-hour age from the callback's rounded-down tick,
not from its consumption time. A delayed event latches a clock fault. The
loop compares
observed wall time with monotonic uptime and refuses observed rollback or
large jumps. A recent observed sync is required. Day boundaries use local
midnight and the next local midnight, including 23/25-hour DST days. This
does not authenticate time, bound all unsampled jumps or prove actual sync
latency before the callback; a concurrent clock change between observations
remains unproven. Every reboot blocks the first verified local day, conservatively
covering reset before a STOP marker or reservation can be committed.

NVS namespace `localwatering`, u32 key `blockedday`: read an existing
record, require a monotonic day increase, commit and reopen for readback.
Missing, invalid or failed state inhibits; no request initializes or erases
the store. The day key is tm_year * 366 + tm_yday + 1; it is ordered rather
than a Unix day number. The normal candidate has no enabled bootstrap path. A separate date-bound commissioning source path is described below; no device write is authorized. The default Arduino NVS
partition may be automatically erased during framework startup on certain
initialization errors; an absent marker then blocks admission. See the
bench preflight for the pinned source audit and provisioning constraints. A
successful readback is not a power-loss experiment.

Candidate `/statuss` includes `NVS blockedday:` with `present <u32>`,
`missing`, `type_mismatch`, `zero`, `read_error` or `not_read` (pump
running or OTA in progress). It opens only the existing namespace
`localwatering` in `NVS_READONLY`, reads the single typed key and closes
the handle. It does not initialize storage, alter the admission store's
fault/high-water state, sample the admission clock or grant permission.
A positive integer is only the stored ordinal, not an eligible day or
proof of storage durability. No other keys are reported. This diagnostic
requires a separately authorized firmware transfer before it exists on
the device; it is not NVS commissioning or phase A/B qualification.
See the pinned ESP-IDF NVS API reference below.

STOP forces GPIO OFF in the existing callback, latches an inhibit until
reset and attempts the current-day marker write in the main task if the
clock and store allow it. Reset does not permit another attempt that day.
The final guard checks request/day/epoch/readiness, the reserved day and
the original scan-start budget; the 1-second wall-time and 100 ms queue
slack are conservative. The existing hardware guard remains unchanged.

## Existing-board NVS commissioning (source only)

The historical #91 OTA/status receipt shows the inhibited firmware
`1c2d56d3ba364e03734f9a0834dae1dc28869ab4` reporting `NVS blockedday: missing`
on 2026-12-10. This does not distinguish an absent namespace from an absent
key or establish partition health. Never apply the blank-bench NVS image
to this nonblank board.

The opt-in build flag `BALCONY_NVS_BOOTSTRAP_DAY` defaults to zero. A future
separately reviewed commissioning artifact must bind a nonzero verified
Europe/Berlin day ordinal, exact source, build flags, target and hashes.
Ordinary candidate builds reject commissioning requests; the temporary
build rejects ordinary watering requests. The release literal remains
false and cannot coexist with a nonzero commissioning day. No new topic,
service, scheduler or production publisher is introduced.

Commissioning requires an explicit single non-retained
`nvsseed:<10 decimal Unix seconds>` on the existing HA command route,
from the separately verified exclusive publisher, with fresh timestamp,
queue/STOP epoch, verified local clock, configured current day, OFF/ready
and minimum ten seconds uptime. Timestamp is not authentication; broker
publisher exclusivity must be established before authorization. The
first eligible request consumes a RAM attempt latch before any write.
No automatic action at boot, no fallback on missing data, no clearing
the boot-day or STOP inhibit, no retry. A reset loses the RAM latch;
a previously fresh command expires before the minimum boot age, but a
newly generated command after reset is not technically impossible.
The owner must not authorize or send a second command after ambiguity.

The helper rechecks absence with a read-only handle, opens only
`localwatering` for writing, checks key absence with `nvs_find_key` to
avoid replacing even a wrong-type value, writes the verified current
ordinal with `nvs_set_u32`, commits once, closes and reopens for typed
readback. Existing values (including zero or wrong type), read errors,
or unexpected results refuse commissioning. Opening the namespace can
itself create metadata; any uncertainty after that is STOP. No erase,
partition image, other key, or recovery write. NVS internal wear leveling
and framework startup behavior remain outside the one-key logical write
claim. The status includes the compiled day, outcome and raw key; a
matching readback is not proof of power-loss durability.

Before any actual commissioning: verify the exact build and actual
device partition/security identity, isolation, recovery, publisher
exclusivity and clock. Separate one-shot OTA/commissioning authority
must bind the artifact, target, day and bounded operation. After a
successful verified seed, use a separately authorized ordinary inhibited
candidate without the opt-in flag; never leave commissioning mode as a
production image. Keep the motor disconnected and HA gates inhibited.
Phase A/B and physical release remain outstanding.

## Release boundary

`kLocalReleaseApproved = false` prevents candidate pre-start notice and
GPIO ON. An isolated, correctly provisioned build-only candidate can still
exercise admission, scanning and NVS writes; it is not an approved image
for a production device. The separate existing-board Wi-Fi boot/connectivity smoke in the bench preflight permits only a separately authorized, physically disconnected, hard-inhibited transfer and status verification; do not send admission or pump commands. It is not phase A/B or a release.
The native tests cover policy and synthetic adapter inputs, not actual
SNTP, NVS persistence, reset behavior or physical cutoff.

Before release: verify actual clock behavior with the pinned Arduino build,
review/authorize a separate NVS bootstrap artifact and procedure and power-loss/STOP behavior, exact artifact and updated
isolated test matrix for local requests, verified controller-dependent timing/cutoff and actual motor/NO relay installation, sensor calibration, publisher exclusivity and HA migration. The
updated #75 plan in `docs/HA_CUTOFF_BENCH_PREFLIGHT.md` separates inhibited
admission/persistence tests (phase A) from a future separately reviewed
hardware guard dummy-load artifact (phase B). Neither is authorized or run.
Owner accepted the revised #75 controller-dependent claim for source review on 2026-12-09. See section 3 of the bench preflight for residual faults outside the claim. Preserve all runtime guards, tests and HA #1566 hard inhibits; no production release is authorized.
Separate owner release/LIVE authorization remains necessary.

## Manufacturer references

- ESP-IDF 5.5.5 system time, SNTP notification API and timezone handling:
  https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/system/system_time.html
- ESP-IDF 5.5.5 NVS namespace/read/commit/error/power-loss semantics:
  https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/storage/nvs_flash.html

These references support the API choices, not verified device behavior.
